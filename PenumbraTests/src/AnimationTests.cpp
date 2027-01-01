#include "TestHelpers.h"

#include "Penumbra/Animation/Animation.h"
#include "Penumbra/Animation/AnimationSystem.h"
#include "Penumbra/Animation/PoseCache.h"
#include "Penumbra/Animation/Stride.h"
#include "Penumbra/Asset/AssetManager.h"
#include "Penumbra/Asset/Importers.h"
#include "Penumbra/Scene/ComponentRegistry.h"
#include "Penumbra/Scene/Scene.h"
#include "Penumbra/Scripting/ScriptEngine.h"

#include <glm/gtc/matrix_transform.hpp>

using namespace Penumbra;

namespace {

	MeshData ImportTestMesh(Test::TemporaryProject& project)
	{
		project.WriteAsset("Models/Bar.gltf", Test::MakeSkinnedGltf());
		std::string error;
		std::optional<MeshData> mesh = GltfImporter::Import(project.GetAssetDirectory() / "Models/Bar.gltf", error);
		REQUIRE_MESSAGE(mesh, error);
		return std::move(*mesh);
	}

	glm::vec3 SkinnedPosition(const MeshData& mesh, size_t vertex, const std::vector<glm::mat4>& skin)
	{
		return Animation::SkinVertexCPU(mesh.Vertices[vertex], mesh.SkinVertices[vertex], skin).Position;
	}

	std::vector<glm::mat4> PoseAt(const MeshData& mesh, const std::string& clip, float time)
	{
		AnimatorComponent animator;
		animator.Clip = clip;
		animator.RuntimeClip = clip;
		animator.RuntimeTime = time;
		std::vector<glm::mat4> skin;
		AnimationSystem::EvaluateSkinMatrices(mesh, &animator, skin);
		return skin;
	}

	AnimationChannel MakeChannel(AnimationPath path, AnimationInterpolation interpolation, std::vector<float> times, std::vector<glm::vec4> values)
	{
		AnimationChannel channel;
		channel.Path = path;
		channel.Interpolation = interpolation;
		channel.Times = std::move(times);
		channel.Values = std::move(values);
		return channel;
	}

	// A figure of nodes alone: hips at 0.95 m, two legs of 0.45 + 0.45 m, feet flat, a trunk. Knees a little forward.
	Skeleton MakeFigure()
	{
		Skeleton skeleton;
		const auto add = [&](const char* name, int32_t parent, const glm::vec3& at) {
			SkeletonNode node;
			node.Name = name;
			node.Parent = parent;
			node.Rest.Translation = at;
			skeleton.Nodes.push_back(node);
			return static_cast<int32_t>(skeleton.Nodes.size()) - 1;
		};
		const int32_t pelvis = add("pelvis", -1, { 0.0f, 0.95f, 0.0f });
		const int32_t spine = add("spine_01", pelvis, { 0.0f, 0.1f, 0.0f });
		const int32_t chest = add("spine_02", spine, { 0.0f, 0.15f, 0.0f });
		add("neck_01", chest, { 0.0f, 0.3f, 0.0f });
		for (const char* side : { "l", "r" })
		{
			const float x = side[0] == 'l' ? 0.1f : -0.1f;
			const int32_t thigh = add(side[0] == 'l' ? "thigh_l" : "thigh_r", pelvis, { x, 0.0f, 0.0f });
			const int32_t calf = add(side[0] == 'l' ? "calf_l" : "calf_r", thigh, { 0.0f, -0.42f, 0.15f });
			const int32_t foot = add(side[0] == 'l' ? "foot_l" : "foot_r", calf, { 0.0f, -0.42f, -0.15f });
			add(side[0] == 'l' ? "ball_l" : "ball_r", foot, { 0.0f, -0.08f, 0.15f });
		}
		return skeleton;
	}

	// A gait for MakeFigure as the import lays them out: a foot down goes back at `ground` m/s from 0.3 m ahead of the hips for
	// `contact` of the cycle (the left from its start), then forward through the air. The legs are posed by ApplyStride itself.
	AnimationClip MakeGait(const Skeleton& skeleton, const char* name, float duration, float ground, float contact)
	{
		AnimationClip clip;
		clip.Name = name;
		clip.Duration = duration;
		const std::optional<Animation::StrideRig> rig = Animation::StrideRig::Find(skeleton);
		REQUIRE(rig);
		constexpr int frames = 48;
		std::vector<Pose> poses;
		std::vector<float> times;
		for (int i = 0; i <= frames; i++)
		{
			const float phase = static_cast<float>(i) / frames;
			Animation::StrideAdjustment feet;
			for (int f = 0; f < 2; f++)
			{
				const float step = std::fmod(phase + 0.5f * static_cast<float>(f), 1.0f);
				const float back = ground * duration * contact;
				const float t = std::max((step - contact) / (1.0f - contact), 0.0f);
				feet.FootOffsets[static_cast<size_t>(f)] = step < contact ? glm::vec3(0.0f, 0.0f, 0.15f - ground * duration * step)
																		  : glm::vec3(0.0f, 0.1f * std::sin(t * glm::pi<float>()), 0.15f - back + back * t);
			}
			Pose pose = Animation::RestPose(skeleton);
			Animation::ApplyStride(skeleton, *rig, feet, pose);
			poses.push_back(pose);
			times.push_back(phase * duration);
		}
		for (uint32_t node = 0; node < skeleton.Nodes.size(); node++)
		{
			AnimationChannel rotation = MakeChannel(AnimationPath::Rotation, AnimationInterpolation::Linear, times, {});
			AnimationChannel translation = MakeChannel(AnimationPath::Translation, AnimationInterpolation::Linear, times, {});
			rotation.Node = translation.Node = node;
			for (const Pose& pose : poses)
			{
				const glm::quat& q = pose[node].Rotation;
				rotation.Values.emplace_back(q.x, q.y, q.z, q.w);
				translation.Values.emplace_back(pose[node].Translation, 0.0f);
			}
			clip.Channels.push_back(rotation);
			clip.Channels.push_back(translation);
		}
		return clip;
	}

	std::vector<glm::mat4> GlobalsOf(const Skeleton& skeleton, const Pose& pose)
	{
		std::vector<glm::mat4> globals;
		Animation::ComputeGlobalTransforms(skeleton, pose, globals);
		return globals;
	}

}

