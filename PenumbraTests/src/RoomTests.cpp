#include "TestHelpers.h"

#include "Penumbra/AI/LuminanceProvider.h"
#include "Penumbra/Physics/PhysicsWorld.h"
#include "Penumbra/Scene/BounceLight.h"
#include "Penumbra/Scene/RoomUtils.h"

using namespace Penumbra;

// Rooms (Scene/RoomUtils.h): the boxes that bound the lamps standing in them, for the renderer (GPU test in
// RendererTests.cpp) and perception alike.

namespace {

	// A closed room, 8 x 3 x 6 m inside, of grey plaster with a red west wall; Bounce 0.4.
	struct BounceRoom
	{
		Test::TemporaryProject Project;
		Scene SceneInstance;
		Entity Room, Lamp;

		BounceRoom()
		{
			SceneInstance.SetAudioDeviceEnabled(false);
			Room = SceneInstance.CreateEntity("Room");
			Room.Transform().Translation = { 0.0f, 1.5f, 0.0f };
			auto& bounds = Room.AddComponent<RoomComponent>();
			bounds.HalfExtents = { 4.0f, 1.5f, 3.0f };
			bounds.Bounce = 0.4f;
			Test::CreateBox(SceneInstance, "Floor", { 0.0f, -0.25f, 0.0f }, { 4.5f, 0.25f, 3.5f });
			Test::CreateBox(SceneInstance, "Ceiling", { 0.0f, 3.25f, 0.0f }, { 4.5f, 0.25f, 3.5f });
			Test::CreateBox(SceneInstance, "West", { -4.25f, 1.5f, 0.0f }, { 0.25f, 1.5f, 3.0f }, glm::vec4(0.8f, 0.1f, 0.1f, 1.0f));
			Test::CreateBox(SceneInstance, "East", { 4.25f, 1.5f, 0.0f }, { 0.25f, 1.5f, 3.0f });
			Test::CreateBox(SceneInstance, "North", { 0.0f, 1.5f, -3.25f }, { 4.0f, 1.5f, 0.25f });
			Test::CreateBox(SceneInstance, "South", { 0.0f, 1.5f, 3.25f }, { 4.0f, 1.5f, 0.25f });
			Lamp = AddLamp("Lamp", { -3.2f, 1.6f, 0.0f });
		}

		Entity AddLamp(const std::string& name, const glm::vec3& position)
		{
			Entity lamp = SceneInstance.CreateEntity(name);
			lamp.Transform().Translation = position;
			auto& light = lamp.AddComponent<PointLightComponent>();
			light.Color = glm::vec3(1.0f);
			light.Intensity = 10.0f;
			light.Range = 6.0f;
			light.Flicker = 0.0f;
			return lamp;
		}

		glm::vec3 Average(const glm::vec3& point) { return BounceAt(GatherRooms(SceneInstance), point).Average(); }
	};

}

