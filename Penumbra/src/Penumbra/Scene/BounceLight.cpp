#include "pnpch.h"
#include "Penumbra/Scene/BounceLight.h"

#include "Penumbra/AI/AlbedoCache.h"
#include "Penumbra/Core/Log.h"
#include "Penumbra/Math/Math.h"
#include "Penumbra/Physics/PhysicsWorld.h"
#include "Penumbra/Scene/Components.h"
#include "Penumbra/Scene/Entity.h"
#include "Penumbra/Scene/LightUtils.h"
#include "Penumbra/Scene/RoomUtils.h"
#include "Penumbra/Scene/Scene.h"

#include <atomic>
#include <chrono>
#include <thread>

namespace Penumbra {

	namespace {

		constexpr float ProbeSpacing = 0.75f; // metres between probes, about
		const glm::ivec3 MaxProbes(24, 8, 24);
		constexpr int RayCount = 64;          // per probe, evenly over the sphere
		constexpr int BounceCount = 2;        // the lamp's light off a surface, and off a second one
		constexpr float MaxReflectance = 0.9f;
		constexpr float MovedDistance = 0.25f; // a lamp this far from where it was traced lights the room evenly
		constexpr float SurfaceOffset = 0.03f;

		// What a probe's ray met: where the light it gathers comes from.
		struct Hit
		{
			glm::vec3 Point{ 0.0f };       // world, just off the surface
			glm::vec3 Normal{ 0.0f };      // world
			glm::vec3 Reflectance{ 0.0f }; // 0: nothing there (a doorway, the open sky)
		};

		struct Lamp
		{
			UUID Entity = UUID::Invalid;
			std::vector<UUID> Related; // its own body never shades it, as for the guards
			glm::vec3 Position{ 0.0f };
			glm::vec3 Direction{ 0.0f };
			float Range = 0.0f;
			float SourceRadius = 1.0f;
			float CosOuter = -1.0f;
			float CosInner = -1.0f;
			bool Spot = false;
		};

		// Runs body(i) for every i on a few threads; each i writes its own results, so the order does not matter.
		template<typename Body>
		void ParallelFor(size_t count, const Body& body)
		{
			const size_t workers = std::min<size_t>(std::clamp(std::thread::hardware_concurrency(), 1u, 8u), std::max<size_t>(count, 1));
			std::atomic<size_t> next{ 0 };
			auto work = [&]() {
				for (size_t i = next++; i < count; i = next++)
					body(i);
			};
			std::vector<std::thread> threads;
			for (size_t i = 1; i < workers; i++)
				threads.emplace_back(work);
			work();
			for (std::thread& thread : threads)
				thread.join();
		}

		void CollectFamily(Entity entity, std::vector<UUID>& family)
		{
			for (Entity parent = entity.GetParent(); parent; parent = parent.GetParent())
				family.push_back(parent.GetUUID());
			std::vector<Entity> stack{ entity };
			while (!stack.empty())
			{
				Entity current = stack.back();
				stack.pop_back();
				family.push_back(current.GetUUID());
				for (Entity child : current.GetChildren())
					stack.push_back(child);
			}
		}

		// Somebody carries it: it will not stay where it is now.
		bool IsCarried(Entity entity)
		{
			for (; entity; entity = entity.GetParent())
			{
				const RigidBodyComponent* body = entity.TryGetComponent<RigidBodyComponent>();
				if (entity.HasComponent<CharacterControllerComponent>() || entity.HasComponent<BoneAttachmentComponent>() ||
					(body && body->Type == RigidBodyType::Dynamic))
					return true;
			}
			return false;
		}

