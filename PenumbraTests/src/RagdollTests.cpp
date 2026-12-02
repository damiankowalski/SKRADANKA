#include "TestHelpers.h"

#include "Penumbra/Animation/Animation.h"
#include "Penumbra/Animation/RagdollSystem.h"
#include "Penumbra/Asset/Importers.h"

using namespace Penumbra;

// The humanoid ragdoll built from the demo characters' rig (Quaternius, Unreal bone names) and from a rig with
// Blender's names (Animation/RagdollSystem). Scene-level behaviour (falling, settling, carrying) is in LevelTests.cpp.

TEST_SUITE("Animation")
{
	TEST_CASE("A humanoid ragdoll is built from the characters' skeleton: 12 jointed parts sized to the rig")
	{
		std::string error;
		const std::optional<MeshData> male =
			GltfImporter::Import(std::filesystem::path(PENUMBRA_DEMO_PROJECT_DIR) / "Assets/Models/Characters/Male.glb", error);
		REQUIRE_MESSAGE(male.has_value(), error);
		std::vector<glm::mat4> globals;
		Animation::ComputeGlobalTransforms(male->Skeleton, Animation::RestPose(male->Skeleton), globals);

		std::vector<RagdollPartDesc> parts;
		std::vector<int32_t> nodes;
		REQUIRE_MESSAGE(RagdollSystem::BuildHumanoid(male->Skeleton, globals, 1.0f, 70.0f, parts, nodes, error), error);
		REQUIRE(parts.size() == 12);
		REQUIRE(nodes.size() == parts.size());
		CHECK(parts[0].Parent == -1);
		float mass = 0.0f;
		for (size_t i = 0; i < parts.size(); ++i)
		{
			CHECK(parts[i].Parent < static_cast<int32_t>(i)); // parents first
			CHECK(parts[i].Radius > 0.0f);
			mass += parts[i].Mass;
		}
		CHECK(mass == doctest::Approx(70.0f));
		CHECK(male->Skeleton.Nodes[static_cast<size_t>(nodes[3])].Name == "Head");
		CHECK(parts[3].Radius == doctest::Approx(0.22f).epsilon(0.1)); // a 1.8 m man: the reference size
		CHECK(parts[3].HalfHeight == 0.0f);                     // the head is a ball
		CHECK(parts[3].Position.y > parts[2].Position.y);       // above the chest
		CHECK(parts[9].Position.y < parts[8].Position.y);       // the shin below the thigh
		CHECK(parts[8].Position.x * parts[10].Position.x < 0.0f); // one leg each side

		// The same rig twice as large: twice the thickness.
		std::vector<glm::mat4> doubled = globals;
		for (glm::mat4& m : doubled)
			m = glm::scale(glm::mat4(1.0f), glm::vec3(2.0f)) * m;
		std::vector<RagdollPartDesc> large;
		REQUIRE(RagdollSystem::BuildHumanoid(male->Skeleton, doubled, 1.0f, 70.0f, large, nodes, error));
		CHECK(large[4].Radius == doctest::Approx(parts[4].Radius * 2.0f));

		// A rig without the humanoid bones is refused with a message.
		Skeleton tail;
		tail.Nodes.push_back({ "root", -1, {} });
		CHECK_FALSE(RagdollSystem::BuildHumanoid(tail, { glm::mat4(1.0f) }, 1.0f, 70.0f, parts, nodes, error));
		CHECK(error.find("hips") != std::string::npos);
	}

	TEST_CASE("A humanoid ragdoll is built from a rig with Blender's bone names")
	{
		// A stick figure 1.8 m tall: hips at 1 m, the head 0.836 m above them (the reference torso).
		const std::pair<const char*, glm::vec3> bones[] = {
			{ "hips", { 0.0f, 1.0f, 0.0f } }, { "spine", { 0.0f, 1.2f, 0.0f } }, { "chest", { 0.0f, 1.45f, 0.0f } },
			{ "head", { 0.0f, 1.836f, 0.0f } }, { "upperarm.l", { 0.2f, 1.6f, 0.0f } }, { "lowerarm.l", { 0.45f, 1.6f, 0.0f } },
			{ "wrist.l", { 0.7f, 1.6f, 0.0f } }, { "upperarm.r", { -0.2f, 1.6f, 0.0f } }, { "lowerarm.r", { -0.45f, 1.6f, 0.0f } },
			{ "wrist.r", { -0.7f, 1.6f, 0.0f } }, { "upperleg.l", { 0.1f, 0.95f, 0.0f } }, { "lowerleg.l", { 0.1f, 0.5f, 0.0f } },
			{ "foot.l", { 0.1f, 0.08f, 0.0f } }, { "upperleg.r", { -0.1f, 0.95f, 0.0f } }, { "lowerleg.r", { -0.1f, 0.5f, 0.0f } },
			{ "foot.r", { -0.1f, 0.08f, 0.0f } },
		};
		Skeleton skeleton;
		std::vector<glm::mat4> globals;
		for (const auto& [name, position] : bones)
		{
			skeleton.Nodes.push_back({ name, -1, {} });
			globals.push_back(glm::translate(glm::mat4(1.0f), position));
		}
		std::string error;
		std::vector<RagdollPartDesc> parts;
		std::vector<int32_t> nodes;
		REQUIRE_MESSAGE(RagdollSystem::BuildHumanoid(skeleton, globals, 1.0f, 70.0f, parts, nodes, error), error);
		REQUIRE(parts.size() == 12);
		CHECK(skeleton.Nodes[static_cast<size_t>(nodes[0])].Name == "hips");
		CHECK(parts[3].Radius == doctest::Approx(0.22f));
		CHECK(parts[9].Position.y < parts[8].Position.y);
	}
}