TEST_SUITE("Scene")
{
	TEST_CASE("A lamp belongs to the smallest room holding it; a room turns with its entity and reaches RoomMargin beyond")
	{
		Scene scene;
		Entity hall = scene.CreateEntity("Hall");
		hall.Transform().Translation = { 0.0f, 2.0f, 0.0f };
		hall.AddComponent<RoomComponent>().HalfExtents = { 10.0f, 2.0f, 10.0f };
		Entity alcove = scene.CreateEntity("Alcove");
		alcove.Transform().Translation = { 6.0f, 1.5f, 0.0f };
		alcove.Transform().Rotation = glm::angleAxis(glm::radians(90.0f), glm::vec3(0.0f, 1.0f, 0.0f));
		alcove.AddComponent<RoomComponent>().HalfExtents = { 3.0f, 1.5f, 1.0f }; // long along world Z once turned
		scene.CreateEntity("Off").AddComponent<RoomComponent>().Enabled = false;

		const std::vector<RoomBox> rooms = GatherRooms(scene);
		REQUIRE(rooms.size() == 2);

		// In the alcove (turned: 1 m along world X, 3 m along world Z), the smaller room wins.
		const std::optional<RoomBox> inAlcove = FindRoom(rooms, { 6.5f, 1.0f, 2.5f });
		REQUIRE(inAlcove.has_value());
		CHECK(inAlcove->HalfExtents.x == doctest::Approx(3.0f));
		// Beyond the alcove's turned side (1.5 m along X from its centre), still in the hall.
		const std::optional<RoomBox> inHall = FindRoom(rooms, { 7.5f, 1.0f, 0.0f });
		REQUIRE(inHall.has_value());
		CHECK(inHall->HalfExtents.x == doctest::Approx(10.0f));
		// Outside every room (the disabled one is no room), and on the hall's floor.
		CHECK_FALSE(FindRoom(rooms, { 0.0f, 1.0f, 15.0f }).has_value());
		CHECK(FindRoom(rooms, { 0.0f, 0.0f, 0.0f }).has_value());

		// The margin: a wall's face just beyond the box is still lit, a step further is not.
		CHECK_FALSE(InsideRoom(*inAlcove, { 7.05f, 1.0f, 0.0f }));
		CHECK(InsideRoom(*inAlcove, { 7.05f, 1.0f, 0.0f }, RoomMargin));
		CHECK_FALSE(InsideRoom(*inAlcove, { 7.2f, 1.0f, 0.0f }, RoomMargin));
	}

	TEST_CASE("Inside a room only its share of the sky's light: the smallest room holding a point says, 1 outside every room")
	{
		Scene scene;
		Entity hall = scene.CreateEntity("Hall");
		hall.Transform().Translation = { 0.0f, 2.0f, 0.0f };
		auto& hallRoom = hall.AddComponent<RoomComponent>();
		hallRoom.HalfExtents = { 10.0f, 2.0f, 10.0f };
		hallRoom.SkyLight = 0.3f;
		Entity porch = scene.CreateEntity("Porch"); // an open porch inside the hall's box: the sky's light in full
		porch.Transform().Translation = { 8.0f, 1.5f, 0.0f };
		auto& porchRoom = porch.AddComponent<RoomComponent>();
		porchRoom.HalfExtents = { 1.5f, 1.5f, 2.0f };
		porchRoom.SkyLight = 1.0f;
		Entity cellar = scene.CreateEntity("Cellar");
		cellar.Transform().Translation = { 30.0f, -2.0f, 0.0f };
		auto& cellarRoom = cellar.AddComponent<RoomComponent>();
		cellarRoom.HalfExtents = { 3.0f, 1.5f, 3.0f };
		cellarRoom.SkyLight = -2.0f; // out of range: no light at all

		const std::vector<RoomBox> rooms = GatherRooms(scene);
		CHECK(SkyLightAt(rooms, { 0.0f, 1.0f, 0.0f }) == doctest::Approx(0.3f));
		CHECK(SkyLightAt(rooms, { 8.5f, 1.0f, 0.0f }) == doctest::Approx(1.0f));
		CHECK(SkyLightAt(rooms, { 30.0f, -2.0f, 1.0f }) == doctest::Approx(0.0f));
		CHECK(SkyLightAt(rooms, { 0.0f, 1.0f, 15.0f }) == doctest::Approx(1.0f));
		// Beyond the box (no margin, unlike the lamps): the wall's outer face takes the sky's light in full.
		CHECK(SkyLightAt(rooms, { 10.05f, 1.0f, 5.0f }) == doctest::Approx(1.0f));
	}

	TEST_CASE("Bounced light falls where the lamps' light lands: bright and tinted by the lit wall, dim far off, as much as Fill on average")
	{
		BounceRoom room;
		Scene& scene = room.SceneInstance;
		CHECK_FALSE(GatherRooms(scene).front().Probes); // not running: Fill, evenly
		scene.OnRuntimeStart();

		const RoomBox box = GatherRooms(scene).front();
		REQUIRE(box.Probes);
		REQUIRE(box.Fill.x > 0.0f);
		glm::vec3 total(0.0f);
		for (const BounceFaces& probe : box.Probes->Probes)
			for (const glm::vec3& face : probe)
				total += face;
		total /= static_cast<float>(box.Probes->Probes.size() * 6);
		CHECK(Math::Luminance(total) == doctest::Approx(Math::Luminance(box.Fill)).epsilon(0.001));

		const glm::vec3 byLamp(-2.5f, 1.5f, 0.0f), farAway(3.0f, 1.5f, 2.0f);
		CHECK(Math::Luminance(room.Average(byLamp)) > 2.0f * Math::Luminance(room.Average(farAway)));
		// The red wall the lamp stands by sends red back: onto what faces it, more than onto what turns its back.
		const std::vector<RoomBox> rooms = GatherRooms(scene);
		const glm::vec3 towards = FillAt(rooms, byLamp, { -1.0f, 0.0f, 0.0f }), away = FillAt(rooms, byLamp, { 1.0f, 0.0f, 0.0f });
		CHECK(towards.r > 2.0f * towards.g);
		CHECK(towards.r > 1.5f * away.r);
		CHECK(FillAt(rooms, { 0.0f, 1.5f, 5.0f }, { 1.0f, 0.0f, 0.0f }) == glm::vec3(0.0f)); // outside the room

		// The guards: a surface or a body takes the same light, from the same side.
		AnalyticLuminanceProvider provider(scene);
		provider.BeginFrame(0.0f);
		const PointLighting lighting = provider.GatherLighting(byLamp, {});
		CHECK(lighting.Ambient == doctest::Approx(Math::Luminance(room.Average(byLamp))));
		CHECK(lighting.AmbientFacing({ -1.0f, 0.0f, 0.0f }) == doctest::Approx(Math::Luminance(towards)));
		CHECK(lighting.AmbientFacing({ 1.0f, 0.0f, 0.0f }) == doctest::Approx(Math::Luminance(away)));
		CHECK(lighting.AmbientRounded({ -1.0f, 0.0f, 0.0f }) > lighting.AmbientRounded({ 1.0f, 0.0f, 0.0f }));
		CHECK(lighting.AmbientRounded({ -1.0f, 0.0f, 0.0f }) < Math::Luminance(towards)); // half of it looks elsewhere

		// The same again from the same scene.
		BounceRoom other;
		other.SceneInstance.OnRuntimeStart();
		CHECK(GatherRooms(other.SceneInstance).front().Probes->Probes == box.Probes->Probes);
	}

	TEST_CASE("Bounced light follows its lamps: gone when they go out, evenly spread when moved or lit later; a wall shades it")
	{
		BounceRoom room;
		Scene& scene = room.SceneInstance;
		Entity unlit = room.AddLamp("Unlit", { 3.2f, 1.6f, 0.0f });
		unlit.GetComponent<PointLightComponent>().Enabled = false;
		// A wall across the room with a gap at its south end: the east part gets what comes through.
		Test::CreateBox(scene, "Partition", { 1.0f, 1.5f, -0.5f }, { 0.1f, 1.5f, 2.5f });
		scene.OnRuntimeStart();
		const glm::vec3 west(-1.0f, 1.5f, -1.5f), east(3.0f, 1.5f, -1.5f);
		CHECK(Math::Luminance(room.Average(west)) > 10.0f * Math::Luminance(room.Average(east)));

		auto& light = room.Lamp.GetComponent<PointLightComponent>();
		const std::shared_ptr<const BounceGrid> before = GatherRooms(scene).front().Probes;
		CHECK(GatherRooms(scene).front().Probes == before); // kept while the lamps stay as they are
		const glm::vec3 full = room.Average(west);
		light.Intensity = 5.0f;
		CHECK(room.Average(west).r == doctest::Approx(full.r * 0.5f));
		light.Enabled = false;
		CHECK(room.Average(west) == glm::vec3(0.0f));
		// The lamp that was out when the scene started was traced too: lit, it lights its own side.
		unlit.GetComponent<PointLightComponent>().Enabled = true;
		CHECK(Math::Luminance(room.Average(east)) > 10.0f * Math::Luminance(room.Average(west)));
		// Carried off, and one that was not there at the start: evenly.
		unlit.Transform().Translation = { -2.0f, 1.0f, 0.0f };
		CHECK(room.Average(east).r == doctest::Approx(GatherRooms(scene).front().Fill.r));
		CHECK(room.Average(west).r == doctest::Approx(room.Average(east).r));
		unlit.GetComponent<PointLightComponent>().Enabled = false;
		room.AddLamp("New", { 0.0f, 2.0f, 0.0f });
		CHECK(room.Average(west).r == doctest::Approx(GatherRooms(scene).front().Fill.r));
		scene.OnRuntimeStop();
		CHECK_FALSE(GatherRooms(scene).front().Probes);
	}

	TEST_CASE("Open rooms: a lamp shines and bounces out through the doorway, not through the wall, and takes it along when it goes out")
	{
		// Two rooms of 6 x 3 x 6 m side by side, a doorway in the wall between them; the lamp in the west one.
		Test::TemporaryProject project;
		Scene scene;
		scene.SetAudioDeviceEnabled(false);
		std::array<Entity, 2> rooms;
		for (int i = 0; i < 2; i++)
		{
			rooms[static_cast<size_t>(i)] = scene.CreateEntity("Room");
			rooms[static_cast<size_t>(i)].Transform().Translation = { i * 6.2f - 3.1f, 1.5f, 0.0f };
			auto& bounds = rooms[static_cast<size_t>(i)].AddComponent<RoomComponent>();
			bounds.HalfExtents = { 3.1f, 1.5f, 3.0f };
			bounds.Bounce = 0.5f;
			bounds.Open = true;
		}
		Test::CreateBox(scene, "Floor", { 0.0f, -0.25f, 0.0f }, { 7.0f, 0.25f, 3.5f });
		Test::CreateBox(scene, "Ceiling", { 0.0f, 3.25f, 0.0f }, { 7.0f, 0.25f, 3.5f });
		Test::CreateBox(scene, "West", { -6.45f, 1.5f, 0.0f }, { 0.25f, 1.5f, 3.5f });
		Test::CreateBox(scene, "East", { 6.45f, 1.5f, 0.0f }, { 0.25f, 1.5f, 3.5f });
		Test::CreateBox(scene, "North", { 0.0f, 1.5f, -3.25f }, { 7.0f, 1.5f, 0.25f });
		Test::CreateBox(scene, "South", { 0.0f, 1.5f, 3.25f }, { 7.0f, 1.5f, 0.25f });
		Test::CreateBox(scene, "Between", { 0.0f, 1.5f, 0.75f }, { 0.1f, 1.5f, 2.25f }); // the doorway: z -3 to -1.5
		Entity lamp = scene.CreateEntity("Lamp");
		lamp.Transform().Translation = { -3.0f, 1.8f, -2.2f };
		auto& light = lamp.AddComponent<PointLightComponent>();
		light.Color = glm::vec3(1.0f);
		light.Intensity = 20.0f;
		light.Range = 7.0f;
		light.Flicker = 0.0f;
		light.CastShadows = true;
		scene.OnRuntimeStart();

		const glm::vec3 beside(-3.0f, 1.5f, 1.0f), through(2.5f, 1.0f, -2.2f), hidden(3.0f, 1.0f, 2.0f);
		AnalyticLuminanceProvider provider(scene);
		provider.BeginFrame(0.0f);
		// Straight through the doorway; not to where the wall is in the way, though light comes there off the others.
		CHECK_FALSE(provider.GatherLighting(through, {}).Lights.empty());
		CHECK(provider.GatherLighting(hidden, {}).Lights.empty());
		const float near = Math::Luminance(BounceAt(GatherRooms(scene), beside).Average()), far = Math::Luminance(BounceAt(GatherRooms(scene), hidden).Average());
		CHECK(far > 1e-4f);
		CHECK(near > 4.0f * far);
		// No more comes back than the lamp gives: the flux on the walls, over and over, at a half each time.
		CHECK(near < 20.0f * 4.0f * glm::pi<float>() / (2.0f * (6.2f * 3.0f + 6.0f * 3.0f + 6.2f * 6.0f)));
		// One lamp's part is all there is while it is the only one.
		CHECK(provider.LampLight(lamp, hidden) == doctest::Approx(provider.Illuminance(hidden, glm::vec3(0.0f), {})).epsilon(0.01));
		CHECK(provider.LampLight(lamp, through) == doctest::Approx(provider.Illuminance(through, glm::vec3(0.0f), {})).epsilon(0.01));

		light.Enabled = false;
		provider.BeginFrame(0.0f);
		CHECK(provider.Illuminance(hidden, glm::vec3(0.0f), {}) == 0.0f);
		CHECK(provider.LampLight(lamp, hidden) > 1e-4f); // what it would bring
		light.Enabled = true;

		// Shut (the default): the room keeps its light to itself.
		for (Entity room : rooms)
			room.GetComponent<RoomComponent>().Open = false;
		provider.BeginFrame(0.0f);
		CHECK(provider.GatherLighting(through, {}).Lights.empty());
		scene.OnRuntimeStop();
	}

	TEST_CASE("Open rooms with a door: a state holds what the light does with it open, and shut again it is as before")
	{
		// The two rooms above with a door leaf in the doorway, and what comes back off the walls with it here or there.
		struct Rooms
		{
			Test::TemporaryProject Project;
			Scene SceneInstance;
			Entity Lamp, Leaf;

			explicit Rooms(bool open)
			{
				SceneInstance.SetAudioDeviceEnabled(false);
				for (int i = 0; i < 2; i++)
				{
					Entity room = SceneInstance.CreateEntity("Room");
					room.Transform().Translation = { i * 6.2f - 3.1f, 1.5f, 0.0f };
					auto& bounds = room.AddComponent<RoomComponent>();
					bounds.HalfExtents = { 3.1f, 1.5f, 3.0f };
					bounds.Bounce = 0.5f;
					bounds.Open = true;
				}
				Test::CreateBox(SceneInstance, "Floor", { 0.0f, -0.25f, 0.0f }, { 7.0f, 0.25f, 3.5f });
				Test::CreateBox(SceneInstance, "Ceiling", { 0.0f, 3.25f, 0.0f }, { 7.0f, 0.25f, 3.5f });
				Test::CreateBox(SceneInstance, "West", { -6.45f, 1.5f, 0.0f }, { 0.25f, 1.5f, 3.5f });
				Test::CreateBox(SceneInstance, "East", { 6.45f, 1.5f, 0.0f }, { 0.25f, 1.5f, 3.5f });
				Test::CreateBox(SceneInstance, "North", { 0.0f, 1.5f, -3.25f }, { 7.0f, 1.5f, 0.25f });
				Test::CreateBox(SceneInstance, "South", { 0.0f, 1.5f, 3.25f }, { 7.0f, 1.5f, 0.25f });
				Test::CreateBox(SceneInstance, "Between", { 0.0f, 1.5f, 0.75f }, { 0.1f, 1.5f, 2.25f }); // the doorway: z -3 to -1.5
				Leaf = Test::CreateBox(SceneInstance, "Leaf", open ? Aside() : Across(), { 0.04f, 1.5f, 0.75f });
				Leaf.AddOrReplaceComponent<RigidBodyComponent>().Type = RigidBodyType::Kinematic;
				Lamp = SceneInstance.CreateEntity("Lamp");
				Lamp.Transform().Translation = { -3.0f, 1.8f, -2.2f };
				auto& light = Lamp.AddComponent<PointLightComponent>();
				light.Color = glm::vec3(1.0f);
				light.Intensity = 20.0f;
				light.Range = 7.0f;
				light.Flicker = 0.0f;
				light.CastShadows = true;
				SceneInstance.OnRuntimeStart();
			}
			static glm::vec3 Across() { return { 0.0f, 1.5f, -2.25f }; }
			static glm::vec3 Aside() { return { -0.2f, 1.5f, -0.75f }; } // slid along the wall
			void Put(const glm::vec3& position)
			{
				Leaf.Transform().Translation = position;
				SceneInstance.GetPhysicsWorld()->Teleport(Leaf, position, glm::quat(1.0f, 0.0f, 0.0f, 0.0f));
			}
			float At(const glm::vec3& point) { return Math::Luminance(BounceAt(GatherRooms(SceneInstance), point).Average()); }
		};
		const std::array<glm::vec3, 4> points = { { { 3.0f, 1.0f, 2.0f }, { 2.0f, 1.0f, -2.2f }, { 5.0f, 2.0f, 0.0f }, { -3.0f, 1.5f, 1.0f } } };

		Rooms open(true), shut(false);
		BounceLight& light = *shut.SceneInstance.GetBounceLight();
		std::array<float, 4> closed{};
		for (size_t i = 0; i < points.size(); i++)
			closed[i] = shut.At(points[i]);
		CHECK(closed[0] < 1e-4f); // nothing gets past the leaf
		CHECK(open.At(points[0]) > 1e-3f);

		shut.Put(Rooms::Aside());
		const int state = light.AddState(shut.SceneInstance, glm::vec3(0.0f, 1.5f, -1.5f), 2.5f);
		shut.Put(Rooms::Across());
		REQUIRE(state == 0);
		for (size_t i = 0; i < points.size(); i++)
			CHECK(shut.At(points[i]) == closed[i]); // nothing yet

		CHECK(light.SetState(state, 1.0f));
		for (size_t i = 0; i < points.size(); i++)
		{
			CAPTURE(i);
			CHECK(shut.At(points[i]) == doctest::Approx(open.At(points[i])).epsilon(0.03));
		}
		CHECK(light.SetState(state, 0.5f)); // half open
		CHECK(shut.At(points[0]) == doctest::Approx((closed[0] + open.At(points[0])) / 2).epsilon(0.05));
		CHECK(light.SetState(state, 0.0f));
		for (size_t i = 0; i < points.size(); i++)
			CHECK(shut.At(points[i]) == closed[i]);
		CHECK_FALSE(light.SetState(1, 1.0f));
		CHECK_FALSE(light.SetState(-1, 1.0f));

		// A room that keeps its light to itself has no states.
		BounceRoom plain;
		plain.SceneInstance.OnRuntimeStart();
		CHECK(plain.SceneInstance.GetBounceLight()->AddState(plain.SceneInstance, glm::vec3(0.0f), 2.0f) == -1);
	}
}
