#include "TestHelpers.h"

#include "Penumbra/Asset/AssetManager.h"
#include "Penumbra/Asset/Importers.h"
#include "Penumbra/Physics/PhysicsWorld.h"

#include <nlohmann/json.hpp>

using namespace Penumbra;

namespace {

	// A unit cube (-0.5 to 0.5) drawn as "Crate", and two collision proxies made of the same cube: "Crate_col", the
	// lower half (y -0.5 to 0), and "Lid_col.001" (a Blender copy's name), a small slab above it (y 0.55 to 0.65).
	std::string MakeCrateWithProxiesGltf()
	{
		std::vector<uint8_t> buffer;
		auto put = [&buffer](const auto& value) {
			const auto* bytes = reinterpret_cast<const uint8_t*>(&value);
			buffer.insert(buffer.end(), bytes, bytes + sizeof(value));
		};
		for (int i = 0; i < 8; i++)
			put(glm::vec3((i & 1) ? 0.5f : -0.5f, (i & 2) ? 0.5f : -0.5f, (i & 4) ? 0.5f : -0.5f));
		const uint16_t faces[36] = { 0, 2, 1, 1, 2, 3, 4, 5, 6, 5, 7, 6, 0, 1, 4, 1, 5, 4, 2, 6, 3, 3, 6, 7, 0, 4, 2, 2, 4, 6, 1, 3, 5, 3, 7, 5 };
		for (uint16_t index : faces)
			put(index);
		static const char* Alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
		std::string base64;
		for (size_t i = 0; i < buffer.size(); i += 3)
		{
			const uint32_t chunk = (uint32_t(buffer[i]) << 16) | (i + 1 < buffer.size() ? uint32_t(buffer[i + 1]) << 8 : 0) |
								   (i + 2 < buffer.size() ? uint32_t(buffer[i + 2]) : 0);
			base64 += Alphabet[(chunk >> 18) & 63];
			base64 += Alphabet[(chunk >> 12) & 63];
			base64 += i + 1 < buffer.size() ? Alphabet[(chunk >> 6) & 63] : '=';
			base64 += i + 2 < buffer.size() ? Alphabet[chunk & 63] : '=';
		}
		const nlohmann::json gltf = {
			{ "asset", { { "version", "2.0" } } },
			{ "scene", 0 },
			{ "scenes", { { { "nodes", { 0, 1, 2 } } } } },
			{ "nodes", {
				{ { "name", "Crate" }, { "mesh", 0 } },
				{ { "name", "Crate_col" }, { "mesh", 0 }, { "translation", { 0, -0.25, 0 } }, { "scale", { 1, 0.5, 1 } } },
				{ { "name", "Lid_col.001" }, { "mesh", 0 }, { "translation", { 0, 0.6, 0 } }, { "scale", { 0.5, 0.1, 0.5 } } } } },
			{ "meshes", { { { "primitives", { { { "attributes", { { "POSITION", 0 } } }, { "indices", 1 } } } } } } },
			{ "buffers", { { { "byteLength", buffer.size() }, { "uri", "data:application/octet-stream;base64," + base64 } } } },
			{ "bufferViews", { { { "buffer", 0 }, { "byteOffset", 0 }, { "byteLength", 96 } }, { { "buffer", 0 }, { "byteOffset", 96 }, { "byteLength", 72 } } } },
			{ "accessors", {
				{ { "bufferView", 0 }, { "componentType", 5126 }, { "count", 8 }, { "type", "VEC3" }, { "min", { -0.5, -0.5, -0.5 } }, { "max", { 0.5, 0.5, 0.5 } } },
				{ { "bufferView", 1 }, { "componentType", 5123 }, { "count", 36 }, { "type", "SCALAR" } } } },
		};
		return gltf.dump();
	}

	struct PhysicsFixture
	{
		Test::TemporaryProject Project;
		Scene SceneInstance;
		Entity Ground;

