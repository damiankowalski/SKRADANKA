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
			box.Bounce = std::isfinite(room.Bounce) ? std::clamp(room.Bounce, 0.0f, 0.9f) : 0.0f;
			box.Open = room.Open;
			box.Owner = entity.GetUUID();
			rooms.push_back(box);
		}

		// Bounce light: each lamp's flux (4 pi intensity for a point light, the cone's share of it for a spot) goes to
		// the room it stands in, the smallest holding it.
		std::vector<glm::vec3> flux(rooms.size(), glm::vec3(0.0f));
		std::vector<std::vector<BounceLamp>> lamps(rooms.size());
		std::vector<BounceLamp> all; // in the world's axes: every lamp may light an open room
		const bool anyOpen = std::any_of(rooms.begin(), rooms.end(), [](const RoomBox& room) { return room.Open; });
		auto addLamp = [&](Entity lamp, const glm::vec3& power) {
			const glm::vec3 position = scene.GetWorldPosition(lamp);
			if (anyOpen)
				all.push_back({ lamp.GetUUID(), position, power });
			const RoomBox* best = nullptr;
			float smallest = 0.0f;
			for (const RoomBox& box : rooms)
			{
				if (box.Bounce <= 0.0f || !InsideRoom(box, position))
					continue;
				const float volume = box.HalfExtents.x * box.HalfExtents.y * box.HalfExtents.z;
				if (!best || volume < smallest)
				{
					best = &box;
					smallest = volume;
				}
			}
			if (best)
			{
				const size_t index = static_cast<size_t>(best - rooms.data());
				flux[index] += power;
				lamps[index].push_back({ lamp.GetUUID(), best->ToLocal * (position - best->Center), power });
			}
		};
		for (auto [handle, light] : scene.GetRegistry().view<PointLightComponent>().each())
		{
			if (light.Enabled && light.Intensity > 0.0f)
				addLamp(Entity(handle, &scene), light.Color * (light.Intensity * 4.0f * glm::pi<float>()));
		}
		for (auto [handle, light] : scene.GetRegistry().view<SpotLightComponent>().each())
		{
			if (!light.Enabled || light.Intensity <= 0.0f)
				continue;
			const float cone = 2.0f * glm::pi<float>() * (1.0f - std::cos(glm::radians(std::clamp(light.OuterAngle, 0.0f, 90.0f))));
			addLamp(Entity(handle, &scene), light.Color * (light.Intensity * cone));
		}
		for (size_t i = 0; i < rooms.size(); i++)
		{
			RoomBox& box = rooms[i];
			const glm::vec3 e = box.HalfExtents;
			const float area = 8.0f * (e.x * e.y + e.y * e.z + e.x * e.z);
			if (box.Bounce <= 0.0f || area <= 1e-4f)
				continue;
			const float gain = box.Bounce / (area * (1.0f - box.Bounce));
			box.Fill = flux[i] * gain;
			if (BounceLight* bounce = scene.GetBounceLight())
			{
				if (box.Open)
				{
					lamps[i] = all;
					for (BounceLamp& lamp : lamps[i])
						lamp.Position = box.ToLocal * (lamp.Position - box.Center);
				}
				box.Probes = bounce->Combine(box.Owner, box.HalfExtents, lamps[i], gain);
			}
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

	std::optional<RoomBox> BoundingRoom(const std::vector<RoomBox>& rooms, const glm::vec3& point)
	{
		std::optional<RoomBox> room = FindRoom(rooms, point);
		return room && !room->Open ? room : std::nullopt;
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

	BounceSample BounceAt(const std::vector<RoomBox>& rooms, const glm::vec3& point)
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
		BounceSample sample;
		if (!found)
			return sample;
		if (found->Probes)
			sample.Faces = found->Probes->Sample(found->ToLocal * (point - found->Center), found->HalfExtents);
		else
			sample.Faces.fill(found->Fill);
		sample.ToLocal = found->ToLocal;
		return sample;
	}

	glm::vec3 FillAt(const std::vector<RoomBox>& rooms, const glm::vec3& point, const glm::vec3& normal)
	{
		return BounceAt(rooms, point).Facing(normal);
	}

}