		// The colour of the still bodies light bounces off; what is not in it (people, loose things, glass) lets it by.
		std::unordered_map<UUID, glm::vec3> GatherSurfaces(Scene& scene)
		{
			std::unordered_map<UUID, glm::vec3> surfaces;
			AlbedoCache albedo;
			const PhysicsWorld& physics = *scene.GetPhysicsWorld();
			for (auto [handle, tag] : scene.GetRegistry().view<TagComponent>().each())
			{
				Entity entity(handle, &scene);
				if (!physics.HasBody(entity.GetUUID()) || entity.HasComponent<CharacterControllerComponent>())
					continue;
				if (const RigidBodyComponent* body = entity.TryGetComponent<RigidBodyComponent>();
					body && (body->Type == RigidBodyType::Dynamic || body->SightStop() < 0.5f))
					continue;
				// The body's own look, or its model's in a child, or its parent's (a collision box beside a mesh).
				std::optional<glm::vec3> colour = albedo.ColorOf(entity);
				if (!colour)
					for (Entity child : entity.GetChildren())
						if (colour = albedo.ColorOf(child); colour)
							break;
				if (!colour && entity.GetParent())
					colour = albedo.ColorOf(entity.GetParent());
				if (colour) // an invisible wall sends nothing back and stops nothing
					surfaces.emplace(entity.GetUUID(), glm::max(*colour, glm::vec3(0.0f)));
			}
			return surfaces;
		}

		// Directions evenly over the sphere (a Fibonacci spiral).
		std::array<glm::vec3, RayCount> RayDirections()
		{
			std::array<glm::vec3, RayCount> directions;
			const float golden = glm::pi<float>() * (3.0f - std::sqrt(5.0f));
			for (int i = 0; i < RayCount; i++)
			{
				const float y = 1.0f - 2.0f * (static_cast<float>(i) + 0.5f) / static_cast<float>(RayCount);
				const float radius = std::sqrt(std::max(1.0f - y * y, 0.0f));
				const float angle = golden * static_cast<float>(i);
				directions[static_cast<size_t>(i)] = { std::cos(angle) * radius, y, std::sin(angle) * radius };
			}
			return directions;
		}

		glm::vec3 AverageOf(const BounceFaces& faces)
		{
			glm::vec3 sum(0.0f);
			for (const glm::vec3& face : faces)
				sum += face;
			return sum / 6.0f;
		}

	}

	glm::vec3 BounceSample::Facing(const glm::vec3& normal) const
	{
		const glm::vec3 n = ToLocal * normal;
		glm::vec3 total(0.0f);
		for (int axis = 0; axis < 3; axis++)
			total += n[axis] * n[axis] * Faces[static_cast<size_t>(axis * 2 + (n[axis] < 0.0f ? 1 : 0))];
		return total;
	}

	glm::vec3 BounceSample::Average() const
	{
		return AverageOf(Faces);
	}

	BounceFaces BounceGrid::Sample(const glm::vec3& local, const glm::vec3& halfExtents) const
	{
		BounceFaces result{};
		if (Probes.empty())
			return result;
		// As a clamped, filtered 3D texture reads it.
		const glm::vec3 count(Count);
		const glm::vec3 cell = glm::clamp((local + halfExtents) / glm::max(halfExtents * 2.0f, glm::vec3(1e-4f)) * count - 0.5f, glm::vec3(0.0f), count - 1.0f);
		const glm::ivec3 low = glm::min(glm::ivec3(cell), glm::max(Count - 2, glm::ivec3(0)));
		const glm::vec3 t = cell - glm::vec3(low);
		for (int corner = 0; corner < 8; corner++)
		{
			const glm::ivec3 step(corner & 1, (corner >> 1) & 1, corner >> 2);
			const glm::ivec3 at = glm::min(low + step, Count - 1);
			const float weight = (step.x ? t.x : 1.0f - t.x) * (step.y ? t.y : 1.0f - t.y) * (step.z ? t.z : 1.0f - t.z);
			if (weight <= 0.0f)
				continue;
			const BounceFaces& probe = Probes[Index(at.x, at.y, at.z)];
			for (size_t face = 0; face < 6; face++)
				result[face] += probe[face] * weight;
		}
		return result;
	}