		PhysicsFixture()
		{
			SceneInstance.SetAudioDeviceEnabled(false);
			Ground = Test::CreateBox(SceneInstance, "Ground", { 0.0f, -0.5f, 0.0f }, { 20.0f, 0.5f, 20.0f });
		}

		Entity CreateDynamicBall(const glm::vec3& position)
		{
			Entity ball = SceneInstance.CreateEntity("Ball");
			ball.Transform().Translation = position;
			ball.AddComponent<SphereColliderComponent>().Radius = 0.5f;
			auto& body = ball.AddComponent<RigidBodyComponent>();
			body.Type = RigidBodyType::Dynamic;
			body.Mass = 2.0f;
			return ball;
		}
	};

}

TEST_SUITE("Physics")
{
	TEST_CASE("Dynamic bodies fall and rest on static colliders")
	{
		PhysicsFixture fixture;
		Entity ball = fixture.CreateDynamicBall({ 0.0f, 5.0f, 0.0f });
		fixture.SceneInstance.OnRuntimeStart();
		PhysicsWorld* physics = fixture.SceneInstance.GetPhysicsWorld();
		REQUIRE(physics);
		CHECK(physics->HasBody(ball.GetUUID()));
		CHECK(physics->HasBody(fixture.Ground.GetUUID()));

		Test::Simulate(fixture.SceneInstance, 0.5f);
		CHECK(ball.Transform().Translation.y < 4.0f);
		Test::Simulate(fixture.SceneInstance, 3.0f);
		CHECK(Test::Near(ball.Transform().Translation.y, 0.5f, 0.05f));
		fixture.SceneInstance.OnRuntimeStop();
	}

	TEST_CASE("Collision proxies: a model's `_col` nodes are its collision, never drawn; convex, so dynamic bodies use them too")
	{
		CHECK(GltfImporter::IsCollisionProxy("Crate_col"));
		CHECK(GltfImporter::IsCollisionProxy("Leg_col.003"));
		CHECK_FALSE(GltfImporter::IsCollisionProxy("_col"));
		CHECK_FALSE(GltfImporter::IsCollisionProxy("Crate_collar"));
		CHECK_FALSE(GltfImporter::IsCollisionProxy("Crate_col.lid"));
		CHECK_FALSE(GltfImporter::IsCollisionProxy("Crate"));

		PhysicsFixture fixture;
		fixture.Project.WriteAsset("Meshes/Crate.gltf", MakeCrateWithProxiesGltf());
		std::string error;
		const std::optional<MeshData> imported = GltfImporter::Import(fixture.Project.GetAssetDirectory() / "Meshes" / "Crate.gltf", error);
		REQUIRE_MESSAGE(imported, error);
		REQUIRE(imported->Submeshes.size() == 1); // only the crate is drawn
		CHECK(imported->Submeshes[0].Node == "Crate");
		CHECK(imported->Vertices.size() == 8);
		CHECK(Test::Near(imported->Bounds.Max, { 0.5f, 0.5f, 0.5f }, 1e-5f)); // the proxies are not part of its size
		REQUIRE(imported->CollisionHulls.size() == 2);
		CHECK(imported->CollisionHulls[0].size() == 8);
		CHECK(Test::Near(imported->CollisionHulls[1][7], { 0.25f, 0.65f, 0.25f }, 1e-5f)); // in the file's space

		// A static crate at (0, 0.5, 0) collides as its proxies: rays from above meet the lid and, beside it, the lower
		// half, never the drawn top.
		Entity crate = fixture.SceneInstance.CreateEntity("Crate");
		crate.Transform().Translation = { 0.0f, 0.5f, 0.0f };
		crate.AddComponent<MeshComponent>().Mesh = "Meshes/Crate.gltf";
		crate.AddComponent<MeshColliderComponent>();
		// A dynamic one, 4 m up and 3 m aside, falls onto the ground and rests on its lower half's bottom.
		Entity falling = fixture.SceneInstance.CreateEntity("Falling");
		falling.Transform().Translation = { 3.0f, 4.0f, 0.0f };
		falling.AddComponent<MeshComponent>().Mesh = "Meshes/Crate.gltf";
		falling.AddComponent<MeshColliderComponent>();
		falling.AddComponent<RigidBodyComponent>().Type = RigidBodyType::Dynamic;
		fixture.SceneInstance.OnRuntimeStart();
		PhysicsWorld& physics = *fixture.SceneInstance.GetPhysicsWorld();
		REQUIRE(physics.HasBody(crate.GetUUID()));
		REQUIRE(physics.HasBody(falling.GetUUID()));

		const UUID crateID = crate.GetUUID();
		auto onlyCrate = [&](UUID e) { return e == crateID; };
		const std::optional<RaycastHit> lid = physics.Raycast({ 0.0f, 5.0f, 0.0f }, { 0.0f, -1.0f, 0.0f }, 10.0f, onlyCrate);
		REQUIRE(lid);
		CHECK(Test::Near(lid->Point.y, 1.15f, 0.02f));
		const std::optional<RaycastHit> lower = physics.Raycast({ 0.4f, 5.0f, 0.4f }, { 0.0f, -1.0f, 0.0f }, 10.0f, onlyCrate);
		REQUIRE(lower);
		CHECK(Test::Near(lower->Point.y, 0.5f, 0.02f));
		CHECK_FALSE(physics.Raycast({ 0.4f, 0.8f, 0.4f }, { 0.0f, -1.0f, 0.0f }, 0.25f, onlyCrate)); // the drawn top half is empty

		Test::Simulate(fixture.SceneInstance, 3.0f);
		CHECK(Test::Near(falling.Transform().Translation.y, 0.5f, 0.05f));
		fixture.SceneInstance.OnRuntimeStop();
	}

	TEST_CASE("Raycasts report entity, point, normal and respect filters")
	{
		PhysicsFixture fixture;
		Entity wall = Test::CreateBox(fixture.SceneInstance, "Wall", { 0.0f, 1.0f, -5.0f }, { 2.0f, 1.0f, 0.1f });
		fixture.SceneInstance.OnRuntimeStart();
		PhysicsWorld& physics = *fixture.SceneInstance.GetPhysicsWorld();

		std::optional<RaycastHit> hit = physics.Raycast({ 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, -1.0f }, 100.0f);
		REQUIRE(hit);
		CHECK(hit->Entity == wall.GetUUID());
		CHECK(Test::Near(hit->Distance, 4.9f, 0.01f));
		CHECK(Test::Near(hit->Normal, { 0.0f, 0.0f, 1.0f }, 0.01f));

		const UUID wallID = wall.GetUUID();
		CHECK_FALSE(physics.Raycast({ 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, -1.0f }, 100.0f, [&](UUID e) { return e != wallID; }).has_value());
		CHECK_FALSE(physics.Raycast({ 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, -1.0f }, 3.0f).has_value());
		CHECK_FALSE(physics.Raycast({ 0.0f, 1.0f, 0.0f }, glm::vec3(0.0f), 3.0f).has_value());

		const std::vector<UUID> overlaps = physics.OverlapSphere({ 0.0f, 1.0f, -5.0f }, 0.5f);
		CHECK(std::find(overlaps.begin(), overlaps.end(), wall.GetUUID()) != overlaps.end());
		fixture.SceneInstance.OnRuntimeStop();
	}

	TEST_CASE("Sphere casts are thick rays: they stop a radius short of a wall and do not slip through narrow gaps")
	{
		PhysicsFixture fixture;
		Entity wall = Test::CreateBox(fixture.SceneInstance, "Wall", { 0.0f, 1.0f, -5.0f }, { 2.0f, 1.0f, 0.1f });
		// Two posts with a 0.6 m gap centred on x = 4.
		Test::CreateBox(fixture.SceneInstance, "PostA", { 3.4f, 1.0f, -5.0f }, { 0.3f, 1.0f, 0.1f });
		Test::CreateBox(fixture.SceneInstance, "PostB", { 4.6f, 1.0f, -5.0f }, { 0.3f, 1.0f, 0.1f });
		fixture.SceneInstance.OnRuntimeStart();
		PhysicsWorld& physics = *fixture.SceneInstance.GetPhysicsWorld();

		std::optional<RaycastHit> hit = physics.SphereCast({ 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, -1.0f }, 0.25f, 100.0f);
		REQUIRE(hit);
		CHECK(hit->Entity == wall.GetUUID());
		CHECK(Test::Near(hit->Distance, 4.65f, 0.02f)); // the centre stops a radius before the face at z = -4.9
		CHECK(Test::Near(hit->Point.z, -4.9f, 0.02f));
		CHECK(Test::Near(hit->Normal, { 0.0f, 0.0f, 1.0f }, 0.05f));

		// A ray threads the gap, a sphere wider than it does not.
		CHECK_FALSE(physics.Raycast({ 4.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, -1.0f }, 10.0f).has_value());
		CHECK(physics.SphereCast({ 4.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, -1.0f }, 0.4f, 10.0f).has_value());
		CHECK_FALSE(physics.SphereCast({ 4.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, -1.0f }, 0.2f, 10.0f).has_value());

		// Starting against the wall: distance 0. Filters, short casts and degenerate input miss.
		std::optional<RaycastHit> touching = physics.SphereCast({ 0.0f, 1.0f, -4.8f }, { 0.0f, 0.0f, -1.0f }, 0.25f, 1.0f);
		REQUIRE(touching);
		CHECK(touching->Distance < 0.01f);
		const UUID wallID = wall.GetUUID();
		CHECK_FALSE(physics.SphereCast({ 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, -1.0f }, 0.25f, 100.0f, [&](UUID e) { return e != wallID; }).has_value());
		CHECK_FALSE(physics.SphereCast({ 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, -1.0f }, 0.25f, 3.0f).has_value());
		CHECK_FALSE(physics.SphereCast({ 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, -1.0f }, 0.0f, 10.0f).has_value());
		CHECK_FALSE(physics.SphereCast({ 0.0f, 1.0f, 0.0f }, glm::vec3(0.0f), 0.25f, 10.0f).has_value());
		fixture.SceneInstance.OnRuntimeStop();
	}

	TEST_CASE("Ragdoll hinges turn one way only: positive about the axis by the right-hand rule")
	{
		// A root high up (no gravity) and a shin hanging from it on a hinge about +X that may only turn
		// positive (0..90 degrees): a positive turn about +X swings the hanging part towards -Z.
		auto swing = [](float push) {
			PhysicsFixture fixture;
			fixture.SceneInstance.OnRuntimeStart();
			PhysicsWorld& physics = *fixture.SceneInstance.GetPhysicsWorld();
			physics.SetGravity(glm::vec3(0.0f));
			std::vector<RagdollPartDesc> parts(2);
			parts[0].Position = { 0.0f, 3.0f, 0.0f };
			parts[0].Radius = 0.1f;
			parts[0].HalfHeight = 0.2f;
			parts[0].Mass = 10.0f; // Stabilize() evens out large mass ratios between parts
			parts[1].Parent = 0;
			parts[1].Position = { 0.0f, 2.3f, 0.0f };
			parts[1].Radius = 0.08f;
			parts[1].HalfHeight = 0.2f;
			parts[1].Mass = 3.0f;
			parts[1].JointPosition = { 0.0f, 2.6f, 0.0f };
			parts[1].TwistAxis = { 0.0f, -1.0f, 0.0f };
			parts[1].Hinge = true;
			parts[1].HingeAxis = { 1.0f, 0.0f, 0.0f };
			parts[1].HingeMinDegrees = 0.0f;
			parts[1].HingeMaxDegrees = 90.0f;
			std::string error;
			const UUID owner(42);
			REQUIRE_MESSAGE(physics.CreateRagdoll(owner, parts, glm::vec3(0.0f), error), error);
			physics.AddRagdollImpulse(owner, { 0.0f, 0.0f, push }, { 0.0f, 2.1f, 0.0f });
			Test::Simulate(fixture.SceneInstance, 1.0f);
			std::vector<RagdollPartTransform> transforms;
			REQUIRE(physics.GetRagdollTransforms(owner, transforms));
			fixture.SceneInstance.OnRuntimeStop();
			// The hanging part's turn about X relative to the root (the pair also turns as a whole).
			const glm::quat relative = glm::inverse(transforms[0].Rotation) * transforms[1].Rotation;
			return glm::degrees(2.0f * std::atan2(relative.x, relative.w));
		};
		const float allowed = swing(-3.0f), blocked = swing(3.0f);
		CHECK(allowed > 20.0f);  // pushed towards -Z: turns positive, freely
		CHECK(blocked > -3.0f);  // pushed towards +Z: held at the limit (0)
	}

	TEST_CASE("Impulses, velocities, teleport and radial impulses")
	{
		PhysicsFixture fixture;
		Entity ball = fixture.CreateDynamicBall({ 0.0f, 0.5f, 0.0f });
		ball.GetComponent<RigidBodyComponent>().GravityFactor = 0.0f;
		fixture.SceneInstance.OnRuntimeStart();
		PhysicsWorld& physics = *fixture.SceneInstance.GetPhysicsWorld();

		physics.SetLinearVelocity(ball, { 2.0f, 0.0f, 0.0f });
		CHECK(Test::Near(physics.GetLinearVelocity(ball), { 2.0f, 0.0f, 0.0f }, 1e-3f));
		physics.Teleport(ball, { 0.0f, 3.0f, 0.0f }, glm::quat(1, 0, 0, 0));
		physics.SetLinearVelocity(ball, glm::vec3(0.0f));
		physics.AddImpulse(ball, { 0.0f, 0.0f, -4.0f }); // mass 2 -> 2 m/s
		CHECK(Test::Near(physics.GetLinearVelocity(ball).z, -2.0f, 0.01f));

		physics.SetLinearVelocity(ball, glm::vec3(0.0f));
		physics.AddRadialImpulse({ -1.0f, 3.0f, 0.0f }, 5.0f, 10.0f);
		CHECK(physics.GetLinearVelocity(ball).x > 0.5f);
		fixture.SceneInstance.OnRuntimeStop();
	}

	TEST_CASE("Character controller walks, stays grounded and is blocked by walls")
	{
		PhysicsFixture fixture;
		Test::CreateBox(fixture.SceneInstance, "Wall", { 0.0f, 1.0f, -3.0f }, { 3.0f, 1.0f, 0.2f });
		Entity player = fixture.SceneInstance.CreateEntity("Player");
		player.Transform().Translation = { 0.0f, 0.05f, 0.0f };
		player.AddComponent<CharacterControllerComponent>();
		fixture.SceneInstance.OnRuntimeStart();

		Test::Simulate(fixture.SceneInstance, 0.5f);
		CHECK(player.GetComponent<CharacterControllerComponent>().RuntimeGrounded);

		player.GetComponent<CharacterControllerComponent>().RuntimeDesiredVelocity = { 0.0f, 0.0f, -3.0f };
		Test::Simulate(fixture.SceneInstance, 3.0f);
		const glm::vec3 position = player.Transform().Translation;
		CHECK(position.z < -2.0f);  // walked forward
		CHECK(position.z > -2.85f); // ...but stopped at the wall (wall face at -2.8, radius 0.3)
		CHECK(Test::Near(position.y, 0.0f, 0.1f));
		fixture.SceneInstance.OnRuntimeStop();
	}

	TEST_CASE("A character whose controller is taken off is in nobody's way; given back, he stands where he was put")
	{
		Scene scene;
		Entity floor = scene.CreateEntity("Floor");
		floor.Transform().Translation = { 0.0f, -0.5f, 0.0f };
		floor.AddComponent<BoxColliderComponent>().HalfExtents = { 20.0f, 0.5f, 20.0f };
		Entity hidden = scene.CreateEntity("Hidden");
		hidden.Transform().Translation = { 2.0f, 0.05f, 0.0f };
		hidden.AddComponent<CharacterControllerComponent>();
		Entity walker = scene.CreateEntity("Walker");
		walker.Transform().Translation = { 0.0f, 0.05f, 0.0f };
		walker.AddComponent<CharacterControllerComponent>();
		scene.OnRuntimeStart();
		Test::Simulate(scene, 0.2f);
		REQUIRE(scene.GetPhysicsWorld()->HasCharacter(hidden.GetUUID()));

		hidden.RemoveComponent<CharacterControllerComponent>();
		Test::Simulate(scene, 0.1f);
		CHECK_FALSE(scene.GetPhysicsWorld()->HasCharacter(hidden.GetUUID()));
		walker.GetComponent<CharacterControllerComponent>().RuntimeDesiredVelocity = { 2.0f, 0.0f, 0.0f };
		Test::Simulate(scene, 2.0f);
		CHECK(scene.GetWorldPosition(walker).x > 3.0f); // straight through where the other had stood

		hidden.Transform().Translation = { -5.0f, 0.05f, 0.0f };
		hidden.AddComponent<CharacterControllerComponent>();
		Test::Simulate(scene, 0.2f);
		CHECK(scene.GetPhysicsWorld()->HasCharacter(hidden.GetUUID()));
		CHECK(scene.GetWorldPosition(hidden).x == doctest::Approx(-5.0f).epsilon(0.01));
		scene.OnRuntimeStop();
	}

	TEST_CASE("Contacts and trigger overlaps are reported")
	{
		PhysicsFixture fixture;
		Entity ball = fixture.CreateDynamicBall({ 0.0f, 3.0f, 0.0f });
		Entity trigger = fixture.SceneInstance.CreateEntity("Trigger");
		trigger.Transform().Translation = { 0.0f, 1.5f, 0.0f };
		trigger.AddComponent<BoxColliderComponent>().HalfExtents = { 1.0f, 0.2f, 1.0f };
		trigger.AddComponent<RigidBodyComponent>().IsTrigger = true;
		fixture.SceneInstance.OnRuntimeStart();
		PhysicsWorld& physics = *fixture.SceneInstance.GetPhysicsWorld();

		bool hitGround = false, hitTrigger = false;
		for (int frame = 0; frame < 180; frame++)
		{
			physics.Step(Timestep(1.0f / 60.0f));
			for (const ContactEvent& contact : physics.ConsumeContactEvents())
			{
				const bool involvesBall = contact.EntityA == ball.GetUUID() || contact.EntityB == ball.GetUUID();
				hitGround |= involvesBall && (contact.EntityA == fixture.Ground.GetUUID() || contact.EntityB == fixture.Ground.GetUUID());
				hitTrigger |= involvesBall && (contact.EntityA == trigger.GetUUID() || contact.EntityB == trigger.GetUUID());
			}
		}
		CHECK(hitTrigger);
		CHECK(hitGround);
		fixture.SceneInstance.OnRuntimeStop();
	}

	TEST_CASE("Runtime-spawned and destroyed entities gain and lose bodies")
	{
		PhysicsFixture fixture;
		fixture.SceneInstance.OnRuntimeStart();
		PhysicsWorld& physics = *fixture.SceneInstance.GetPhysicsWorld();
		const size_t before = physics.GetBodyCount();

		Entity ball = fixture.CreateDynamicBall({ 0.0f, 2.0f, 0.0f });
		fixture.SceneInstance.OnUpdateRuntime(Timestep(1.0f / 60.0f));
		CHECK(physics.HasBody(ball.GetUUID()));
		CHECK(physics.GetBodyCount() == before + 1);

		fixture.SceneInstance.DestroyEntity(ball);
		CHECK(physics.GetBodyCount() == before);
		fixture.SceneInstance.OnRuntimeStop();
	}

	TEST_CASE("Mesh colliders use the entity mesh")
	{
		PhysicsFixture fixture;
		Entity ramp = fixture.SceneInstance.CreateEntity("Ramp");
		ramp.Transform().Translation = { 10.0f, 2.0f, 0.0f };
		ramp.Transform().Scale = glm::vec3(4.0f);
		ramp.AddComponent<MeshComponent>().Mesh = "builtin:sphere";
		ramp.AddComponent<MeshColliderComponent>();
		fixture.SceneInstance.OnRuntimeStart();

		std::optional<RaycastHit> hit = fixture.SceneInstance.GetPhysicsWorld()->Raycast({ 10.0f, 10.0f, 0.0f }, { 0.0f, -1.0f, 0.0f }, 20.0f);
		REQUIRE(hit);
		CHECK(hit->Entity == ramp.GetUUID());
		CHECK(Test::Near(hit->Point.y, 4.0f, 0.05f));
		fixture.SceneInstance.OnRuntimeStop();
	}
}