TEST_SUITE("Animation")
{
	TEST_CASE("glTF skins, rigid attachments and clips are imported")
	{
		Test::TemporaryProject project;
		const MeshData mesh = ImportTestMesh(project);

		REQUIRE(mesh.IsSkinned());
		// Skeleton: every scene node, parents before children.
		REQUIRE(mesh.Skeleton.Nodes.size() == 4);
		for (size_t i = 0; i < mesh.Skeleton.Nodes.size(); i++)
			CHECK(mesh.Skeleton.Nodes[i].Parent < static_cast<int32_t>(i));
		const int32_t upper = mesh.Skeleton.FindNode("Upper");
		REQUIRE(upper >= 0);
		CHECK(mesh.Skeleton.Nodes[static_cast<size_t>(upper)].Parent == mesh.Skeleton.FindNode("Root"));
		CHECK(Test::Near(mesh.Skeleton.Nodes[static_cast<size_t>(upper)].Rest.Translation, glm::vec3(0.0f, 1.0f, 0.0f)));
		CHECK(mesh.Skeleton.FindNode("Missing") == -1);

		// Palette: two skin joints plus one rigid entry for the hat.
		REQUIRE(mesh.Joints.size() == 3);
		CHECK(mesh.Joints[1].Node == static_cast<uint32_t>(upper));
		CHECK(mesh.Joints[0].HasBounds);
		CHECK(mesh.Vertices.size() == 12 + 3);
		CHECK(mesh.SkinVertices.size() == mesh.Vertices.size());
		for (const SkinVertex& skin : mesh.SkinVertices)
		{
			CHECK(skin.Weights.x + skin.Weights.y + skin.Weights.z + skin.Weights.w == doctest::Approx(1.0f));
			for (int k = 0; k < 4; k++)
				CHECK(skin.Joints[k] < mesh.Joints.size());
		}
		// The skinned node's own transform (5, 5, 5) is ignored; vertices stay in bind space.
		CHECK(Test::Near(mesh.Vertices[0].Position, glm::vec3(-0.25f, 0.0f, -0.25f)));
		CHECK(mesh.Bounds.Max.y == doctest::Approx(2.3f)); // hat tip at 2 + 0.3

		// Submeshes remember their node, so parts can be hidden.
		REQUIRE(mesh.Submeshes.size() == 2);
		CHECK(mesh.Submeshes[0].Node == "Bar");
		CHECK(mesh.Submeshes[1].Node == "Hat");

		REQUIRE(mesh.Animations.size() == 3);
		const AnimationClip* bend = mesh.FindAnimation("Bend");
		REQUIRE(bend);
		CHECK(bend->Duration == doctest::Approx(1.0f));
		REQUIRE(bend->Channels.size() == 1);
		CHECK(bend->Channels[0].Path == AnimationPath::Rotation);
		CHECK(bend->Channels[0].Interpolation == AnimationInterpolation::Linear);
		CHECK(mesh.FindAnimation("Slide")->Channels[0].Interpolation == AnimationInterpolation::Step);
		CHECK(mesh.FindAnimation("Slide")->Duration == doctest::Approx(0.5f));
		const AnimationChannel& grow = mesh.FindAnimation("Grow")->Channels[0];
		CHECK(grow.Interpolation == AnimationInterpolation::CubicSpline);
		CHECK(grow.Values.size() == grow.Times.size() * 3);
		CHECK(mesh.FindAnimation("Nope") == nullptr);
	}

	TEST_CASE("Shapes (glTF morph targets) are one per name across a file's parts and blend in by weight")
	{
		Test::TemporaryProject project;
		project.WriteAsset("Models/Leaning.gltf", Test::MakeSkinnedGltf(true));
		std::string error;
		std::optional<MeshData> mesh = GltfImporter::Import(project.GetAssetDirectory() / "Models/Leaning.gltf", error);
		REQUIRE_MESSAGE(mesh, error);
		REQUIRE(mesh->Morphs.size() == 1);
		const MorphTarget& lean = mesh->Morphs[0];
		CHECK(lean.Name == "Lean");
		CHECK(mesh->FindMorph("Lean") == 0);
		CHECK(mesh->FindMorph("Slouch") == -1);
		// Only the vertices it moves: the bar's top ring (8-11) and the hat's three (12-14).
		CHECK(lean.Vertices == std::vector<uint32_t>{ 8, 9, 10, 11, 12, 13, 14 });
		REQUIRE(lean.PositionOffsets.size() == lean.Vertices.size());
		CHECK(Test::Near(lean.PositionOffsets[0], { 1.0f, 0.0f, 0.0f }));

		const std::vector<Vertex> half = mesh->ApplyMorphs({ { 0u, 0.5f } });
		REQUIRE(half.size() == mesh->Vertices.size());
		CHECK(Test::Near(half[8].Position, mesh->Vertices[8].Position + glm::vec3(0.5f, 0.0f, 0.0f)));
		CHECK(Test::Near(half[13].Position, mesh->Vertices[13].Position + glm::vec3(0.5f, 0.0f, 0.0f)));
		CHECK(Test::Near(half[0].Position, mesh->Vertices[0].Position));
		CHECK(Test::Near(glm::length(half[8].Normal), 1.0f));
		const std::vector<Vertex> none = mesh->ApplyMorphs({});
		CHECK(Test::Near(none[8].Position, mesh->Vertices[8].Position));

		// A file without shapes has none.
		CHECK(ImportTestMesh(project).Morphs.empty());
	}

	TEST_CASE("Broken files are errors and static meshes stay unskinned")
	{
		Test::TemporaryProject project;
		project.WriteAsset("Models/Bad.gltf", "{ not json");
		std::string error;
		CHECK_FALSE(GltfImporter::Import(project.GetAssetDirectory() / "Models/Bad.gltf", error));
		CHECK_FALSE(error.empty());

		const std::shared_ptr<const MeshData> cube = AssetManager::GetMesh("builtin:cube");
		REQUIRE(cube);
		CHECK_FALSE(cube->IsSkinned());
		CHECK(cube->Animations.empty());
	}

	TEST_CASE("Skinning follows the joints: rest pose, bent joint, rigid attachment")
	{
		Test::TemporaryProject project;
		const MeshData mesh = ImportTestMesh(project);

		// Rest pose: the palette is identity for the skin and the hat stays where it was baked.
		std::vector<glm::mat4> rest;
		AnimationSystem::EvaluateSkinMatrices(mesh, nullptr, rest);
		for (size_t v = 0; v < mesh.Vertices.size(); v++)
			CHECK(Test::Near(SkinnedPosition(mesh, v, rest), mesh.Vertices[v].Position));

		// Bent 90 degrees about +Z at the Upper joint (y = 1): the top ring swings to -x.
		const std::vector<glm::mat4> bent = PoseAt(mesh, "Bend", 1.0f);
		const glm::vec3 top = SkinnedPosition(mesh, 8, bent); // ring 2, corner (-0.25, -0.25)
		CHECK(Test::Near(top, glm::vec3(-1.0f, 0.75f, -0.25f)));
		// Bottom ring is bound to Root only and does not move.
		CHECK(Test::Near(SkinnedPosition(mesh, 0, bent), mesh.Vertices[0].Position));
		// The hat (rigid, child of Upper at local y = 1) now points along -x.
		const glm::vec3 hatTip = SkinnedPosition(mesh, 14, bent);
		CHECK(Test::Near(hatTip, glm::vec3(-1.3f, 1.0f, 0.0f)));
		// Normals rotate with the joint and stay unit length.
		const Vertex skinned = Animation::SkinVertexCPU(mesh.Vertices[8], mesh.SkinVertices[8], bent);
		CHECK(glm::length(skinned.Normal) == doctest::Approx(1.0f));

		// Bounds follow the pose.
		const BoundingBox bounds = Animation::ComputeSkinnedBounds(mesh, bent);
		CHECK(bounds.Min.x <= -1.29f);
		CHECK(bounds.Max.y < 2.0f);
	}

	TEST_CASE("Keyframe interpolation: step, linear, cubic spline, clamping")
	{
		const AnimationChannel step = MakeChannel(AnimationPath::Translation, AnimationInterpolation::Step, { 0.0f, 1.0f, 2.0f },
			{ glm::vec4(0.0f), glm::vec4(10.0f), glm::vec4(20.0f) });
		CHECK(Animation::SampleChannel(step, 0.99f).x == doctest::Approx(0.0f));
		CHECK(Animation::SampleChannel(step, 1.0f).x == doctest::Approx(10.0f));
		CHECK(Animation::SampleChannel(step, 1.5f).x == doctest::Approx(10.0f));

		const AnimationChannel linear = MakeChannel(AnimationPath::Translation, AnimationInterpolation::Linear, { 1.0f, 3.0f },
			{ glm::vec4(0.0f), glm::vec4(4.0f, 8.0f, 0.0f, 0.0f) });
		CHECK(Animation::SampleChannel(linear, 2.0f).x == doctest::Approx(2.0f));
		CHECK(Animation::SampleChannel(linear, 2.5f).y == doctest::Approx(6.0f));
		CHECK(Animation::SampleChannel(linear, -5.0f).x == doctest::Approx(0.0f)); // clamped before the first key
		CHECK(Animation::SampleChannel(linear, 50.0f).x == doctest::Approx(4.0f)); // and after the last

		// Hermite spline with non-zero tangents, checked against the closed-form basis functions.
		const AnimationChannel cubic = MakeChannel(AnimationPath::Translation, AnimationInterpolation::CubicSpline, { 0.0f, 2.0f },
			{ glm::vec4(0.0f), glm::vec4(0.0f), glm::vec4(1.0f), glm::vec4(1.0f), glm::vec4(4.0f), glm::vec4(0.0f) });
		// p0 = 0, m0 = out-tangent 1 * 2 s, p1 = 4, m1 = in-tangent 1 * 2 s, at t = 0.5:
		const float t = 0.5f, h10 = t * t * t - 2 * t * t + t, h01 = -2 * t * t * t + 3 * t * t, h11 = t * t * t - t * t;
		CHECK(Animation::SampleChannel(cubic, 1.0f).x == doctest::Approx(h10 * 2.0f + h01 * 4.0f + h11 * 2.0f));
		CHECK(Animation::SampleChannel(cubic, 2.0f).x == doctest::Approx(4.0f));

		// Rotations take the shortest path and stay normalized.
		const glm::quat a = glm::angleAxis(glm::radians(10.0f), glm::vec3(0, 1, 0));
		const glm::quat b = -glm::angleAxis(glm::radians(30.0f), glm::vec3(0, 1, 0)); // same rotation, opposite hemisphere
		const AnimationChannel rotation = MakeChannel(AnimationPath::Rotation, AnimationInterpolation::Linear, { 0.0f, 1.0f },
			{ glm::vec4(a.x, a.y, a.z, a.w), glm::vec4(b.x, b.y, b.z, b.w) });
		const glm::vec4 middle = Animation::SampleChannel(rotation, 0.5f);
		CHECK(glm::length(middle) == doctest::Approx(1.0f));
		const glm::quat mid(middle.w, middle.x, middle.y, middle.z);
		CHECK(glm::degrees(glm::angle(mid)) == doctest::Approx(20.0f).epsilon(0.01));

		// Empty channels return the identity for their path.
		const AnimationChannel empty = MakeChannel(AnimationPath::Scale, AnimationInterpolation::Linear, {}, {});
		CHECK(Test::Near(glm::vec3(Animation::SampleChannel(empty, 1.0f)), glm::vec3(1.0f)));
	}

	TEST_CASE("Imported clips sample with their interpolation")
	{
		Test::TemporaryProject project;
		const MeshData mesh = ImportTestMesh(project);
		const size_t root = static_cast<size_t>(mesh.Skeleton.FindNode("Root"));

		Pose pose = Animation::RestPose(mesh.Skeleton);
		Animation::SampleClip(*mesh.FindAnimation("Slide"), 0.49f, pose);
		CHECK(pose[root].Translation.x == doctest::Approx(0.0f));
		Animation::SampleClip(*mesh.FindAnimation("Slide"), 0.5f, pose);
		CHECK(pose[root].Translation.x == doctest::Approx(1.0f));

		Animation::SampleClip(*mesh.FindAnimation("Grow"), 0.5f, pose);
		CHECK(pose[root].Scale.y == doctest::Approx(1.5f)); // flat tangents: smoothstep halfway
	}

	TEST_CASE("Time wrapping and pose blending")
	{
		CHECK(Animation::WrapTime(2.5f, 1.0f, true) == doctest::Approx(0.5f));
		CHECK(Animation::WrapTime(-0.25f, 1.0f, true) == doctest::Approx(0.75f));
		CHECK(Animation::WrapTime(2.5f, 1.0f, false) == doctest::Approx(1.0f));
		CHECK(Animation::WrapTime(1.0f, 0.0f, true) == 0.0f);

		Pose a(1), b(1), out;
		a[0].Translation = glm::vec3(0.0f);
		b[0].Translation = glm::vec3(2.0f, 0.0f, 0.0f);
		a[0].Rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
		b[0].Rotation = glm::angleAxis(glm::radians(90.0f), glm::vec3(0, 0, 1));
		b[0].Scale = glm::vec3(3.0f);
		Animation::BlendPoses(a, b, 0.25f, out);
		REQUIRE(out.size() == 1);
		CHECK(out[0].Translation.x == doctest::Approx(0.5f));
		CHECK(out[0].Scale.x == doctest::Approx(1.5f));
		CHECK(glm::length(glm::vec4(out[0].Rotation.x, out[0].Rotation.y, out[0].Rotation.z, out[0].Rotation.w)) == doctest::Approx(1.0f));
		Animation::BlendPoses(a, b, 1.0f, a); // output may alias an input
		CHECK(a[0].Translation.x == doctest::Approx(2.0f));
	}

	TEST_CASE("Animator: looping, one-shots, crossfades and errors")
	{
		Test::TemporaryProject project;
		const MeshData mesh = ImportTestMesh(project);

		AnimatorComponent animator;
		animator.Clip = "Bend";
		animator.BlendDuration = 0.5f;
		AnimationSystem::UpdateAnimator(animator, &mesh, 0.1f); // starts the clip (no fade from nothing)
		CHECK(animator.RuntimeClip == "Bend");
		CHECK(animator.RuntimeBlend == 1.0f);
		CHECK(AnimationSystem::IsPlaying(animator));
		const std::string bend = "Bend", slide = "Slide";
		CHECK(AnimationSystem::IsPlaying(animator, &bend));
		CHECK_FALSE(AnimationSystem::IsPlaying(animator, &slide));

		AnimationSystem::UpdateAnimator(animator, &mesh, 0.75f);
		CHECK(animator.RuntimeTime == doctest::Approx(0.75f));
		AnimationSystem::UpdateAnimator(animator, &mesh, 0.5f); // loops
		CHECK(animator.RuntimeTime == doctest::Approx(0.25f));

		// Crossfade into a one-shot.
		std::string error;
		REQUIRE(AnimationSystem::Play(animator, &mesh, "Slide", 0.4f, false, error));
		CHECK_FALSE(animator.Loop);
		CHECK(AnimationSystem::IsPlaying(animator, &slide)); // requested, before the next update
		AnimationSystem::UpdateAnimator(animator, &mesh, 0.1f);
		CHECK(animator.RuntimeClip == "Slide");
		CHECK(animator.RuntimePreviousClip == "Bend");
		CHECK(animator.RuntimeBlend == doctest::Approx(0.0f));
		AnimationSystem::UpdateAnimator(animator, &mesh, 0.2f);
		CHECK(animator.RuntimeBlend == doctest::Approx(0.5f));
		// Mid-fade poses blend both clips: the hat is somewhere between upright and bent.
		std::vector<glm::mat4> skin;
		AnimationSystem::EvaluateSkinMatrices(mesh, &animator, skin);
		const glm::vec3 hat = Animation::SkinVertexCPU(mesh.Vertices[14], mesh.SkinVertices[14], skin).Position;
		CHECK(hat.y < 2.29f);
		AnimationSystem::UpdateAnimator(animator, &mesh, 0.35f);
		CHECK(animator.RuntimeBlend == 1.0f);
		CHECK(animator.RuntimePreviousClip.empty());
		CHECK(animator.RuntimeFinished); // 0.5 s one-shot reached its end
		CHECK_FALSE(AnimationSystem::IsPlaying(animator));
		CHECK(animator.RuntimeTime == doctest::Approx(0.5f));

		// Replaying a finished one-shot restarts it.
		REQUIRE(AnimationSystem::Play(animator, &mesh, "Slide", -1.0f, std::nullopt, error));
		CHECK_FALSE(animator.RuntimeFinished);
		CHECK(animator.RuntimeTime == 0.0f);

		// Unknown clips are errors, not crashes.
		CHECK_FALSE(AnimationSystem::Play(animator, &mesh, "Dance", -1.0f, std::nullopt, error));
		CHECK(error.find("Dance") != std::string::npos);

		// Paused animators keep their frame; negative speed plays backwards.
		animator.Playing = false;
		AnimationSystem::UpdateAnimator(animator, &mesh, 0.2f);
		CHECK(animator.RuntimeTime == 0.0f);
		animator.Playing = true;
		animator.Loop = true;
		animator.Speed = -1.0f;
		AnimationSystem::UpdateAnimator(animator, &mesh, 0.1f);
		CHECK(animator.RuntimeTime == doctest::Approx(0.4f));
	}

	TEST_CASE("Animator component: registry, scene update and Lua API")
	{
		Test::TemporaryProject project;
		project.WriteAsset("Models/Bar.gltf", Test::MakeSkinnedGltf());
		AssetManager::Clear();

		const ComponentInfo* info = ComponentRegistry::Find("Animator");
		REQUIRE(info);
		CHECK(info->Defaults().contains("BlendDuration"));
		CHECK_FALSE(info->Defaults().contains("Time")); // runtime fields are not saved

		Scene scene;
		scene.SetAudioDeviceEnabled(false);
		Entity bar = scene.CreateEntity("Bar");
		bar.AddComponent<MeshComponent>().Mesh = "Models/Bar.gltf";
		bar.AddComponent<AnimatorComponent>().Clip = "Bend";
		std::string error;
		REQUIRE(info->Deserialize(bar, nlohmann::json{ { "Speed", 2.0 } }, error));

		scene.OnRuntimeStart();
		Test::Simulate(scene, 0.25f);
		const AnimatorComponent& animator = bar.GetComponent<AnimatorComponent>();
		CHECK(animator.RuntimeClip == "Bend");
		CHECK(animator.RuntimeTime > 0.3f); // speed 2

		std::string output;
		ScriptEngine& lua = *scene.GetScriptEngine();
		const bool ok = lua.Execute(R"(
			local bar = scene.find("Bar")
			local clips = anim.clips(bar)
			assert(#clips == 3 and clips[1] == "Bend", "clips")
			assert(anim.is_playing(bar) and anim.is_playing(bar, "Bend") and not anim.is_playing(bar, "Grow"), "is_playing")
			anim.play(bar, "Grow", 0.1, false)
			assert(anim.is_playing(bar, "Grow"), "play")
			anim.set_speed(bar, 0.5)
			assert(bar:get("Animator").Speed == 0.5, "set_speed")
			assert(not pcall(anim.play, bar, "Missing"), "unknown clip errors")
			assert(not pcall(anim.clips, scene.create("Plain")), "entities without an Animator error")
		)", output);
		CHECK_MESSAGE(ok, output);
		Test::Simulate(scene, 0.1f);
		CHECK(animator.RuntimeClip == "Grow");
		CHECK_FALSE(animator.Loop);
		scene.OnRuntimeStop();
		AssetManager::Clear();
	}

	TEST_CASE("Bone attachments follow the pose, the ragdoll and the parent, without the bone's scale")
	{
		Test::TemporaryProject project;
		project.WriteAsset("Models/Bar.gltf", Test::MakeSkinnedGltf());
		AssetManager::Clear();

		Scene scene;
		Entity bar = scene.CreateEntity("Bar");
		bar.GetComponent<TransformComponent>().Translation = { 2.0f, 0.0f, 0.0f };
		bar.AddComponent<MeshComponent>().Mesh = "Models/Bar.gltf";
		AnimatorComponent& animator = bar.AddComponent<AnimatorComponent>();
		animator.Clip = "Bend";
		Entity prop = scene.CreateEntity("Prop");
		scene.SetParent(prop, bar, false);
		prop.AddComponent<BoneAttachmentComponent>().Bone = "Upper";
		prop.GetComponent<TransformComponent>().Translation = { 0.0f, 1.0f, 0.0f };

		// Editor (nothing updated): the authored clip's first frame, the rest pose here. Upper sits at y = 1.
		CHECK(Test::Near(scene.GetWorldPosition(prop), glm::vec3(2.0f, 2.0f, 0.0f)));
		REQUIRE(scene.GetBoneWorldTransform(bar, "Upper"));
		CHECK(Test::Near(glm::vec3((*scene.GetBoneWorldTransform(bar, "Upper"))[3]), glm::vec3(2.0f, 1.0f, 0.0f)));
		CHECK_FALSE(scene.GetBoneWorldTransform(bar, "Missing"));

		// Bent 90 degrees about +Z at Upper: the prop swings to -x and turns with the bone.
		animator.RuntimeClip = "Bend";
		animator.RuntimeTime = 1.0f;
		CHECK(Test::Near(scene.GetWorldPosition(prop), glm::vec3(1.0f, 1.0f, 0.0f)));
		const glm::vec3 up = scene.GetWorldRotation(prop) * glm::vec3(0.0f, 1.0f, 0.0f);
		CHECK(Test::Near(up, glm::vec3(-1.0f, 0.0f, 0.0f)));
		CHECK(Test::Near(glm::vec3(scene.GetWorldTransform(prop) * glm::vec4(0.0f, 1.0f, 0.0f, 0.0f)), up));

		// The parent's own transform carries the bone along.
		bar.GetComponent<TransformComponent>().SetEulerDegrees({ 0.0f, 90.0f, 0.0f });
		const glm::vec3 turned = scene.GetWorldPosition(prop);
		CHECK(Test::Near(turned, glm::vec3(2.0f, 1.0f, 1.0f)));
		bar.GetComponent<TransformComponent>().Rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);

		// SetWorldTransform places the prop relative to the bone: it lands where it was asked to.
		const glm::mat4 wanted = glm::translate(glm::mat4(1.0f), glm::vec3(0.5f, 3.0f, -1.0f));
		scene.SetWorldTransform(prop, wanted);
		CHECK(Test::Near(scene.GetWorldPosition(prop), glm::vec3(0.5f, 3.0f, -1.0f)));
		prop.GetComponent<TransformComponent>().Translation = { 0.0f, 1.0f, 0.0f };
		prop.GetComponent<TransformComponent>().Rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);

		// A ragdoll's pose replaces the animation: the prop follows it (Upper back at rest).
		auto ragdoll = std::make_shared<Pose>(Animation::RestPose(AssetManager::GetMesh("Models/Bar.gltf")->Skeleton));
		animator.RuntimePoseOverride = ragdoll;
		CHECK(Test::Near(scene.GetWorldPosition(prop), glm::vec3(2.0f, 2.0f, 0.0f)));
		animator.RuntimePoseOverride.reset();

		// Root grown twice its size: Upper moves up to y = 2, the prop keeps its size and its offset in metres.
		animator.RuntimeClip = "Grow";
		animator.RuntimeTime = 1.0f;
		const glm::mat4 grown = scene.GetWorldTransform(prop);
		CHECK(Test::Near(glm::vec3(grown[3]), glm::vec3(2.0f, 3.0f, 0.0f)));
		CHECK(glm::length(glm::vec3(grown[0])) == doctest::Approx(1.0f));

		// A bone the mesh does not have: the prop sits on the parent itself.
		prop.GetComponent<BoneAttachmentComponent>().Bone = "Missing";
		CHECK(Test::Near(scene.GetWorldPosition(prop), glm::vec3(2.0f, 1.0f, 0.0f)));
		AssetManager::Clear();
	}

	TEST_CASE("The pose cache evaluates a skeleton once per animator state")
	{
		Test::TemporaryProject project;
		project.WriteAsset("Models/Bar.gltf", Test::MakeSkinnedGltf());
		AssetManager::Clear();

		Scene scene;
		Entity bar = scene.CreateEntity("Bar");
		bar.AddComponent<MeshComponent>().Mesh = "Models/Bar.gltf";
		PoseCache& cache = scene.GetPoseCache();
		CHECK_FALSE(cache.GetGlobals(scene.CreateEntity("Empty"))); // no mesh

		// Without an Animator: the rest pose, matching the skinning the renderer did before the cache.
		const std::vector<glm::mat4>* rest = cache.GetGlobals(bar);
		REQUIRE(rest);
		const MeshData& mesh = *AssetManager::GetMesh("Models/Bar.gltf");
		REQUIRE(rest->size() == mesh.Skeleton.Nodes.size());
		std::vector<glm::mat4> skin, expected;
		Animation::ComputeSkinMatrices(mesh, *rest, skin);
		AnimationSystem::EvaluateSkinMatrices(mesh, nullptr, expected);
		for (size_t i = 0; i < skin.size(); i++)
			CHECK(Test::Near(glm::vec3(skin[i][3]), glm::vec3(expected[i][3])));

		// A new animator state is a new pose; the same state is the same answer.
		AnimatorComponent& animator = bar.AddComponent<AnimatorComponent>();
		animator.RuntimeClip = animator.Clip = "Bend";
		animator.RuntimeTime = 1.0f;
		const glm::mat4 bent = (*cache.GetGlobals(bar))[static_cast<size_t>(mesh.Skeleton.FindNode("Hat"))];
		CHECK(Test::Near(glm::vec3(bent[3]), glm::vec3(-1.0f, 1.0f, 0.0f)));
		CHECK(cache.GetGlobals(bar) == cache.GetGlobals(bar));
		animator.RuntimeTime = 0.0f;
		const glm::mat4 straight = (*cache.GetGlobals(bar))[static_cast<size_t>(mesh.Skeleton.FindNode("Hat"))];
		CHECK(Test::Near(glm::vec3(straight[3]), glm::vec3(0.0f, 2.0f, 0.0f)));
		AssetManager::Clear();
	}

	TEST_CASE("Lua: anim.bones, bone_transform, attach and detach")
	{
		Test::TemporaryProject project;
		project.WriteAsset("Models/Bar.gltf", Test::MakeSkinnedGltf());
		AssetManager::Clear();

		const ComponentInfo* info = ComponentRegistry::Find("BoneAttachment");
		REQUIRE(info);
		CHECK(info->Defaults().contains("Bone"));

		Scene scene;
		scene.SetAudioDeviceEnabled(false);
		Entity bar = scene.CreateEntity("Bar");
		bar.GetComponent<TransformComponent>().Translation = { 2.0f, 0.0f, 0.0f };
		bar.AddComponent<MeshComponent>().Mesh = "Models/Bar.gltf";
		bar.AddComponent<AnimatorComponent>().Clip = "Bend";
		scene.OnRuntimeStart();

		std::string output;
		const bool ok = scene.GetScriptEngine()->Execute(R"(
			local bar = scene.find("Bar")
			anim.play(bar, "Bend", 0, false) -- bends once and holds
			local bones = anim.bones(bar)
			local names = {}
			for _, name in ipairs(bones) do names[name] = true end
			assert(names.Root and names.Upper and names.Hat, "bones")
			local position = anim.bone_transform(bar, "Upper")
			assert(position:distance(vec3(2, 1, 0)) < 1e-3, "bone_transform " .. tostring(position))
			assert(not pcall(anim.bone_transform, bar, "Missing"), "unknown bones error")

			local prop = scene.create("Prop")
			anim.attach(prop, bar, "Upper", vec3(0, 1, 0))
			assert(prop:parent() == bar or prop:parent().id == bar.id, "attach parents")
			assert(prop:get("BoneAttachment").Bone == "Upper", "attach adds the component")
			assert(prop:get_position():distance(vec3(2, 2, 0)) < 1e-3, "attached " .. tostring(prop:get_position()))
			assert(not pcall(anim.attach, prop, bar, "Missing"), "attaching to an unknown bone errors")
			assert(not pcall(anim.attach, bar, prop, "Upper"), "a model without bones errors")
		)", output);
		REQUIRE_MESSAGE(ok, output);

		// The prop swings with the bend, and detach leaves it where it is, a root again.
		Test::Simulate(scene, 1.1f);
		Entity prop = scene.FindEntityByName("Prop");
		const glm::vec3 swung = scene.GetWorldPosition(prop);
		CHECK(swung.x < 1.5f);
		REQUIRE_MESSAGE(scene.GetScriptEngine()->Execute(R"(anim.detach(scene.find("Prop")))", output), output);
		CHECK_FALSE(prop.GetParent());
		CHECK_FALSE(prop.HasComponent<BoneAttachmentComponent>());
		CHECK(Test::Near(scene.GetWorldPosition(prop), swung));
		scene.OnRuntimeStop();
		AssetManager::Clear();
	}

	TEST_CASE("Animator layer: a clip over one bone's subtree, fading in and out")
	{
		Test::TemporaryProject project;
		const MeshData mesh = ImportTestMesh(project);
		const size_t hat = static_cast<size_t>(mesh.Skeleton.FindNode("Hat"));
		auto hatAt = [&](const AnimatorComponent& animator) {
			Pose pose;
			AnimationSystem::EvaluatePose(mesh, &animator, pose);
			std::vector<glm::mat4> globals;
			Animation::ComputeGlobalTransforms(mesh.Skeleton, pose, globals);
			return glm::vec3(globals[hat][3]);
		};

		// The body stands straight (Bend at 0); the layer bends from Upper down (Bend at 1).
		AnimatorComponent animator;
		animator.Clip = animator.RuntimeClip = "Bend";
		animator.LayerClip = animator.RuntimeLayerClip = "Bend";
		animator.LayerBone = "Upper";
		animator.RuntimeLayerTime = 1.0f;
		animator.RuntimeLayerWeight = 1.0f;
		CHECK(Test::Near(hatAt(animator), glm::vec3(-1.0f, 1.0f, 0.0f)));
		// Half weight: half way round the bend (normalized lerp of 0 and 90 degrees: 45).
		animator.RuntimeLayerWeight = 0.5f;
		const float r = std::sqrt(0.5f);
		CHECK(Test::Near(hatAt(animator), glm::vec3(-r, 1.0f + r, 0.0f)));
		// A mask below the bent bone leaves the bend out.
		animator.RuntimeLayerWeight = 1.0f;
		animator.LayerBone = "Hat";
		CHECK(Test::Near(hatAt(animator), glm::vec3(0.0f, 2.0f, 0.0f)));
		animator.LayerBone = "Missing";
		CHECK(Test::Near(hatAt(animator), glm::vec3(0.0f, 2.0f, 0.0f)));

		// Updates: a new layer fades in over BlendDuration, a weight of 0 fades it out, time loops at LayerSpeed.
		AnimatorComponent live;
		live.Clip = "Bend";
		live.BlendDuration = 0.2f;
		live.LayerClip = "Bend";
		live.LayerBone = "Upper";
		live.LayerSpeed = 0.5f;
		AnimationSystem::UpdateAnimator(live, &mesh, 0.1f);
		CHECK(live.RuntimeLayerClip == "Bend");
		CHECK(live.RuntimeLayerWeight == doctest::Approx(0.5f));
		AnimationSystem::UpdateAnimator(live, &mesh, 0.1f);
		CHECK(live.RuntimeLayerWeight == doctest::Approx(1.0f));
		CHECK(live.RuntimeLayerTime == doctest::Approx(0.1f));
		live.LayerWeight = 0.0f;
		AnimationSystem::UpdateAnimator(live, &mesh, 0.15f);
		CHECK(live.RuntimeLayerWeight == doctest::Approx(0.25f));
		AnimationSystem::UpdateAnimator(live, &mesh, 0.15f);
		CHECK(live.RuntimeLayerWeight == 0.0f);
		// A cleared clip fades out too, still playing, then lets go of the clip.
		live.LayerWeight = 1.0f;
		AnimationSystem::UpdateAnimator(live, &mesh, 0.2f);
		REQUIRE(live.RuntimeLayerWeight == doctest::Approx(1.0f));
		live.LayerClip.clear();
		AnimationSystem::UpdateAnimator(live, &mesh, 0.1f);
		CHECK(live.RuntimeLayerClip == "Bend");
		CHECK(live.RuntimeLayerWeight == doctest::Approx(0.5f));
		AnimationSystem::UpdateAnimator(live, &mesh, 0.1f);
		CHECK(live.RuntimeLayerWeight == 0.0f);
		CHECK(live.RuntimeLayerClip.empty());
		// A ragdoll's pose wins over the layer.
		live.RuntimePoseOverride = std::make_shared<Pose>(Animation::RestPose(mesh.Skeleton));
		live.RuntimeLayerWeight = 1.0f;
		live.RuntimeLayerTime = 1.0f;
		CHECK(Test::Near(hatAt(live), glm::vec3(0.0f, 2.0f, 0.0f)));
	}

	TEST_CASE("Bone attachments without the bone's rotation hang plumb; Lua layers")
	{
		Test::TemporaryProject project;
		project.WriteAsset("Models/Bar.gltf", Test::MakeSkinnedGltf());
		AssetManager::Clear();

		Scene scene;
		scene.SetAudioDeviceEnabled(false);
		Entity bar = scene.CreateEntity("Bar");
		bar.GetComponent<TransformComponent>().Translation = { 2.0f, 0.0f, 0.0f };
		bar.AddComponent<MeshComponent>().Mesh = "Models/Bar.gltf";
		AnimatorComponent& animator = bar.AddComponent<AnimatorComponent>();
		animator.Clip = animator.RuntimeClip = "Bend";
		animator.RuntimeTime = 1.0f;
		Entity lantern = scene.CreateEntity("Lantern");
		scene.SetParent(lantern, bar, false);
		BoneAttachmentComponent& attachment = lantern.AddComponent<BoneAttachmentComponent>();
		attachment.Bone = "Hat";
		attachment.FollowRotation = false;
		lantern.GetComponent<TransformComponent>().Translation = { 0.0f, -0.5f, 0.0f };

		// Hat sits at (-1, 1, 0) in the bent pose; the offset stays straight down, the rotation the bar's.
		CHECK(Test::Near(scene.GetWorldPosition(lantern), glm::vec3(1.0f, 0.5f, 0.0f)));
		CHECK(Test::Near(scene.GetWorldRotation(lantern) * glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f)));
		scene.SetWorldTransform(lantern, glm::translate(glm::mat4(1.0f), glm::vec3(1.0f, 0.0f, 0.0f)));
		CHECK(Test::Near(lantern.GetComponent<TransformComponent>().Translation, glm::vec3(0.0f, -1.0f, 0.0f)));

		const ComponentInfo* info = ComponentRegistry::Find("Animator");
		REQUIRE(info);
		CHECK(info->Defaults().contains("LayerClip"));
		CHECK_FALSE(info->Defaults().contains("LayerTime"));

		scene.OnRuntimeStart();
		std::string output;
		const bool ok = scene.GetScriptEngine()->Execute(R"(
			local bar = scene.find("Bar")
			anim.set_layer(bar, "Bend", "Upper", 0.8, 0)
			local a = bar:get("Animator")
			assert(a.LayerClip == "Bend" and a.LayerBone == "Upper" and math.abs(a.LayerWeight - 0.8) < 1e-5 and a.LayerSpeed == 0, "set_layer")
			assert(not pcall(anim.set_layer, bar, "Missing", "Upper"), "unknown layer clips error")
			assert(not pcall(anim.set_layer, bar, "Bend", "Missing"), "unknown layer bones error")
		)", output);
		REQUIRE_MESSAGE(ok, output);
		Test::Simulate(scene, 0.5f);
		CHECK(animator.RuntimeLayerWeight == doctest::Approx(0.8f));
		REQUIRE_MESSAGE(scene.GetScriptEngine()->Execute(R"(
			anim.clear_layer(scene.find("Bar"))
			assert(scene.find("Bar"):get("Animator").LayerWeight == 0, "clear_layer")
		)", output), output);
		Test::Simulate(scene, 0.5f);
		CHECK(animator.RuntimeLayerWeight == 0.0f);
		REQUIRE_MESSAGE(scene.GetScriptEngine()->Execute(R"(assert(anim.layer_weight(scene.find("Bar")) == 0, "layer_weight"))", output), output);
		scene.OnRuntimeStop();
		AssetManager::Clear();
	}

	TEST_CASE("Stride: the feet go further, the knees bend as they did, the trunk leans and the feet stay")
	{
		const Skeleton skeleton = MakeFigure();
		const std::optional<Animation::StrideRig> rig = Animation::StrideRig::Find(skeleton);
		REQUIRE(rig);
		CHECK_FALSE(Animation::StrideRig::Find(Skeleton{}));

		const auto at = [&](const std::vector<glm::mat4>& globals, int32_t node) { return glm::vec3(globals[static_cast<size_t>(node)][3]); };
		const std::vector<glm::mat4> before = GlobalsOf(skeleton, Animation::RestPose(skeleton));

		Animation::StrideAdjustment adjustment;
		CHECK(adjustment.IsNeutral());
		adjustment.FootOffsets = { glm::vec3(0.0f, 0.0f, 0.2f), glm::vec3(0.0f, 0.05f, -0.2f) };
		adjustment.LeanForward = 12.0f;
		Pose pose = Animation::RestPose(skeleton);
		Animation::ApplyStride(skeleton, *rig, adjustment, pose);
		std::vector<glm::mat4> after = GlobalsOf(skeleton, pose);
		for (size_t i = 0; i < 2; i++)
		{
			const Animation::StrideRig::Leg& leg = rig->Legs[i];
			CHECK(glm::distance(at(after, leg.Foot), at(before, leg.Foot) + adjustment.FootOffsets[i]) < 0.002f);
			CHECK(glm::distance(at(after, leg.Ball), at(before, leg.Ball) + adjustment.FootOffsets[i]) < 0.002f); // the foot keeps its angle
			CHECK(glm::distance(at(after, leg.Thigh), at(after, leg.Calf)) == doctest::Approx(glm::distance(at(before, leg.Thigh), at(before, leg.Calf))));
			CHECK(at(after, leg.Calf).z > 0.5f * (at(after, leg.Thigh).z + at(after, leg.Foot).z)); // the knee still forward
		}
		const glm::vec3 up = at(after, rig->Neck) - at(after, rig->Pelvis);
		CHECK(glm::degrees(std::atan2(up.z, up.y)) > 6.0f);
		CHECK(glm::degrees(std::atan2(up.z, up.y)) < 12.5f);

		// Out of reach: the hips come down, never more than a hand, and nothing breaks.
		adjustment = {};
		adjustment.FootOffsets[0] = glm::vec3(0.0f, 0.0f, 0.45f);
		pose = Animation::RestPose(skeleton);
		Animation::ApplyStride(skeleton, *rig, adjustment, pose);
		after = GlobalsOf(skeleton, pose);
		CHECK(at(after, rig->Pelvis).y < 0.95f);
		CHECK(at(after, rig->Pelvis).y > 0.84f);
		adjustment.FootOffsets[0] = glm::vec3(0.0f, 0.0f, 3.0f);
		pose = Animation::RestPose(skeleton);
		Animation::ApplyStride(skeleton, *rig, adjustment, pose);
		for (const NodeTransform& node : pose)
			CHECK(std::isfinite(node.Rotation.w + node.Rotation.x + node.Translation.y));

		CHECK(Animation::IsFootDown(0.0f, 0.4f, 0));
		CHECK_FALSE(Animation::IsFootDown(0.45f, 0.4f, 0));
		CHECK_FALSE(Animation::IsFootDown(0.0f, 0.4f, 1));
		CHECK(Animation::IsFootDown(0.6f, 0.4f, 1));
		CHECK_FALSE(Animation::IsFootDown(0.0f, 0.0f, 0));
	}

	TEST_CASE("Gait: a planted foot stands still in the world while the speed wavers and he turns; gaits change in step")
	{
		MeshData mesh;
		mesh.Name = "Figure";
		mesh.Skeleton = MakeFigure();
		mesh.Animations = { MakeGait(mesh.Skeleton, "Walk", 1.2f, 1.0f, 0.45f), MakeGait(mesh.Skeleton, "Run", 0.8f, 2.0f, 0.3f) };
		const int32_t balls[2] = { mesh.Skeleton.FindNode("ball_l"), mesh.Skeleton.FindNode("ball_r") };

		AnimatorComponent animator;
		animator.Clip = "Walk";
		constexpr float dt = 1.0f / 60.0f;
		glm::vec3 position(0.0f);
		float yaw = 0.0f;
		glm::vec3 last[2]{};
		bool wasDown[2] = { false, false };
		float worst = 0.0f, worstHeight = 0.0f;
		int measured = 0;
		std::string error;
		for (int i = 0; i < 600; i++)
		{
			// Two seconds a gait; the speed 15% off what the clip is played for, and a slow turn.
			const bool run = (i / 120) % 2 == 1;
			const char* clip = run ? "Run" : "Walk";
			const float phaseBefore = animator.RuntimeClip.empty() ? 0.0f : animator.RuntimeTime / mesh.FindAnimation(animator.RuntimeClip)->Duration;
			const bool change = animator.Clip != clip;
			REQUIRE(AnimationSystem::Play(animator, &mesh, clip, 0.2f, true, error, AnimationSystem::Start{ .InStep = true }));
			animator.StrideContact = run ? 0.3f : 0.45f;
			const float speed = (run ? 2.0f : 1.0f) * (1.0f + 0.15f * std::sin(static_cast<float>(i) * 0.05f));
			yaw += 0.3f * dt;
			position += glm::vec3(std::sin(yaw), 0.0f, std::cos(yaw)) * speed * dt;
			const glm::mat4 world = glm::rotate(glm::translate(glm::mat4(1.0f), position), yaw, glm::vec3(0.0f, 1.0f, 0.0f));
			AnimationSystem::UpdateAnimator(animator, &mesh, dt);
			AnimationSystem::UpdateStride(animator, &mesh, world, dt);

			const float phase = animator.RuntimeTime / mesh.FindAnimation(animator.RuntimeClip)->Duration;
			if (change)
			{
				const float forward = phase - phaseBefore - std::floor(phase - phaseBefore);
				CHECK(forward < 0.05f); // the same part of the cycle, a frame on
			}
			if (!animator.RuntimePreviousClip.empty())
				CHECK(animator.RuntimePreviousTime / mesh.FindAnimation(animator.RuntimePreviousClip)->Duration == doctest::Approx(phase).epsilon(0.03));

			Pose pose;
			AnimationSystem::EvaluatePose(mesh, &animator, pose);
			const std::vector<glm::mat4> globals = GlobalsOf(mesh.Skeleton, pose);
			for (int f = 0; f < 2; f++)
			{
				const glm::vec3 ball = glm::vec3(world * globals[static_cast<size_t>(balls[f])][3]);
				const bool down = Animation::IsFootDown(phase, animator.StrideContact, f);
				if (down && wasDown[f] && animator.RuntimeFeet[static_cast<size_t>(f)].Held)
				{
					worst = std::max(worst, glm::length(glm::vec2(ball.x - last[f].x, ball.z - last[f].z)) / dt);
					measured++;
				}
				worstHeight = std::max(worstHeight, -ball.y);
				last[f] = ball;
				wasDown[f] = down;
			}
		}
		CHECK(measured > 300);
		CHECK_MESSAGE(worst < 0.05f, "a planted foot slid at ", worst, " m/s");
		CHECK(worstHeight < 0.01f);

		// Another clip by itself (a blow, a fall) puts the gait back; the feet let go.
		animator.LeanForward = 10.0f;
		animator.Stride = 1.2f;
		REQUIRE(AnimationSystem::Play(animator, &mesh, "Run", 0.1f, false, error));
		CHECK(animator.Stride == 1.0f);
		CHECK(animator.StrideContact == 0.0f);
		CHECK(animator.LeanForward == 0.0f);
		for (int i = 0; i < 90; i++)
		{
			AnimationSystem::UpdateAnimator(animator, &mesh, dt);
			AnimationSystem::UpdateStride(animator, &mesh, glm::mat4(1.0f), dt);
		}
		CHECK(glm::length(animator.RuntimeFeet[0].Offset) == 0.0f);
	}

	TEST_CASE("A planted crossfade: the feet stay on the floor, step over one after the other and do not slide")
	{
		const Skeleton skeleton = MakeFigure();
		const std::optional<Animation::StrideRig> rig = Animation::StrideRig::Find(skeleton);
		REQUIRE(rig);
		// From upright to a squat with the left foot ahead and the right one behind.
		const Pose from = Animation::RestPose(skeleton);
		Pose to = from;
		to[static_cast<size_t>(rig->Pelvis)].Translation.y -= 0.35f;
		Animation::StrideAdjustment feet;
		feet.FootOffsets = { glm::vec3(0.0f, 0.35f, 0.1f), glm::vec3(0.0f, 0.35f, -0.2f) };
		Animation::ApplyStride(skeleton, *rig, feet, to);

		const auto ankles = [&](const Pose& pose) {
			const std::vector<glm::mat4> globals = GlobalsOf(skeleton, pose);
			return std::array<glm::vec3, 2>{ glm::vec3(globals[static_cast<size_t>(rig->Legs[0].Foot)][3]), glm::vec3(globals[static_cast<size_t>(rig->Legs[1].Foot)][3]) };
		};
		const std::array<glm::vec3, 2> start = ankles(from), end = ankles(to);
		std::array<glm::vec3, 2> last = start;
		float hips = 1e9f;
		for (int i = 0; i <= 100; i++)
		{
			const float t = static_cast<float>(i) / 100.0f;
			Pose pose;
			Animation::BlendPoses(from, to, t * t * (3.0f - 2.0f * t), pose);
			Animation::PlantBlend(skeleton, *rig, from, to, t, pose);
			const std::array<glm::vec3, 2> now = ankles(pose);
			CAPTURE(t);
			CHECK(glm::distance(now[0], t <= 0.5f ? start[0] : now[0]) < 2e-3f); // the nearer one waits
			CHECK(glm::distance(now[1], t >= 0.5f ? end[1] : now[1]) < 2e-3f);   // for the farther one
			for (size_t leg = 0; leg < 2; leg++)
			{
				CHECK(now[leg].y > std::min(start[leg].y, end[leg].y) - 2e-3f);
				CHECK(now[leg].y < std::max(start[leg].y, end[leg].y) + 0.055f);
				CHECK(glm::distance(now[leg], last[leg]) < 0.015f);
			}
			const float height = GlobalsOf(skeleton, pose)[static_cast<size_t>(rig->Pelvis)][3].y;
			CHECK(height <= hips + 1e-4f); // down all the way, never up again
			hips = height;
			last = now;
		}
		CHECK(glm::distance(last[0], end[0]) < 2e-3f);
	}

	TEST_CASE("A crossfade broken off by another clip goes on from the pose it was in")
	{
		Test::TemporaryProject project;
		const MeshData mesh = ImportTestMesh(project);
		AnimatorComponent animator;
		animator.Clip = "Slide";
		std::string error;
		AnimationSystem::UpdateAnimator(animator, &mesh, 0.1f);
		AnimationSystem::UpdateAnimator(animator, &mesh, 0.1f);
		REQUIRE(AnimationSystem::Play(animator, &mesh, "Bend", 0.4f, true, error));
		AnimationSystem::UpdateAnimator(animator, &mesh, 0.1f);
		AnimationSystem::UpdateAnimator(animator, &mesh, 0.1f); // a quarter in
		Pose before, after;
		AnimationSystem::EvaluatePose(mesh, &animator, before);
		REQUIRE(AnimationSystem::Play(animator, &mesh, "Slide", 0.4f, true, error, AnimationSystem::Start{ .Phase = 0.5f }));
		AnimationSystem::UpdateAnimator(animator, &mesh, 0.001f);
		AnimationSystem::EvaluatePose(mesh, &animator, after);
		REQUIRE(before.size() == after.size());
		for (size_t i = 0; i < before.size(); i++)
		{
			CHECK(glm::distance(before[i].Translation, after[i].Translation) < 1e-3f);
			CHECK(std::abs(glm::dot(before[i].Rotation, after[i].Rotation)) > 0.9999f);
		}
		CHECK(animator.RuntimeTime == doctest::Approx(0.5f * mesh.FindAnimation("Slide")->Duration));
	}
}
