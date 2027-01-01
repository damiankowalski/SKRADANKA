#include "pnpch.h"
#include "Penumbra/Animation/PoseCache.h"

#include "Penumbra/Animation/Animation.h"
#include "Penumbra/Animation/AnimationSystem.h"
#include "Penumbra/Asset/AssetManager.h"
#include "Penumbra/Scene/Entity.h"

namespace Penumbra {

	PoseCache::Key PoseCache::MakeKey(std::shared_ptr<const MeshData> mesh, const AnimatorComponent* animator)
	{
		Key key;
		key.Mesh = std::move(mesh);
		if (!animator)
			return key;
		key.HasAnimator = true;
		key.Clip = animator->Clip;
		key.RuntimeClip = animator->RuntimeClip;
		key.Time = animator->RuntimeTime;
		key.Blend = animator->RuntimeBlend;
		// The fading clip matters only while it is blended in (EvaluatePose).
		if (animator->RuntimeBlend < 1.0f)
		{
			key.PreviousClip = animator->RuntimePreviousClip;
			key.PreviousTime = animator->RuntimePreviousTime;
			key.PreviousPose = animator->RuntimePreviousPose;
			key.FadePlanted = animator->RuntimeFadePlanted;
		}
		key.Override = animator->RuntimePoseOverride;
		key.Stride = animator->RuntimeStride;
		key.Lean = { animator->RuntimeLeanForward, animator->RuntimeLeanSide };
		key.Feet = { animator->RuntimeFeet[0].Offset, animator->RuntimeFeet[1].Offset };
		// The layer, as EvaluatePose reads it (before the first update: the authored clip at its weight).
		const bool layerStarted = !animator->RuntimeLayerClip.empty();
		key.LayerClip = layerStarted ? animator->RuntimeLayerClip : animator->LayerClip;
		key.LayerWeight = layerStarted ? animator->RuntimeLayerWeight : (animator->LayerClip.empty() ? 0.0f : animator->LayerWeight);
		if (key.LayerWeight > 0.0f)
		{
			key.LayerBone = animator->LayerBone;
			key.LayerTime = animator->RuntimeLayerTime;
		}
		else
		{
			key.LayerClip.clear();
		}
		return key;
	}

	PoseCache::Entry* PoseCache::Evaluate(Entity entity)
	{
		const MeshComponent* meshComponent = entity.TryGetComponent<MeshComponent>();
		if (!meshComponent)
			return nullptr;
		std::shared_ptr<const MeshData> mesh = AssetManager::GetMesh(meshComponent->Mesh);
		if (!mesh || mesh->Skeleton.Nodes.empty())
			return nullptr;

		const AnimatorComponent* animator = entity.TryGetComponent<AnimatorComponent>();
		Key key = MakeKey(std::move(mesh), animator);
		Entry& entry = m_Entries[entity];
		if (entry.State == key && !entry.Globals.empty())
			return &entry;

		if (entry.State.Mesh != key.Mesh)
			entry.Nodes.clear();
		Pose pose;
		AnimationSystem::EvaluatePose(*key.Mesh, animator, pose);
		Animation::ComputeGlobalTransforms(key.Mesh->Skeleton, pose, entry.Globals);
		entry.State = std::move(key);
		return &entry;
	}

	const std::vector<glm::mat4>* PoseCache::GetGlobals(Entity entity)
	{
		const Entry* entry = Evaluate(entity);
		return entry ? &entry->Globals : nullptr;
	}

	std::optional<glm::mat4> PoseCache::GetNodeFrame(Entity entity, std::string_view node)
	{
		Entry* entry = Evaluate(entity);
		if (!entry)
			return std::nullopt;

		auto it = entry->Nodes.find(std::string(node));
		if (it == entry->Nodes.end())
			it = entry->Nodes.emplace(std::string(node), entry->State.Mesh->Skeleton.FindNode(node)).first;
		const int32_t index = it->second;
		if (index < 0 || static_cast<size_t>(index) >= entry->Globals.size())
			return std::nullopt;

		glm::mat4 frame = entry->Globals[static_cast<size_t>(index)];
		for (int axis = 0; axis < 3; axis++)
		{
			const float length = glm::length(glm::vec3(frame[axis]));
			if (length > 1e-6f)
				frame[axis] /= length;
		}
		return frame;
	}

}