	void BounceLight::Bake(Scene& scene)
	{
		m_Rooms.clear();
		const PhysicsWorld* physics = scene.GetPhysicsWorld();
		if (!physics)
			return;
		const std::vector<RoomBox> rooms = GatherRooms(scene);
		if (std::none_of(rooms.begin(), rooms.end(), [](const RoomBox& room) { return room.Bounce > 0.0f; }))
			return;

		const auto started = std::chrono::steady_clock::now();
		std::vector<Lamp> lamps;
		auto addLamp = [&](Entity entity, float range) -> Lamp* {
			if (IsCarried(entity))
				return nullptr;
			Lamp& lamp = lamps.emplace_back();
			lamp.Entity = entity.GetUUID();
			lamp.Position = scene.GetWorldPosition(entity);
			lamp.Range = range;
			CollectFamily(entity, lamp.Related);
			return &lamp;
		};
		// Lamps that are out now too: one lit later is traced already.
		for (auto [handle, light] : scene.GetRegistry().view<PointLightComponent>().each())
		{
			if (Lamp* lamp = addLamp(Entity(handle, &scene), light.Range))
				lamp->SourceRadius = LightUtils::ClampSourceRadius(light.SourceRadius);
		}
		for (auto [handle, light] : scene.GetRegistry().view<SpotLightComponent>().each())
		{
			Entity entity(handle, &scene);
			if (Lamp* lamp = addLamp(entity, light.Range))
			{
				lamp->Spot = true;
				lamp->Direction = Math::Forward(scene.GetWorldRotation(entity));
				lamp->CosOuter = std::cos(glm::radians(light.OuterAngle));
				lamp->CosInner = std::cos(glm::radians(std::min(light.InnerAngle, light.OuterAngle)));
			}
		}

		const std::unordered_map<UUID, glm::vec3> surfaces = GatherSurfaces(scene);
		const std::array<glm::vec3, RayCount> directions = RayDirections();
		size_t probeTotal = 0, lampTotal = 0;
		for (const RoomBox& room : rooms)
		{
			if (room.Bounce <= 0.0f || glm::any(glm::lessThanEqual(room.HalfExtents, glm::vec3(1e-3f))))
				continue;
			const glm::mat3 toWorld = glm::transpose(room.ToLocal);
			const glm::ivec3 count = glm::clamp(glm::ivec3(glm::round(room.HalfExtents * 2.0f / ProbeSpacing)), glm::ivec3(2), MaxProbes);
			const size_t probes = static_cast<size_t>(count.x) * static_cast<size_t>(count.y) * static_cast<size_t>(count.z);

			// What each probe sees.
			std::vector<Hit> hits(probes * RayCount);
			std::vector<uint8_t> valid(probes, 1);
			const PhysicsEntityFilter seen = [&](UUID entity) { return surfaces.contains(entity); };
			const float reach = glm::length(room.HalfExtents) * 2.0f + 1.0f;
			ParallelFor(probes, [&](size_t probe) {
				const int index = static_cast<int>(probe);
				const glm::vec3 cell(index % count.x, (index / count.x) % count.y, index / (count.x * count.y));
				const glm::vec3 origin = room.Center + toWorld * (((cell + 0.5f) / glm::vec3(count) * 2.0f - 1.0f) * room.HalfExtents);
				for (size_t ray = 0; ray < RayCount; ray++)
				{
					const std::optional<RaycastHit> found = physics->Raycast(origin, directions[ray], reach, seen);
					if (!found)
						continue;
					if (found->Distance <= 1e-4f) // inside a wall or a table: no light of its own
					{
						valid[probe] = 0;
						return;
					}
					if (!InsideRoom(room, found->Point, RoomMargin))
						continue; // through a doorway: the room's lamps do not reach there
					Hit& hit = hits[probe * RayCount + ray];
					hit.Normal = found->Normal;
					hit.Point = found->Point + found->Normal * SurfaceOffset;
					hit.Reflectance = surfaces.at(found->Entity);
				}
			});

			// Reflectances: the surfaces' colours, scaled so that the room's mean is its Bounce.
			double sum = 0.0;
			size_t met = 0;
			for (size_t i = 0; i < hits.size(); i++)
			{
				if (!valid[i / RayCount] || hits[i].Normal == glm::vec3(0.0f))
					continue;
				sum += static_cast<double>(Math::Luminance(hits[i].Reflectance));
				met++;
			}
			if (met == 0 || sum <= 1e-6)
				continue; // no walls to bounce off: RoomBox::Fill as before
			const float scale = room.Bounce * static_cast<float>(static_cast<double>(met) / sum);
			for (Hit& hit : hits)
				hit.Reflectance = glm::min(hit.Reflectance * scale, glm::vec3(MaxReflectance));

			TracedRoom& traced = m_Rooms[room.Owner];
			traced.Count = count;
			traced.HalfExtents = room.HalfExtents;
			probeTotal += probes;
			for (const Lamp& lamp : lamps)
			{
				// Only a lamp of this room: the smallest one with Bounce holding it, as GatherRooms has it.
				const auto smaller = [&](const RoomBox& other) {
					return other.Bounce > 0.0f && InsideRoom(other, lamp.Position) &&
						   other.HalfExtents.x * other.HalfExtents.y * other.HalfExtents.z < room.HalfExtents.x * room.HalfExtents.y * room.HalfExtents.z;
				};
				if (!InsideRoom(room, lamp.Position) || std::any_of(rooms.begin(), rooms.end(), smaller))
					continue;
				// The lamp's own light on what the probes see.
				const PhysicsEntityFilter shades = [&](UUID entity) {
					return surfaces.contains(entity) && std::find(lamp.Related.begin(), lamp.Related.end(), entity) == lamp.Related.end();
				};
				std::vector<float> direct(hits.size(), 0.0f);
				ParallelFor(probes, [&](size_t probe) {
					if (!valid[probe])
						return;
					for (size_t ray = 0; ray < RayCount; ray++)
					{
						const size_t i = probe * RayCount + ray;
						const Hit& hit = hits[i];
						const glm::vec3 toLamp = lamp.Position - hit.Point;
						const float distance = glm::length(toLamp);
						const float facing = glm::dot(hit.Normal, toLamp);
						if (facing <= 0.0f || distance >= lamp.Range || distance < Math::Epsilon)
							continue;
						const glm::vec3 direction = toLamp / distance;
						float light = LightUtils::DistanceAttenuation(distance, lamp.Range, lamp.SourceRadius) * facing / distance;
						if (lamp.Spot)
							light *= LightUtils::SpotAttenuation(-direction, lamp.Direction, lamp.CosOuter, lamp.CosInner);
						if (light > 1e-6f && !physics->Raycast(hit.Point, direction, distance - SurfaceOffset, shades))
							direct[i] = light;
					}
				});

				// Back off the surfaces, again and again: each round adds the last one's light.
				BounceGrid grid;
				grid.Count = count;
				for (int bounce = 0; bounce < BounceCount; bounce++)
				{
					std::vector<BounceFaces> gathered(probes, BounceFaces{});
					ParallelFor(probes, [&](size_t probe) {
						if (!valid[probe])
							return;
						for (size_t ray = 0; ray < RayCount; ray++)
						{
							const size_t i = probe * RayCount + ray;
							const Hit& hit = hits[i];
							if (hit.Reflectance == glm::vec3(0.0f))
								continue;
							glm::vec3 arriving(direct[i]);
							if (!grid.Probes.empty())
							{
								const BounceSample last{ grid.Sample(room.ToLocal * (hit.Point - room.Center), room.HalfExtents), room.ToLocal };
								arriving += last.Facing(hit.Normal);
							}
							// Radiance (arriving x reflectance / pi) over the ray's share of the sphere (4 pi / rays).
							const glm::vec3 sent = arriving * hit.Reflectance * (4.0f / static_cast<float>(RayCount));
							const glm::vec3 local = room.ToLocal * directions[ray];
							for (int axis = 0; axis < 3; axis++)
								gathered[probe][static_cast<size_t>(axis * 2 + (local[axis] < 0.0f ? 1 : 0))] += sent * std::abs(local[axis]);
						}
					});
					// A probe inside something takes its neighbours' light, from the outside in.
					std::vector<uint8_t> known = valid;
					for (int round = 0; round < MaxProbes.x; round++)
					{
						std::vector<uint8_t> next = known;
						bool filled = false;
						for (int z = 0; z < count.z; z++)
							for (int y = 0; y < count.y; y++)
								for (int x = 0; x < count.x; x++)
								{
									const size_t probe = grid.Index(x, y, z);
									if (known[probe])
										continue;
									BounceFaces total{};
									float neighbours = 0.0f;
									for (const glm::ivec3& step : { glm::ivec3(1, 0, 0), glm::ivec3(-1, 0, 0), glm::ivec3(0, 1, 0), glm::ivec3(0, -1, 0),
											 glm::ivec3(0, 0, 1), glm::ivec3(0, 0, -1) })
									{
										const glm::ivec3 at = glm::ivec3(x, y, z) + step;
										if (glm::any(glm::lessThan(at, glm::ivec3(0))) || glm::any(glm::greaterThanEqual(at, count)))
											continue;
										const size_t other = grid.Index(at.x, at.y, at.z);
										if (!known[other])
											continue;
										for (size_t face = 0; face < 6; face++)
											total[face] += gathered[other][face];
										neighbours += 1.0f;
									}
									if (neighbours <= 0.0f)
										continue;
									for (size_t face = 0; face < 6; face++)
										gathered[probe][face] = total[face] / neighbours;
									next[probe] = 1;
									filled = true;
								}
						known = std::move(next);
						if (!filled)
							break;
					}
					grid.Probes = std::move(gathered);
				}

				// How much light there is stays RoomBox::Fill's to say (the room's look and the guards' balance were set
				// with it): keep where it falls.
				double mean = 0.0;
				for (const BounceFaces& probe : grid.Probes)
					mean += static_cast<double>(Math::Luminance(AverageOf(probe)));
				mean /= static_cast<double>(probes);
				if (mean <= 1e-7)
					continue; // shut in by its own housing: evenly, as before
				for (BounceFaces& probe : grid.Probes)
					for (glm::vec3& face : probe)
						face /= static_cast<float>(mean);
				traced.Lamps[lamp.Entity] = { room.ToLocal * (lamp.Position - room.Center), std::move(grid.Probes) };
				lampTotal++;
			}
		}
		const float milliseconds = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - started).count();
		PN_CORE_INFO("Bounced light: {} rooms, {} probes, {} lamps traced in {:.0f} ms", m_Rooms.size(), probeTotal, lampTotal, milliseconds);
	}

	std::shared_ptr<const BounceGrid> BounceLight::Combine(UUID room, const glm::vec3& halfExtents, const std::vector<BounceLamp>& lamps, float gain)
	{
		const auto found = m_Rooms.find(room);
		if (found == m_Rooms.end() || found->second.HalfExtents != halfExtents)
			return nullptr;
		TracedRoom& traced = found->second;
		const bool same = traced.Combined && traced.CurrentGain == gain &&
						  std::equal(traced.Current.begin(), traced.Current.end(), lamps.begin(), lamps.end(), [](const BounceLamp& a, const BounceLamp& b) {
							  return a.Entity == b.Entity && a.Position == b.Position && a.Power == b.Power;
						  });
		if (same)
			return traced.Combined;

		auto grid = std::make_shared<BounceGrid>();
		grid->Count = traced.Count;
		glm::vec3 even(0.0f);
		grid->Probes.assign(static_cast<size_t>(traced.Count.x) * static_cast<size_t>(traced.Count.y) * static_cast<size_t>(traced.Count.z), BounceFaces{});
		for (const BounceLamp& lamp : lamps)
		{
			const auto shape = traced.Lamps.find(lamp.Entity);
			if (shape == traced.Lamps.end() || glm::distance(shape->second.Position, lamp.Position) > MovedDistance)
			{
				even += lamp.Power * gain;
				continue;
			}
			for (size_t probe = 0; probe < grid->Probes.size(); probe++)
				for (size_t face = 0; face < 6; face++)
					grid->Probes[probe][face] += shape->second.Shape[probe][face] * lamp.Power * gain;
		}
		if (even != glm::vec3(0.0f))
			for (BounceFaces& probe : grid->Probes)
				for (glm::vec3& face : probe)
					face += even;
		traced.Current = lamps;
		traced.CurrentGain = gain;
		traced.Combined = std::move(grid);
		return traced.Combined;
	}

}
