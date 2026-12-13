#include "TestHelpers.h"

#include "Penumbra/Asset/AssetManager.h"
#include "Penumbra/Renderer/LevelOfDetail.h"

#include <glm/gtc/matrix_transform.hpp>

using namespace Penumbra;

// Levels of detail and draw distance (Renderer/LevelOfDetail.h): the share of the screen a model stands on picks its
// level; the lighter levels are the files next to it. The renderer's use of them is tested in RendererTests.cpp.

namespace {

	BoundingBox Box(const glm::vec3& halfExtents)
	{
		BoundingBox box;
		box.Expand(-halfExtents);
		box.Expand(halfExtents);
		return box;
	}

}

TEST_SUITE("Renderer")
{
	TEST_CASE("A model's share of the screen is its bounding sphere's diameter over the view's height at its distance")
	{
		const glm::mat4 projection = glm::perspectiveRH_ZO(glm::radians(60.0f), 16.0f / 9.0f, 0.1f, 500.0f);
		const BoundingBox box = Box(glm::vec3(0.3f, 0.4f, 0.0f)); // a sphere of radius 0.5
		const glm::vec3 eye(0.0f);
		const glm::mat4 at10 = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.0f, -10.0f));
		// The view is 2 * 10 * tan(30) = 11.55 m tall at 10 m: a 1 m sphere covers 8.7% of it.
		CHECK(ScreenHeightShare(box, at10, eye, projection) == doctest::Approx(1.0f / (20.0f * std::tan(glm::radians(30.0f)))).epsilon(1e-4));
		// Twice as far: half the share; twice as big: twice the share; the eye inside it: the whole screen.
		const glm::mat4 at20 = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.0f, -20.0f));
		CHECK(ScreenHeightShare(box, at20, eye, projection) == doctest::Approx(ScreenHeightShare(box, at10, eye, projection) / 2.0f));
		CHECK(ScreenHeightShare(box, glm::scale(at20, glm::vec3(1.0f, 2.0f, 1.0f)), eye, projection) ==
			  doctest::Approx(ScreenHeightShare(box, at10, eye, projection)));
		CHECK(ScreenHeightShare(box, glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.0f, -0.4f)), eye, projection) == 1.0f);
		// The box's centre counts, not its origin: a box off its origin by 10 m is 10 m nearer.
		BoundingBox offset = box;
		offset.Min += glm::vec3(0.0f, 0.0f, 10.0f);
		offset.Max += glm::vec3(0.0f, 0.0f, 10.0f);
		CHECK(ScreenHeightShare(offset, at20, eye, projection) == doctest::Approx(ScreenHeightShare(box, at10, eye, projection)));
		// An orthographic view 20 m tall: 1 m is 5% at any distance.
		const glm::mat4 ortho = glm::orthoRH_ZO(-10.0f, 10.0f, -10.0f, 10.0f, 0.1f, 500.0f);
		CHECK(ScreenHeightShare(box, at10, eye, ortho) == doctest::Approx(0.05f));
		CHECK(ScreenHeightShare(box, at20, eye, ortho) == doctest::Approx(0.05f));
		// A model with no geometry is never left out.
		CHECK(ScreenHeightShare(BoundingBox{}, at20, eye, projection) == 1.0f);
	}

	TEST_CASE("The level of detail follows the share of the screen: full, lighter, lightest, then not drawn")
	{
		const LodThresholds thresholds;
		CHECK(SelectLevelOfDetail(1.0f, thresholds) == 0);
		CHECK(SelectLevelOfDetail(thresholds.Lod1, thresholds) == 0);
		CHECK(SelectLevelOfDetail(thresholds.Lod1 * 0.99f, thresholds) == 1);
		CHECK(SelectLevelOfDetail(thresholds.Lod2, thresholds) == 1);
		CHECK(SelectLevelOfDetail(thresholds.Lod2 * 0.99f, thresholds) == 2);
		CHECK(SelectLevelOfDetail(thresholds.Cull, thresholds) == 2);
		CHECK(SelectLevelOfDetail(thresholds.Cull * 0.99f, thresholds) == -1);
		CHECK(SelectLevelOfDetail(0.0f, thresholds) == -1);
		CHECK(SelectLevelOfDetail(std::numeric_limits<float>::quiet_NaN(), thresholds) == -1);

		// What it means at a 60-degree view: a cup (12 cm) is lighter from 2 m and gone past 30 m; a table
		// (2 m across) stays full to 20 m; a barrel stays on screen to 200 m.
		const glm::mat4 projection = glm::perspectiveRH_ZO(glm::radians(60.0f), 16.0f / 9.0f, 0.1f, 1000.0f);
		auto levelAt = [&](const glm::vec3& halfExtents, float distance) {
			return SelectLevelOfDetail(ScreenHeightShare(Box(halfExtents), glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.0f, -distance)),
				glm::vec3(0.0f), projection));
		};
		const glm::vec3 cup(0.04f, 0.05f, 0.04f), table(0.8f, 0.38f, 0.45f), barrel(0.3f, 0.45f, 0.3f);
		CHECK(levelAt(cup, 2.0f) == 1);
		CHECK(levelAt(cup, 10.0f) == 2);
		CHECK(levelAt(cup, 35.0f) == -1);
		CHECK(levelAt(table, 15.0f) == 0);
		CHECK(levelAt(table, 30.0f) == 1);
		CHECK(levelAt(table, 80.0f) == 2);
		CHECK(levelAt(barrel, 200.0f) == 2);
	}

	TEST_CASE("A mesh's lighter levels are the files next to it named _lod1 and _lod2, and none quietly when missing")
	{
		CHECK(AssetManager::MeshLevelPath("Models/Props/barrel/barrel_keg.glb", 1) == "Models/Props/barrel/barrel_keg_lod1.glb");
		CHECK(AssetManager::MeshLevelPath("Models/Props/barrel/barrel_keg.glb", 2) == "Models/Props/barrel/barrel_keg_lod2.glb");
		CHECK(AssetManager::MeshLevelPath("Models/a.b/crate", 1) == "Models/a.b/crate_lod1");
		CHECK(AssetManager::MeshLevelPath("Models/crate.glb", 0) == "Models/crate.glb");
		CHECK(AssetManager::MeshLevelPath("builtin:cube", 1).empty());
		CHECK(AssetManager::GetMeshLevel("builtin:cube", 1) == nullptr);
		CHECK(AssetManager::GetMeshLevel("builtin:cube", 0) != nullptr);

		std::string error;
		REQUIRE_MESSAGE(Project::Load(std::filesystem::path(PENUMBRA_DEMO_PROJECT_DIR) / "project.json", error), error);
		const std::string keg = "Models/Props/barrel/barrel_keg.glb";
		const auto full = AssetManager::GetMeshLevel(keg, 0);
		const auto lighter = AssetManager::GetMeshLevel(keg, 1);
		const auto lightest = AssetManager::GetMeshLevel(keg, 2);
		REQUIRE(full);
		REQUIRE(lighter);
		REQUIRE(lightest);
		CHECK(full == AssetManager::GetMesh(keg));
		CHECK(lightest->Indices.size() < lighter->Indices.size());
		CHECK(lighter->Indices.size() < full->Indices.size());
		// The same model: the same size to within a centimetre.
		CHECK(glm::length(lightest->Bounds.Max - full->Bounds.Max) < 0.01f);
		CHECK(glm::length(lightest->Bounds.Min - full->Bounds.Min) < 0.01f);
		// A model without lighter files (a character) has none, and asking again finds the same answer in the cache.
		CHECK(AssetManager::GetMeshLevel("Models/Props/barrel/no_such_barrel.glb", 1) == nullptr);
		CHECK(AssetManager::GetMeshLevel("Models/Props/barrel/no_such_barrel.glb", 1) == nullptr);
		Project::Unload();
	}
}
