#include "pnpch.h"
#include "Penumbra/Animation/AnimationSystem.h"

#include "Penumbra/Animation/Stride.h"
#include "Penumbra/Asset/AssetManager.h"
#include "Penumbra/Scene/Entity.h"
#include "Penumbra/Scene/Scene.h"

namespace Penumbra {

	namespace {

		float ClipDuration(const MeshData* mesh, const std::string& clip)
		{
			const AnimationClip* found = mesh ? mesh->FindAnimation(clip) : nullptr;
			return found ? found->Duration : 0.0f;
		}

		constexpr float s_StrideRate = 12.0f; // per second: how fast the stride's length eases
		constexpr float s_LeanRate = 10.0f;   // and the lean
		constexpr float s_LiftRate = 12.0f;   // and a lifted foot goes back to its clip's way
		constexpr float s_FootHold = 0.3f;    // metres a planted foot may be from its clip's place before it lets go

		// The clips alone: the playing one, faded from the one before it.
		void EvaluateClips(const MeshData& mesh, const AnimatorComponent& animator, Pose& pose)
		{
			pose = Animation::RestPose(mesh.Skeleton);
			// Not updated yet (editor, first frame): show the authored clip's first frame.
			const bool started = !animator.RuntimeClip.empty();
			if (const AnimationClip* current = mesh.FindAnimation(started ? animator.RuntimeClip : animator.Clip))
				Animation::SampleClip(*current, started ? animator.RuntimeTime : 0.0f, pose);
			if (animator.RuntimeBlend >= 1.0f)
				return;

			// Smoothstep weight: eases in and out of the transition.
			const float t = std::clamp(animator.RuntimeBlend, 0.0f, 1.0f);
			const float weight = t * t * (3.0f - 2.0f * t);
			const auto blend = [&](const Pose& from) {
				if (!animator.RuntimeFadePlanted)
				{
					Animation::BlendPoses(from, pose, weight, pose);
					return;
				}
				const Pose to = pose;
				Animation::BlendPoses(from, to, weight, pose);
				if (const std::optional<Animation::StrideRig> rig = Animation::StrideRig::Find(mesh.Skeleton))
					Animation::PlantBlend(mesh.Skeleton, *rig, from, to, t, pose);
			};
			if (animator.RuntimePreviousPose && animator.RuntimePreviousPose->size() == pose.size())
			{
				blend(*animator.RuntimePreviousPose);
			}
			else if (const AnimationClip* previous = mesh.FindAnimation(animator.RuntimePreviousClip))
			{
				Pose from = Animation::RestPose(mesh.Skeleton);
				Animation::SampleClip(*previous, animator.RuntimePreviousTime, from);
				blend(from);
			}
		}

		// The layer over part of the body. Before the first update (editor) it shows at its authored weight.
		void EvaluateLayer(const MeshData& mesh, const AnimatorComponent& animator, Pose& pose)
		{
			const bool started = !animator.RuntimeLayerClip.empty();
			const float weight = started ? animator.RuntimeLayerWeight : (animator.LayerClip.empty() ? 0.0f : animator.LayerWeight);
			const AnimationClip* layer = weight > 0.0f ? mesh.FindAnimation(started ? animator.RuntimeLayerClip : animator.LayerClip) : nullptr;
			const int32_t root = layer ? mesh.Skeleton.FindNode(animator.LayerBone) : -1;
			if (root < 0)
				return;
			Pose layerPose = Animation::RestPose(mesh.Skeleton);
			Animation::SampleClip(*layer, started ? animator.RuntimeLayerTime : 0.0f, layerPose);
			Animation::BlendMasked(mesh.Skeleton, root, layerPose, std::clamp(weight, 0.0f, 1.0f), pose);
		}

	}

	void AnimationSystem::Update(Scene& scene, float deltaTime)
	{
		for (auto [handle, animator, meshComponent] : scene.GetRegistry().view<AnimatorComponent, MeshComponent>().each())
		{
			const std::shared_ptr<const MeshData> mesh = AssetManager::GetMesh(meshComponent.Mesh);
			UpdateAnimator(animator, mesh.get(), deltaTime);
			UpdateStride(animator, mesh.get(), scene.GetWorldTransform(Entity(handle, &scene)), deltaTime);
		}
	}

