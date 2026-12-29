#pragma once

#include "Penumbra/Core/Base.h"
#include "Penumbra/Core/UUID.h"
#include "Penumbra/Scene/BounceLight.h"

#include <glm/glm.hpp>

#include <memory>
#include <optional>
#include <vector>

// Rooms (RoomComponent): the boxes that bound the lamps standing in them and dim the sky's ambient light inside.
// Shared by the renderer (mirrored in shaders/ViewBindings.hlsli, InsideRoom and SkyLightAt, Lighting.hlsli and
// Fog.hlsl) and the perception system, so a guard sees a lamp light exactly where the player sees it. Change both or
// neither.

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
		float SkyLight = 1.0f; // RoomComponent::SkyLight, 0..1
		float Grime = 0.0f;    // RoomComponent::Grime, 0..1
		float GrimeReach = 0.6f;
		float Bounce = 0.0f;   // RoomComponent::Bounce, 0..0.9
		bool Open = false;     // RoomComponent::Open
		// The bounce light's irradiance everywhere in the room (linear RGB, the lamps' units): the lamps standing in it
		// (their resting strength, no flicker) send their whole flux at its sides, which give back Bounce of it, again
		// and again: E = Bounce * flux / (area * (1 - Bounce)).
		glm::vec3 Fill{ 0.0f };
		// Where that light really falls (Scene/BounceLight.h), while the scene runs: the same light on average as Fill,
		// more by a lit wall and less in a far corner. Null: Fill everywhere.
		std::shared_ptr<const BounceGrid> Probes;
		UUID Owner = UUID::Invalid; // the room's entity
	};

	// The scene's enabled rooms, with their bounce light (RoomBox::Fill) from the enabled lamps standing in them.
	std::vector<RoomBox> GatherRooms(Scene& scene);

	// Whether a point is inside a room's box, or within `margin` metres of its sides.
	bool InsideRoom(const RoomBox& room, const glm::vec3& point, float margin = 0.0f);

	// The room a lamp at `point` belongs to: the smallest whose box holds it; none outside every room.
	std::optional<RoomBox> FindRoom(const std::vector<RoomBox>& rooms, const glm::vec3& point);

	// The room that bounds a lamp at `point`: FindRoom's, or none when that one is Open.
	std::optional<RoomBox> BoundingRoom(const std::vector<RoomBox>& rooms, const glm::vec3& point);

	// The share of the sky's ambient light reaching a point: the smallest room holding it says (SkyLight), 1 outside
	// every room.
	float SkyLightAt(const std::vector<RoomBox>& rooms, const glm::vec3& point);

	// How much of a surface's colour the room's grime leaves at a point (1 clean): the smallest room holding the point
	// (within RoomMargin, so its walls' faces count) darkens it where two of the room's sides are near, the foot of a
	// wall, a corner, under the ceiling. Keep in step with GrimeAt in shaders/ViewBindings.hlsli.
	float GrimeAt(const std::vector<RoomBox>& rooms, const glm::vec3& point);
	float GrimeAt(const RoomBox& room, const glm::vec3& point);

	// The bounce light reaching a point, on a surface facing each way: the smallest room holding it says (within
	// RoomMargin), by its Probes or, without them, its Fill; 0 outside every room.
	BounceSample BounceAt(const std::vector<RoomBox>& rooms, const glm::vec3& point);
	// The same on a surface with this normal (unit). Keep in step with FillAt in shaders/ViewBindings.hlsli.
	glm::vec3 FillAt(const std::vector<RoomBox>& rooms, const glm::vec3& point, const glm::vec3& normal);

}
