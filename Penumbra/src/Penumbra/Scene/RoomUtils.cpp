#include "pnpch.h"
#include "Penumbra/Scene/RoomUtils.h"

#include "Penumbra/Scene/Components.h"
#include "Penumbra/Scene/Entity.h"
#include "Penumbra/Scene/Scene.h"

#include <glm/gtc/quaternion.hpp>

namespace Penumbra {

	std::vector<RoomBox> GatherRooms(Scene& scene)
	{
		std::vector<RoomBox> rooms;
		for (auto [handle, room] : scene.GetRegistry().view<RoomComponent>().each())
		{
			if (!room.Enabled)
				continue;
			Entity entity(handle, &scene);
			RoomBox box;
			box.Center = scene.GetWorldPosition(entity);
			box.ToLocal = glm::mat3_cast(glm::inverse(glm::normalize(scene.GetWorldRotation(entity))));
			box.HalfExtents = glm::max(room.HalfExtents, glm::vec3(0.0f));
			box.SkyLight = std::isfinite(room.SkyLight) ? std::clamp(room.SkyLight, 0.0f, 1.0f) : 1.0f;
			box.Grime = std::isfinite(room.Grime) ? std::clamp(room.Grime, 0.0f, 1.0f) : 0.0f;
			box.GrimeReach = std::isfinite(room.GrimeReach) ? std::max(room.GrimeReach, 0.01f) : 0.6f;
			rooms.push_back(box);
		}
		return rooms;
	}

	bool InsideRoom(const RoomBox& room, const glm::vec3& point, float margin)
	{
		const glm::vec3 local = glm::abs(room.ToLocal * (point - room.Center));
		return glm::all(glm::lessThanEqual(local, room.HalfExtents + margin));
	}

	std::optional<RoomBox> FindRoom(const std::vector<RoomBox>& rooms, const glm::vec3& point)
	{
		std::optional<RoomBox> found;
		float smallest = 0.0f;
		for (const RoomBox& room : rooms)
		{
			if (!InsideRoom(room, point))
				continue;
			const float volume = room.HalfExtents.x * room.HalfExtents.y * room.HalfExtents.z;
			if (!found || volume < smallest)
			{
				found = room;
				smallest = volume;
			}
		}
		return found;
	}

	float SkyLightAt(const std::vector<RoomBox>& rooms, const glm::vec3& point)
	{
		const std::optional<RoomBox> room = FindRoom(rooms, point);
		return room ? room->SkyLight : 1.0f;
	}

	float GrimeAt(const RoomBox& room, const glm::vec3& point)
	{
		if (room.Grime <= 0.0f)
			return 1.0f;
		// The distances to the room's sides on each axis; the two smallest say how deep in a crease the point is.
		const glm::vec3 local = glm::abs(room.ToLocal * (point - room.Center));
		glm::vec3 d = glm::max(room.HalfExtents - local, glm::vec3(0.0f));
		if (d.x > d.y)
			std::swap(d.x, d.y);
		if (d.y > d.z)
			std::swap(d.y, d.z);
		if (d.x > d.y)
			std::swap(d.x, d.y);
		const float near1 = 1.0f - glm::smoothstep(0.0f, room.GrimeReach, d.x);
		const float near2 = 1.0f - glm::smoothstep(0.0f, room.GrimeReach, d.y);
		return 1.0f - room.Grime * near1 * near2;
	}

	float GrimeAt(const std::vector<RoomBox>& rooms, const glm::vec3& point)
	{
		const RoomBox* found = nullptr;
		float smallest = 0.0f;
		for (const RoomBox& room : rooms)
		{
			if (!InsideRoom(room, point, RoomMargin))
				continue;
			const float volume = room.HalfExtents.x * room.HalfExtents.y * room.HalfExtents.z;
			if (!found || volume < smallest)
			{
				found = &room;
				smallest = volume;
			}
		}
		return found ? GrimeAt(*found, point) : 1.0f;
	}

}