	void AnimationSystem::UpdateLayer(AnimatorComponent& animator, const MeshData* mesh, float deltaTime)
	{
		// A cleared clip fades out first, still playing: the arm comes down instead of snapping.
		const bool fadingOut = animator.LayerClip.empty() && animator.RuntimeLayerWeight > 0.0f;
		if (animator.LayerClip != animator.RuntimeLayerClip && !fadingOut)
		{
			if (mesh && !animator.LayerClip.empty() && !mesh->FindAnimation(animator.LayerClip))
				PN_CORE_WARN("Animator: mesh '{}' has no layer clip '{}'", mesh->Name, animator.LayerClip);
			// A new layer clip starts from its first frame; one coming in from nothing fades in from zero.
			if (animator.RuntimeLayerClip.empty())
				animator.RuntimeLayerWeight = 0.0f;
			animator.RuntimeLayerClip = animator.LayerClip;
			animator.RuntimeLayerTime = 0.0f;
		}
		const float target = animator.LayerClip.empty() ? 0.0f : std::clamp(animator.LayerWeight, 0.0f, 1.0f);
		const float step = animator.BlendDuration > 0.0f ? deltaTime / animator.BlendDuration : 1.0f;
		animator.RuntimeLayerWeight = animator.RuntimeLayerWeight < target ? std::min(animator.RuntimeLayerWeight + step, target)
																		   : std::max(animator.RuntimeLayerWeight - step, target);
		if (animator.LayerClip.empty() && animator.RuntimeLayerWeight <= 0.0f)
		{
			animator.RuntimeLayerClip.clear();
			animator.RuntimeLayerTime = 0.0f;
		}
		else if (animator.Playing)
			animator.RuntimeLayerTime =
				Animation::WrapTime(animator.RuntimeLayerTime + deltaTime * animator.LayerSpeed, ClipDuration(mesh, animator.RuntimeLayerClip), true);
	}

	void AnimationSystem::UpdateAnimator(AnimatorComponent& animator, const MeshData* mesh, float deltaTime)
	{
		UpdateLayer(animator, mesh, deltaTime);
		// A new target clip: crossfade from whatever is playing.
		if (animator.Clip != animator.RuntimeClip)
		{
			if (mesh && !animator.Clip.empty() && !mesh->FindAnimation(animator.Clip))
				PN_CORE_WARN("Animator: mesh '{}' has no clip '{}'", mesh->Name, animator.Clip);
			const float fade = animator.RuntimeRequestedFade >= 0.0f ? animator.RuntimeRequestedFade : animator.BlendDuration;
			if (animator.RuntimeClip.empty() || fade <= 0.0f)
			{
				animator.RuntimePreviousClip.clear();
				animator.RuntimePreviousPose.reset();
				animator.RuntimeBlend = 1.0f;
				animator.RuntimeFadeDuration = 0.0f;
			}
			else
			{
				// Out of a crossfade that is not over: from the pose it is in, not from a clip that hardly showed yet.
				std::shared_ptr<Pose> interrupted;
				if (animator.RuntimeBlend < 1.0f && mesh)
				{
					interrupted = std::make_shared<Pose>();
					EvaluateClips(*mesh, animator, *interrupted);
				}
				animator.RuntimePreviousPose = std::move(interrupted);
				animator.RuntimePreviousClip = animator.RuntimeClip;
				animator.RuntimePreviousTime = animator.RuntimeTime;
				animator.RuntimeBlend = 0.0f;
				animator.RuntimeFadeDuration = fade;
				animator.RuntimeFadePlanted = animator.RuntimeRequestedPlanted;
			}
			const float duration = ClipDuration(mesh, animator.Clip);
			const float before = ClipDuration(mesh, animator.RuntimeClip);
			animator.RuntimeInStep = animator.RuntimeRequestedInStep && before > 0.0f;
			animator.RuntimeClip = animator.Clip;
			if (animator.RuntimeInStep) // no frame is lost: the feet go on as they were
				animator.RuntimeTime = Animation::WrapTime(animator.RuntimeTime / before * duration + deltaTime * animator.Speed, duration, true);
			else if (animator.RuntimeRequestedPhase >= 0.0f)
				animator.RuntimeTime = std::min(animator.RuntimeRequestedPhase, 1.0f) * duration;
			else
				animator.RuntimeTime = animator.Speed < 0.0f ? duration : 0.0f;
			animator.RuntimeRequestedPhase = -1.0f;
			animator.RuntimeRequestedInStep = false;
			animator.RuntimeRequestedPlanted = false;
			animator.RuntimeFinished = false;
			// The first frame of the new clip is shown as is; time starts advancing next update.
			animator.RuntimeRequestedFade = -1.0f;
			return;
		}
		animator.RuntimeRequestedFade = -1.0f;

		if (animator.RuntimeBlend < 1.0f)
		{
			animator.RuntimeBlend = animator.RuntimeFadeDuration > 0.0f ? animator.RuntimeBlend + deltaTime / animator.RuntimeFadeDuration : 1.0f;
			if (animator.RuntimeBlend >= 1.0f)
			{
				animator.RuntimeBlend = 1.0f;
				animator.RuntimePreviousClip.clear();
				animator.RuntimePreviousPose.reset();
			}
		}

		if (!animator.Playing)
			return;
		const float step = deltaTime * animator.Speed;
		if (!animator.RuntimePreviousClip.empty())
			animator.RuntimePreviousTime = Animation::WrapTime(animator.RuntimePreviousTime + step, ClipDuration(mesh, animator.RuntimePreviousClip), true);

		const float duration = ClipDuration(mesh, animator.RuntimeClip);
		if (duration <= 0.0f || animator.RuntimeFinished)
			return;
		const float time = animator.RuntimeTime + step;
		if (animator.Loop)
		{
			animator.RuntimeTime = Animation::WrapTime(time, duration, true);
			if (animator.RuntimeInStep && !animator.RuntimePreviousClip.empty())
				animator.RuntimePreviousTime = animator.RuntimeTime / duration * ClipDuration(mesh, animator.RuntimePreviousClip);
		}
		else
		{
			animator.RuntimeTime = std::clamp(time, 0.0f, duration);
			animator.RuntimeFinished = step >= 0.0f ? time >= duration : time <= 0.0f;
		}
	}