TEST_SUITE("Physics")
{
	TEST_CASE("Characters crouch by changing height and cannot stand up under a low ceiling")
	{
		PhysicsFixture fixture;
		// A low passage: ceiling underside at 1.4 m, starting at z = -2.
		Test::CreateBox(fixture.SceneInstance, "Ceiling", { 0.0f, 1.9f, -6.0f }, { 3.0f, 0.5f, 4.0f });
		Entity player = fixture.SceneInstance.CreateEntity("Player");
		player.Transform().Translation = { 0.0f, 0.05f, 0.0f };
		auto& controller = player.AddComponent<CharacterControllerComponent>();
		fixture.SceneInstance.OnRuntimeStart();
		Test::Simulate(fixture.SceneInstance, 0.3f);

		// Standing, the passage blocks the character.
		controller.RuntimeDesiredVelocity = { 0.0f, 0.0f, -2.0f };
		Test::Simulate(fixture.SceneInstance, 1.5f);
		CHECK(player.Transform().Translation.z > -2.0f);

		// Crouched, it fits through.
		controller.Height = 1.1f;
		Test::Simulate(fixture.SceneInstance, 2.0f);
		CHECK(controller.Height == doctest::Approx(1.1f));
		CHECK(player.Transform().Translation.z < -3.0f);

		// Trying to stand up inside the passage is refused.
		controller.RuntimeDesiredVelocity = glm::vec3(0.0f);
		controller.Height = 1.8f;
		fixture.SceneInstance.OnUpdateRuntime(Timestep(1.0f / 60.0f));
		CHECK(controller.Height == doctest::Approx(1.1f));

		// Out in the open it stands up again.
		controller.RuntimeDesiredVelocity = { 0.0f, 0.0f, -2.0f };
		Test::Simulate(fixture.SceneInstance, 3.0f);
		controller.RuntimeDesiredVelocity = glm::vec3(0.0f);
		controller.Height = 1.8f;
		Test::Simulate(fixture.SceneInstance, 0.1f);
		CHECK(player.Transform().Translation.z < -10.0f);
		CHECK(controller.Height == doctest::Approx(1.8f));
		fixture.SceneInstance.OnRuntimeStop();
	}

	TEST_CASE("Triggers never block raycasts")
	{
		PhysicsFixture fixture;
		Entity trigger = fixture.SceneInstance.CreateEntity("Trigger");
		trigger.Transform().Translation = { 0.0f, 1.0f, -3.0f };
		trigger.AddComponent<SphereColliderComponent>().Radius = 1.0f;
		trigger.AddComponent<RigidBodyComponent>().IsTrigger = true;
		fixture.SceneInstance.OnRuntimeStart();
		std::optional<RaycastHit> hit = fixture.SceneInstance.GetPhysicsWorld()->Raycast({ 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, -1.0f }, 10.0f);
		CHECK_FALSE(hit.has_value());
		fixture.SceneInstance.OnRuntimeStop();
	}
}
