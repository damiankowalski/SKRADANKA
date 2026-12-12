#include "TestHelpers.h"

#include "Penumbra/Scene/RoomUtils.h"

using namespace Penumbra;

// Rooms (Scene/RoomUtils.h): the boxes that bound the lamps standing in them, for the renderer (GPU test in
// RendererTests.cpp) and perception alike.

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
}