	bool AnimationSystem::Play(AnimatorComponent& animator, const MeshData* mesh, const std::string& clip, float fade, std::optional<bool> loop,
		std::string& error, std::optional<Start> start, bool planted)
	{
		if (mesh && !clip.empty() && !mesh->FindAnimation(clip))
		{
			error = std::format("mesh '{}' has no animation clip '{}'", mesh->Name, clip);
			return false;
		}
		if (loop)
			animator.Loop = *loop;
		animator.Playing = true;
		if (clip == animator.Clip && clip == animator.RuntimeClip)
		{
			if (animator.RuntimeFinished)
			{
				animator.RuntimeTime = animator.Speed < 0.0f ? ClipDuration(mesh, clip) : 0.0f;
				animator.RuntimeFinished = false;
			}
			return true;
		}
		animator.Clip = clip;
		animator.RuntimeRequestedFade = fade;
		animator.RuntimeRequestedPhase = start && !start->InStep ? std::clamp(start->Phase, 0.0f, 1.0f) : -1.0f;
		animator.RuntimeRequestedInStep = start && start->InStep;
		animator.RuntimeRequestedPlanted = planted;
		animator.Stride = 1.0f;
		animator.StrideContact = 0.0f;
		animator.LeanForward = animator.LeanSide = 0.0f;
		return true;
	}

