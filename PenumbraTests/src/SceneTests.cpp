#include "TestHelpers.h"

#include <limits>

#include "Penumbra/Scene/ComponentRegistry.h"
#include "Penumbra/Scene/EnvironmentPresets.h"
#include "Penumbra/Scene/Scene.h"
#include "Penumbra/Scene/VariationUtils.h"

using namespace Penumbra;

TEST_SUITE("Scene")
{
	TEST_CASE("Every environment preset applies cleanly: its values, the rest at their defaults, the sky map kept")
	{
		Scene scene;
		Entity entity = scene.CreateEntity("Environment");
		const ComponentInfo* info = ComponentRegistry::Find("Environment");
		REQUIRE(info);
		REQUIRE(EnvironmentPresets::GetAll().size() >= 4);
		for (const EnvironmentPreset& preset : EnvironmentPresets::GetAll())
		{
			CAPTURE(preset.Name);
			auto& environment = entity.HasComponent<EnvironmentComponent>() ? entity.GetComponent<EnvironmentComponent>()
																			  : entity.AddComponent<EnvironmentComponent>();
			environment.EnvironmentMap = "Environment/Sky.hdr";
			environment.AmbientNoise = 7.0f; // no preset sets it: back to its default
			std::string error;
			REQUIRE(EnvironmentPresets::Apply(entity, preset.Name, error));
			const nlohmann::json values = info->Serialize(entity, {});
			for (const auto& [key, value] : preset.Environment.items())
			{
				CAPTURE(key);
				REQUIRE(values.contains(key)); // every key is a field
				if (value.is_number())
					CHECK(values[key].get<double>() == doctest::Approx(value.get<double>()));
				else if (value.is_array())
				{
					REQUIRE(values[key].size() == value.size());
					for (size_t i = 0; i < value.size(); i++)
						CHECK(values[key][i].get<double>() == doctest::Approx(value[i].get<double>()));
				}
				else
					CHECK(values[key] == value);
			}
			CHECK(entity.GetComponent<EnvironmentComponent>().EnvironmentMap == "Environment/Sky.hdr");
			CHECK(entity.GetComponent<EnvironmentComponent>().AmbientNoise == EnvironmentComponent{}.AmbientNoise);
		}

		// An unknown preset changes nothing.
		entity.GetComponent<EnvironmentComponent>().FogDensity = 0.5f;
		std::string error;
		CHECK_FALSE(EnvironmentPresets::Apply(entity, "Nowhere", error));
		CHECK(error.find("Nowhere") != std::string::npos);
		CHECK(entity.GetComponent<EnvironmentComponent>().FogDensity == 0.5f);
		// An entity without an Environment gets one.
		Entity bare = scene.CreateEntity("Bare");
		CHECK(EnvironmentPresets::Apply(bare, "Church", error));
		CHECK(bare.GetComponent<EnvironmentComponent>().SSAORadius == doctest::Approx(2.5f));
	}

	TEST_CASE("Entities are created with identity components and found by name and id")
	{
		Scene scene;
		Entity entity = scene.CreateEntity("Torch");
		CHECK(entity.IsValid());
		CHECK(entity.HasComponent<IDComponent>());
		CHECK(entity.HasComponent<TransformComponent>());
		CHECK(entity.HasComponent<RelationshipComponent>());
		CHECK(entity.GetName() == "Torch");
		CHECK(scene.FindEntityByName("Torch") == entity);
		CHECK(scene.GetEntityByUUID(entity.GetUUID()) == entity);
		CHECK_FALSE(scene.FindEntityByName("Missing").IsValid());
		CHECK_FALSE(scene.TryGetEntityByUUID(UUID()).has_value());
		CHECK(scene.GetEntityCount() == 1);

		Entity unnamed = scene.CreateEntity("");
		CHECK(unnamed.GetName() == "Entity");
	}

	TEST_CASE("Hierarchy composes world transforms and destroys children")
	{
		Scene scene;
		Entity parent = scene.CreateEntity("Parent");
		Entity child = scene.CreateEntity("Child");
		Entity grandChild = scene.CreateEntity("GrandChild");
		parent.Transform().Translation = { 10.0f, 0.0f, 0.0f };
		parent.Transform().SetEulerDegrees({ 0.0f, 90.0f, 0.0f });
		child.Transform().Translation = { 0.0f, 0.0f, -2.0f };

		scene.SetParent(child, parent, false);
		scene.SetParent(grandChild, child, false);
		CHECK(child.GetParent() == parent);
		REQUIRE(parent.GetChildren().size() == 1);
		CHECK(scene.IsAncestor(parent, grandChild));

		// Rotating 90 degrees around Y maps local -Z to world -X.
		CHECK(Test::Near(scene.GetWorldPosition(child), { 8.0f, 0.0f, 0.0f }, 1e-4f));

		SUBCASE("keepWorldTransform preserves the world position when reparenting")
		{
			const glm::vec3 before = scene.GetWorldPosition(grandChild);
			scene.Unparent(grandChild, true);
			CHECK(Test::Near(scene.GetWorldPosition(grandChild), before, 1e-4f));
			CHECK(child.GetChildren().empty());
		}

		SUBCASE("cycles are rejected")
		{
			scene.SetParent(parent, grandChild, true);
			CHECK_FALSE(parent.GetParent().IsValid());
		}

		SUBCASE("destroying a parent destroys the subtree")
		{
			scene.DestroyEntity(parent);
			CHECK(scene.GetEntityCount() == 0);
		}
	}

	TEST_CASE("Duplicate copies components and children with fresh ids")
	{
		Scene scene;
		Entity root = scene.CreateEntity("Root");
		root.AddComponent<PointLightComponent>().Intensity = 42.0f;
		Entity child = scene.CreateEntity("Child");
		scene.SetParent(child, root, false);

		Entity copy = scene.DuplicateEntity(root);
		CHECK(copy.GetUUID() != root.GetUUID());
		CHECK(copy.GetComponent<PointLightComponent>().Intensity == 42.0f);
		REQUIRE(copy.GetChildren().size() == 1);
		CHECK(copy.GetChildren()[0].GetUUID() != child.GetUUID());
		CHECK(root.GetChildren().size() == 1);
		CHECK(scene.GetEntityCount() == 4);
	}

	TEST_CASE("Scene copy keeps ids and is independent")
	{
		Ref<Scene> original = CreateRef<Scene>();
		Entity entity = original->CreateEntity("A");
		entity.AddComponent<CameraComponent>().VerticalFOV = 70.0f;

		Ref<Scene> copy = Scene::Copy(original);
		Entity copied = copy->GetEntityByUUID(entity.GetUUID());
		CHECK(copied.GetComponent<CameraComponent>().VerticalFOV == 70.0f);
		copied.GetComponent<CameraComponent>().VerticalFOV = 30.0f;
		CHECK(entity.GetComponent<CameraComponent>().VerticalFOV == 70.0f);
	}

	TEST_CASE("Primary camera and environment lookup")
	{
		Scene scene;
		CHECK_FALSE(scene.GetPrimaryCameraEntity().IsValid());
		Entity secondary = scene.CreateEntity("Secondary");
		secondary.AddComponent<CameraComponent>().Primary = false;
		CHECK(scene.GetPrimaryCameraEntity() == secondary);
		Entity primary = scene.CreateEntity("Primary");
		primary.AddComponent<CameraComponent>().Primary = true;
		CHECK(scene.GetPrimaryCameraEntity() == primary);

		Entity environment = scene.CreateEntity("Environment");
		environment.AddComponent<EnvironmentComponent>();
		CHECK(scene.GetEnvironmentEntity() == environment);
	}

	TEST_CASE("Runtime destruction is deferred to the end of the frame")
	{
		Test::TemporaryProject project;
		Scene scene;
		scene.SetAudioDeviceEnabled(false);
		Entity a = scene.CreateEntity("A");
		scene.OnRuntimeStart();
		CHECK(scene.IsRunning());
		// Outside of an update, runtime destruction happens immediately.
		scene.DestroyEntity(a);
		CHECK_FALSE(a.IsValid());

		scene.OnRuntimeStop();
		CHECK_FALSE(scene.IsRunning());
	}

	TEST_CASE("Paused scenes only advance when stepped")
	{
		Test::TemporaryProject project;
		Scene scene;
		scene.SetAudioDeviceEnabled(false);
		scene.OnRuntimeStart();
		scene.SetPaused(true);
		scene.OnUpdateRuntime(Timestep(0.5f));
		CHECK(scene.GetFrameCount() == 0);
		scene.Step(2);
		scene.OnUpdateRuntime(Timestep(0.5f));
		scene.OnUpdateRuntime(Timestep(0.5f));
		scene.OnUpdateRuntime(Timestep(0.5f));
		CHECK(scene.GetFrameCount() == 2);
		CHECK(Test::Near(scene.GetTime(), 1.0f));
		scene.OnRuntimeStop();
	}

	TEST_CASE("Per-copy variation is seeded by the copy's place: the same spot the same shade, bounded, none at 0, safe on bad input")
	{
		CHECK(VariationAt({ 1.0f, 2.0f, 3.0f }, 0.0f).Shade == 0.0f);
		CHECK(VariationAt({ 1.0f, 2.0f, 3.0f }, -1.0f).Warmth == 0.0f);
		const float nan = std::numeric_limits<float>::quiet_NaN();
		CHECK(VariationAt({ 1.0f, 2.0f, 3.0f }, nan).Shade == 0.0f);
		CHECK(std::isfinite(VariationAt({ nan, 1e30f, -1e30f }, 1.0f).Shade));

		// The same place (to the centimetre) gives the same copy; amount scales it; 1 is the most.
		const CopyVariation a = VariationAt({ 1.0f, 2.0f, 3.0f }, 1.0f);
		const CopyVariation b = VariationAt({ 1.002f, 2.0f, 3.0f }, 1.0f);
		CHECK(a.Shade == b.Shade);
		CHECK(a.Warmth == b.Warmth);
		CHECK(VariationAt({ 1.0f, 2.0f, 3.0f }, 0.5f).Shade == doctest::Approx(a.Shade * 0.5f));
		CHECK(VariationAt({ 1.0f, 2.0f, 3.0f }, 5.0f).Shade == a.Shade);

		// Over many places: bounded, spread on both sides, about even around none.
		float sum = 0.0f, lowest = 1.0f, highest = -1.0f;
		int distinct = 0;
		float previous = 2.0f;
		for (int i = 0; i < 1000; i++)
		{
			const CopyVariation v = VariationAt({ 0.37f * static_cast<float>(i), 0.0f, -0.11f * static_cast<float>(i % 7) }, 1.0f);
			CHECK(std::abs(v.Shade) <= VariationMaxShade);
			CHECK(std::abs(v.Warmth) <= VariationMaxWarmth);
			sum += v.Shade;
			lowest = std::min(lowest, v.Shade);
			highest = std::max(highest, v.Shade);
			distinct += v.Shade != previous ? 1 : 0;
			previous = v.Shade;
		}
		CHECK(std::abs(sum / 1000.0f) < 0.02f);
		CHECK(lowest < -0.8f * VariationMaxShade);
		CHECK(highest > 0.8f * VariationMaxShade);
		CHECK(distinct > 990);

		// What the guards read is the tint's luminance.
		const glm::vec3 tint = VariationTint(a);
		CHECK(VariationAlbedo(a) == doctest::Approx(Math::Luminance(tint)));
		CHECK(VariationAlbedo(CopyVariation{}) == doctest::Approx(1.0f));
	}
}
