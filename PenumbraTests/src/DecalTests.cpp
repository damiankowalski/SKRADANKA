#include "TestHelpers.h"

#include "Penumbra/Math/Math.h"
#include "Penumbra/Scene/Components.h"
#include "Penumbra/Scene/DecalUtils.h"
#include "Penumbra/Scene/Entity.h"
#include "Penumbra/Scene/Scene.h"

#include <glm/gtc/quaternion.hpp>

#include <cmath>
#include <limits>

using namespace Penumbra;

// Decals (Scene/DecalUtils.h): the math the renderer mirrors in shaders/ViewBindings.hlsli and perception uses for a
// backdrop's colour. The picture and the guards' view are compared in RendererTests.cpp.

TEST_SUITE("Renderer")
{
	TEST_CASE("Decals: a soft box broken up by a fixed noise, laid over the colour; the guards' reflectance agrees")
	{
		DecalBox decal;
		decal.Center = { 1.0f, 2.0f, 0.0f };
		decal.HalfExtents = { 0.5f, 0.8f, 0.1f };
		decal.Color = { 0.02f, 0.02f, 0.02f };
		decal.Strength = 0.8f;
		decal.Softness = 0.5f;
		decal.Breakup = 0.0f;
		decal.NoiseScale = 0.2f;

		CHECK(DecalCoverage(decal, decal.Center) == doctest::Approx(0.8f));               // the middle: all of it
		CHECK(DecalCoverage(decal, { 1.6f, 2.0f, 0.0f }) == 0.0f);                       // beyond a side
		CHECK(DecalCoverage(decal, { 1.0f, 2.0f, 0.12f }) == 0.0f);                      // beyond its depth
		const float nearSide = DecalCoverage(decal, { 1.45f, 2.0f, 0.0f });
		CHECK(nearSide > 0.0f);
		CHECK(nearSide < DecalCoverage(decal, { 1.3f, 2.0f, 0.0f }));                     // fading in from the side

		// Turned a quarter about y: its long side now runs along z.
		decal.ToLocal = glm::mat3_cast(glm::inverse(glm::angleAxis(glm::half_pi<float>(), glm::vec3(0.0f, 1.0f, 0.0f))));
		CHECK(DecalCoverage(decal, { 1.0f, 2.0f, 0.4f }) > 0.0f);
		CHECK(DecalCoverage(decal, { 1.4f, 2.0f, 0.0f }) == 0.0f);
		decal.ToLocal = glm::mat3(1.0f);

		// The noise: fixed, within 0..1, and varied.
		float low = 1.0f, high = 0.0f;
		for (int i = 0; i < 200; i++)
		{
			const glm::vec3 p(i * 0.37f, i * 0.11f - 5.0f, -i * 0.23f);
			const float n = DecalNoise(p);
			CHECK(n == DecalNoise(p));
			low = std::min(low, n);
			high = std::max(high, n);
		}
		CHECK(low >= 0.0f);
		CHECK(high <= 1.0f);
		CHECK(high - low > 0.4f);

		// Broken up: patchy inside, still nothing outside.
		decal.Breakup = 0.8f;
		int bare = 0, covered = 0;
		for (int i = 0; i < 100; i++)
		{
			const float cover = DecalCoverage(decal, decal.Center + glm::vec3((i % 10) * 0.08f - 0.36f, (i / 10) * 0.14f - 0.63f, 0.0f));
			bare += cover < 0.1f ? 1 : 0;
			covered += cover > 0.4f ? 1 : 0;
		}
		CHECK(bare > 5);
		CHECK(covered > 5);

		// The colour and the guards' reflectance (its luminance) agree, and a white wall turns sooty.
		const std::vector<DecalBox> decals = { decal };
		const glm::vec3 point = decal.Center + glm::vec3(0.05f, 0.1f, 0.0f);
		const glm::vec3 albedo(0.6f, 0.5f, 0.4f);
		CHECK(ApplyDecals(decals, point, Math::Luminance(albedo)) == doctest::Approx(Math::Luminance(ApplyDecals(decals, point, albedo))));
		decal.Breakup = 0.0f;
		CHECK(Math::Luminance(ApplyDecals({ decal }, decal.Center, glm::vec3(0.8f))) < 0.2f);
		CHECK(ApplyDecals({ decal }, { 5.0f, 5.0f, 5.0f }, glm::vec3(0.8f)) == glm::vec3(0.8f));
	}

	TEST_CASE("Decals: values that are not numbers (a script's 0/0) make a finite decal, never a broken picture")
	{
		Scene scene;
		Entity entity = scene.CreateEntity("Stain");
		auto& decal = entity.AddComponent<DecalComponent>();
		const float nan = std::numeric_limits<float>::quiet_NaN();
		decal.HalfExtents = glm::vec3(nan, 0.5f, nan);
		decal.Color = glm::vec3(nan, 0.2f, std::numeric_limits<float>::infinity());
		decal.Softness = decal.Breakup = decal.NoiseScale = decal.Wetness = nan;
		const std::vector<DecalBox> decals = GatherDecals(scene, glm::vec3(0.0f));
		REQUIRE(decals.size() == 1);
		const DecalBox& box = decals.front();
		auto finite = [](const glm::vec3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); };
		CHECK(finite(box.HalfExtents));
		CHECK(finite(box.Color));
		const glm::vec3 marked = ApplyDecals(decals, glm::vec3(0.0f), glm::vec3(0.5f));
		CHECK(finite(marked));
		decal.Strength = nan; // no strength: no decal
		CHECK(GatherDecals(scene, glm::vec3(0.0f)).empty());
	}
}