	void AnimationSystem::UpdateStride(AnimatorComponent& animator, const MeshData* mesh, const glm::mat4& world, float deltaTime)
	{
		const auto ease = [deltaTime](float& value, float target, float rate, float close) {
			value += (target - value) * (1.0f - std::exp(-deltaTime * rate));
			if (std::abs(target - value) < close)
				value = target;
		};
		const auto finite = [](float value, float otherwise) { return std::isfinite(value) ? value : otherwise; };
		ease(animator.RuntimeStride, std::clamp(finite(animator.Stride, 1.0f), 0.0f, 2.0f), s_StrideRate, 1e-4f);
		ease(animator.RuntimeLeanForward, std::clamp(finite(animator.LeanForward, 0.0f), -45.0f, 45.0f), s_LeanRate, 1e-2f);
		ease(animator.RuntimeLeanSide, std::clamp(finite(animator.LeanSide, 0.0f), -45.0f, 45.0f), s_LeanRate, 1e-2f);

		const float duration = ClipDuration(mesh, animator.RuntimeClip);
		const bool planting = animator.StrideContact > 0.0f && duration > 0.0f && !animator.RuntimePoseOverride;
		std::optional<Animation::StrideRig> rig;
		if (planting)
			rig = Animation::StrideRig::Find(mesh->Skeleton);
		if (!rig)
		{
			for (AnimatorComponent::PlantedFoot& foot : animator.RuntimeFeet)
			{
				foot.Down = foot.Held = false;
				foot.Offset *= std::exp(-deltaTime * s_LiftRate);
				if (glm::length(foot.Offset) < 1e-3f)
					foot.Offset = glm::vec3(0.0f);
			}
			return;
		}

		// Where the clips and the stride put the feet, before anything holds them.
		Pose pose;
		EvaluateClips(*mesh, animator, pose);
		Animation::StrideAdjustment adjustment;
		adjustment.Scale = animator.RuntimeStride;
		Animation::ApplyStride(mesh->Skeleton, *rig, adjustment, pose);
		std::vector<glm::mat4> globals;
		Animation::ComputeGlobalTransforms(mesh->Skeleton, pose, globals);

		const glm::mat4 toModel = glm::inverse(world);
		const float phase = animator.RuntimeTime / duration;
		for (int i = 0; i < 2; i++)
		{
			AnimatorComponent::PlantedFoot& foot = animator.RuntimeFeet[static_cast<size_t>(i)];
			const glm::vec3 ball = glm::vec3(globals[static_cast<size_t>(rig->Legs[static_cast<size_t>(i)].Ball)][3]);
			const bool down = Animation::IsFootDown(phase, animator.StrideContact, i);
			if (down && !foot.Down) // it comes down where it is now
			{
				foot.Place = glm::vec3(world * glm::vec4(ball + foot.Offset, 1.0f));
				foot.Held = true;
			}
			foot.Down = down;
			if (foot.Held && down)
			{
				glm::vec3 offset = glm::vec3(toModel * glm::vec4(foot.Place, 1.0f)) - ball;
				offset.y = 0.0f; // over the floor only: up and down the figure follows its own feet (stairs, ramps)
				if (glm::length(offset) <= s_FootHold)
				{
					foot.Offset = offset;
					continue;
				}
			}
			foot.Held = false;
			foot.Offset *= std::exp(-deltaTime * s_LiftRate);
		}
	}

	bool AnimationSystem::IsPlaying(const AnimatorComponent& animator, const std::string* clip)
	{
		const std::string& current = animator.RuntimeClip == animator.Clip ? animator.RuntimeClip : animator.Clip;
		if (clip && *clip != current)
			return false;
		return animator.Playing && !current.empty() && !(animator.RuntimeFinished && animator.RuntimeClip == animator.Clip);
	}

	void AnimationSystem::EvaluatePose(const MeshData& mesh, const AnimatorComponent* animator, Pose& pose)
	{
		pose = Animation::RestPose(mesh.Skeleton);
		if (!animator)
			return;
		// A ragdoll (or anything else) has taken over the pose.
		if (animator->RuntimePoseOverride && animator->RuntimePoseOverride->size() == mesh.Skeleton.Nodes.size())
		{
			pose = *animator->RuntimePoseOverride;
			return;
		}

		EvaluateClips(mesh, *animator, pose);
		EvaluateLayer(mesh, *animator, pose);

		Animation::StrideAdjustment adjustment;
		adjustment.Scale = animator->RuntimeStride;
		adjustment.LeanForward = animator->RuntimeLeanForward;
		adjustment.LeanSide = animator->RuntimeLeanSide;
		adjustment.FootOffsets = { animator->RuntimeFeet[0].Offset, animator->RuntimeFeet[1].Offset };
		if (adjustment.IsNeutral())
			return;
		if (const std::optional<Animation::StrideRig> rig = Animation::StrideRig::Find(mesh.Skeleton))
			Animation::ApplyStride(mesh.Skeleton, *rig, adjustment, pose);
	}

	void AnimationSystem::EvaluateSkinMatrices(const MeshData& mesh, const AnimatorComponent* animator, std::vector<glm::mat4>& skinMatrices)
	{
		Pose pose;
		EvaluatePose(mesh, animator, pose);
		std::vector<glm::mat4> globals;
		Animation::ComputeGlobalTransforms(mesh.Skeleton, pose, globals);
		Animation::ComputeSkinMatrices(mesh, globals, skinMatrices);
	}

}
