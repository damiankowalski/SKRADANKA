#pragma once

#include "Penumbra/Core/Base.h"

#include <glm/glm.hpp>

#include <optional>
#include <vector>

// Rooms (RoomComponent): the boxes that bound the lamps standing in them. Shared by the renderer (mirrored in
// shaders/Lighting.hlsli, InsideRoom, and Fog.hlsl) and the perception system, so a guard sees a lamp light exactly
// where the player sees it. Change both or neither.

namespace Penumbra {

	class Scene;

	// A room's lamps light this far beyond its box (metres): the walls' faces, a little into a doorway. Keep in step
	// with RoomMargin in shaders/Lighting.hlsli.
	constexpr float RoomMargin = 0.1f;

	struct RoomBox
	{
		glm::vec3 Center{ 0.0f };
		glm::mat3 ToLocal{ 1.0f }; // world directions into the room's axes (its rotation, inverted)
		glm::vec3 HalfExtents{ 0.0f };
	};

	// The scene's enabled rooms.
	std::vector<RoomBox> GatherRooms(Scene& scene);

	// Whether a point is inside a room's box, or within `margin` metres of its sides.
	bool InsideRoom(const RoomBox& room, const glm::vec3& point, float margin = 0.0f);

	// The room a lamp at `point` belongs to: the smallest whose box holds it; none outside every room.
	std::optional<RoomBox> FindRoom(const std::vector<RoomBox>& rooms, const glm::vec3& point);

}
