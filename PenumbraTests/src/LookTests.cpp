#include "TestHelpers.h"

#include "Penumbra/AI/LuminanceProvider.h"
#include "Penumbra/Scene/Components.h"
#include "Penumbra/Scene/Entity.h"
#include "Penumbra/Scene/LightUtils.h"
#include "Penumbra/Scene/LookUtils.h"
#include "Penumbra/Scene/Scene.h"

#include <limits>

using namespace Penumbra;

TEST_SUITE("Look")
{
	TEST_CASE("Look volumes: the camera's place says how the picture looks; the smallest has the last word")
	{
		Scene scene;
		EnvironmentComponent base;
		base.Contrast = 1.0f;
		auto add = [&](const glm::vec3& at, const glm::vec3& half, float contrast) {
			Entity entity = scene.CreateEntity("Look");
			entity.Transform().Translation = at;
			auto& look = entity.AddComponent<LookVolumeComponent>();
			look.HalfExtents = half;
			look.EdgeFade = 1.0f;
			look.Contrast = contrast;
			return entity;
		};
		Entity small = add({ 0.0f, 0.0f, 0.0f }, glm::vec3(2.0f), 1.4f);
		add({ 0.0f, 0.0f, 0.0f }, glm::vec3(8.0f), 1.2f);

		CHECK(LookFrom(scene, { 0.0f, 0.0f, 0.0f }, base).Contrast == doctest::Approx(1.4f));
		CHECK(LookFrom(scene, { 5.0f, 0.0f, 0.0f }, base).Contrast == doctest::Approx(1.2f));
		CHECK(LookFrom(scene, { 9.0f, 0.0f, 0.0f }, base).Contrast == 1.0f);
		const float fading = LookFrom(scene, { 1.5f, 0.0f, 0.0f }, base).Contrast; // half way in: between the two
		CHECK(fading == doctest::Approx(1.3f));

		small.GetComponent<LookVolumeComponent>().Contrast = std::numeric_limits<float>::quiet_NaN();
		CHECK(LookFrom(scene, { 0.0f, 0.0f, 0.0f }, base).Contrast == doctest::Approx(1.2f));
		small.GetComponent<LookVolumeComponent>().Enabled = false;
		CHECK(LookFrom(scene, { 0.0f, 0.0f, 0.0f }, base).Contrast == doctest::Approx(1.2f));
	}

	TEST_CASE("Sunless volumes: the camera's place says whether the sun or the moon is drawn")
	{
		Scene scene;
		CHECK_FALSE(IsSunless(scene, glm::vec3(0.0f)));
		Entity cellar = scene.CreateEntity("Cellar");
		cellar.Transform().Translation = { 10.0f, -3.0f, 0.0f };
		cellar.Transform().Rotation = glm::angleAxis(glm::radians(90.0f), glm::vec3(0.0f, 1.0f, 0.0f)); // its long side along the world's Z
		auto& volume = cellar.AddComponent<SunlessVolumeComponent>();
		volume.HalfExtents = { 6.0f, 1.5f, 2.0f };
		CHECK(IsSunless(scene, { 10.0f, -3.0f, 5.0f }));
		CHECK_FALSE(IsSunless(scene, { 15.0f, -3.0f, 0.0f }));
		CHECK_FALSE(IsSunless(scene, { 10.0f, -1.0f, 5.0f })); // above its ceiling
		volume.HalfExtents.x = std::numeric_limits<float>::quiet_NaN();
		CHECK_FALSE(IsSunless(scene, { 10.0f, -3.0f, 5.0f }));
		volume.HalfExtents.x = 6.0f;
		volume.Enabled = false;
		CHECK_FALSE(IsSunless(scene, { 10.0f, -3.0f, 5.0f }));
	}

	TEST_CASE("A small light source climbs near the lamp and leaves the far light alone, for the guards too")
	{
		using LightUtils::DistanceAttenuation;
		CHECK(DistanceAttenuation(0.7f, 6.0f) == DistanceAttenuation(0.7f, 6.0f, 1.0f)); // the default: as before
		CHECK(DistanceAttenuation(0.2f, 6.0f, 0.35f) > 5.0f * DistanceAttenuation(0.2f, 6.0f));
		CHECK(DistanceAttenuation(4.0f, 6.0f, 0.35f) == doctest::Approx(DistanceAttenuation(4.0f, 6.0f)).epsilon(0.07));
		CHECK(DistanceAttenuation(6.0f, 6.0f, 0.35f) == 0.0f);
		CHECK(LightUtils::ClampSourceRadius(0.0f) == doctest::Approx(0.1f));
		CHECK(LightUtils::ClampSourceRadius(std::numeric_limits<float>::quiet_NaN()) == 1.0f);

		Scene scene;
		Entity lamp = scene.CreateEntity("Lamp");
		auto& light = lamp.AddComponent<PointLightComponent>();
		light.Flicker = 0.0f;
		light.Range = 6.0f;
		auto lit = [&](float distance) {
			AnalyticLuminanceProvider provider(scene);
			provider.BeginFrame(0.0f);
			return provider.Illuminance({ distance, 0.0f, 0.0f }, { -1.0f, 0.0f, 0.0f }, {});
		};
		const float nearBroad = lit(0.3f), farBroad = lit(4.0f);
		light.SourceRadius = 0.35f;
		CHECK(lit(0.3f) / nearBroad == doctest::Approx(DistanceAttenuation(0.3f, 6.0f, 0.35f) / DistanceAttenuation(0.3f, 6.0f)).epsilon(0.02));
		CHECK(lit(4.0f) == doctest::Approx(farBroad).epsilon(0.07));
	}
}
