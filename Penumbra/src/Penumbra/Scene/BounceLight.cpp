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
		constexpr float OpenProbeSpacing = 1.0f; // open rooms: a whole floor is traced at once
		constexpr int OpenBounceCount = 4;       // and the amount is what was traced, so more of them count
		constexpr float LeastBounce = 1e-5f;     // irradiance per unit of flux: less is not followed any further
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
			float SolidAngle = 4.0f * glm::pi<float>(); // its flux per unit of intensity
		};

		// The grid's size for a room.
		glm::ivec3 ProbeCount(const RoomBox& room, float spacing)
		{
			return glm::clamp(glm::ivec3(glm::round(room.HalfExtents * 2.0f / spacing)), glm::ivec3(2), MaxProbes);
		}

		glm::vec3 ProbePosition(const RoomBox& room, const glm::ivec3& count, size_t probe)
		{
			const int index = static_cast<int>(probe);
			const glm::vec3 cell(index % count.x, (index / count.x) % count.y, index / (count.x * count.y));
			return room.Center + glm::transpose(room.ToLocal) * (((cell + 0.5f) / glm::vec3(count) * 2.0f - 1.0f) * room.HalfExtents);
		}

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

		// A probe inside something takes its neighbours' light, from the outside in.
		void FillBuried(const glm::ivec3& count, const std::vector<uint8_t>& valid, std::vector<BounceFaces>& gathered)
		{
			const auto index = [&](int x, int y, int z) { return static_cast<size_t>((z * count.y + y) * count.x + x); };
			std::vector<uint8_t> known = valid;
			for (int round = 0; round < MaxProbes.x; round++)
			{
				std::vector<uint8_t> next = known;
				bool filled = false;
				for (int z = 0; z < count.z; z++)
					for (int y = 0; y < count.y; y++)
						for (int x = 0; x < count.x; x++)
						{
							const size_t probe = index(x, y, z);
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
								const size_t other = index(at.x, at.y, at.z);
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
		}

		// The lamp's own light on a surface, per unit of its intensity.
		float DirectLight(const PhysicsWorld& physics, const Lamp& lamp, const Hit& hit, const PhysicsEntityFilter& shades)
		{
			const glm::vec3 toLamp = lamp.Position - hit.Point;
			const float distance = glm::length(toLamp);
			const float facing = glm::dot(hit.Normal, toLamp);
			if (facing <= 0.0f || distance >= lamp.Range || distance < Math::Epsilon)
				return 0.0f;
			const glm::vec3 direction = toLamp / distance;
			float light = LightUtils::DistanceAttenuation(distance, lamp.Range, lamp.SourceRadius) * facing / distance;
			if (lamp.Spot)
				light *= LightUtils::SpotAttenuation(-direction, lamp.Direction, lamp.CosOuter, lamp.CosInner);
			return light > 1e-6f && !physics.Raycast(hit.Point, direction, distance - SurfaceOffset, shades) ? light : 0.0f;
		}

		// Between the eight probes around a point in the room's axes.
		BounceFaces SampleProbes(const glm::ivec3& size, const std::vector<BounceFaces>& probes, const glm::vec3& local, const glm::vec3& halfExtents)
		{
			BounceFaces result{};
			if (probes.empty())
				return result;
			// As a clamped, filtered 3D texture reads it.
			const glm::vec3 count(size);
			const glm::vec3 cell = glm::clamp((local + halfExtents) / glm::max(halfExtents * 2.0f, glm::vec3(1e-4f)) * count - 0.5f, glm::vec3(0.0f), count - 1.0f);
			const glm::ivec3 low = glm::min(glm::ivec3(cell), glm::max(size - 2, glm::ivec3(0)));
			const glm::vec3 t = cell - glm::vec3(low);
			for (int corner = 0; corner < 8; corner++)
			{
				const glm::ivec3 step(corner & 1, (corner >> 1) & 1, corner >> 2);
				const glm::ivec3 at = glm::min(low + step, size - 1);
				const float weight = (step.x ? t.x : 1.0f - t.x) * (step.y ? t.y : 1.0f - t.y) * (step.z ? t.z : 1.0f - t.z);
				if (weight <= 0.0f)
					continue;
				const BounceFaces& probe = probes[static_cast<size_t>((at.z * size.y + at.y) * size.x + at.x)];
				for (size_t face = 0; face < 6; face++)
					result[face] += probe[face] * weight;
			}
			return result;
		}

		glm::vec3 AverageOf(const BounceFaces& faces)
		{
			glm::vec3 sum(0.0f);
			for (const glm::vec3& face : faces)
				sum += face;
			return sum / 6.0f;
		}

		// An open room while it is traced: what each probe's rays meet.
		struct OpenRoom
		{
			RoomBox Box;
			glm::ivec3 Count{ 0 };
			size_t Probes = 0;
			std::vector<Hit> Hits;
			std::vector<int> Where; // the open room each hit is in; -1: none, or nothing hit
			std::vector<uint8_t> Valid;
		};

	}

	// What Bake found out about the open rooms, kept so that AddState can trace again only what has changed.
	struct BounceLight::OpenTrace
	{
		std::unordered_map<UUID, glm::vec3> Surfaces;
		std::vector<Lamp> Lamps;
		std::vector<OpenRoom> Rooms;
		std::vector<float> Scales;                           // per room: from its surfaces' colours to its Bounce
		std::vector<std::vector<std::vector<float>>> Direct; // per lamp, room and hit
	};

	namespace {

		int OpenRoomAt(const std::vector<OpenRoom>& open, const glm::vec3& point)
		{
			int best = -1;
			float smallest = 0.0f;
			for (size_t i = 0; i < open.size(); i++)
			{
				const glm::vec3 e = open[i].Box.HalfExtents;
				if (InsideRoom(open[i].Box, point, RoomMargin) && (best < 0 || e.x * e.y * e.z < smallest))
				{
					best = static_cast<int>(i);
					smallest = e.x * e.y * e.z;
				}
			}
			return best;
		}

		float OpenReach(const OpenRoom& room) { return glm::length(room.Box.HalfExtents) * 4.0f + 1.0f; }

		// What one probe sees, with the surfaces' own colours.
		void TraceProbe(const PhysicsWorld& physics, const BounceLight::OpenTrace& trace, const std::vector<OpenRoom>& open, OpenRoom& room, size_t probe)
		{
			static const std::array<glm::vec3, RayCount> directions = RayDirections();
			const PhysicsEntityFilter solid = [&](UUID entity) { return trace.Surfaces.contains(entity); };
			const glm::vec3 origin = ProbePosition(room.Box, room.Count, probe);
			for (size_t ray = 0; ray < RayCount; ray++)
			{
				const std::optional<RaycastHit> found = physics.Raycast(origin, directions[ray], OpenReach(room), solid);
				if (!found)
					continue;
				if (found->Distance <= 1e-4f)
				{
					room.Valid[probe] = 0;
					return;
				}
				const size_t i = probe * RayCount + ray;
				room.Hits[i] = { found->Point + found->Normal * SurfaceOffset, found->Normal, trace.Surfaces.at(found->Entity) };
				room.Where[i] = OpenRoomAt(open, found->Point);
			}
		}

		// The share of light a hit gives back, from its surface's own colour.
		glm::vec3 SentBack(const BounceLight::OpenTrace& trace, const OpenRoom& room, size_t i)
		{
			const bool counted = room.Where[i] >= 0 && room.Valid[i / RayCount];
			const float scale = counted ? trace.Scales[static_cast<size_t>(room.Where[i])] : 0.0f;
			return glm::min(room.Hits[i].Reflectance * scale, glm::vec3(MaxReflectance));
		}

		float OpenDirect(const PhysicsWorld& physics, const BounceLight::OpenTrace& trace, const Lamp& lamp, const Hit& hit)
		{
			if (hit.Reflectance == glm::vec3(0.0f))
				return 0.0f;
			const PhysicsEntityFilter shades = [&](UUID entity) {
				return trace.Surfaces.contains(entity) && std::find(lamp.Related.begin(), lamp.Related.end(), entity) == lamp.Related.end();
			};
			return DirectLight(physics, lamp, hit, shades) / lamp.SolidAngle;
		}

		// Sends one lamp's light on from surface to surface: what every probe of every room gathers of it. False: nothing.
		bool Spread(const std::vector<OpenRoom>& open, const std::vector<std::vector<float>>& direct, std::vector<std::vector<BounceFaces>>& total)
		{
			static const std::array<glm::vec3, RayCount> directions = RayDirections();
			std::vector<BounceGrid> last(open.size()); // what the last round gathered
			std::vector<float> brightest(open.size(), 0.0f);
			total.resize(open.size());
			for (size_t r = 0; r < open.size(); r++)
				total[r].assign(open[r].Probes, BounceFaces{});
			bool any = false;
			for (int bounce = 0; bounce < OpenBounceCount; bounce++)
			{
				std::vector<std::vector<BounceFaces>> gathered(open.size());
				for (size_t r = 0; r < open.size(); r++)
				{
					const OpenRoom& room = open[r];
					gathered[r].assign(room.Probes, BounceFaces{});
					ParallelFor(room.Probes, [&](size_t probe) {
						for (size_t ray = 0; ray < RayCount; ray++)
						{
							const size_t i = probe * RayCount + ray;
							const Hit& hit = room.Hits[i];
							if (hit.Reflectance == glm::vec3(0.0f))
								continue;
							glm::vec3 arriving(bounce == 0 ? direct[r][i] : 0.0f);
							if (const size_t where = static_cast<size_t>(room.Where[i]); bounce > 0 && brightest[where] > LeastBounce)
							{
								const RoomBox& there = open[where].Box;
								const glm::vec3 local = there.ToLocal * (hit.Point - there.Center);
								arriving = BounceSample{ last[where].Sample(local, there.HalfExtents), there.ToLocal }.Facing(hit.Normal);
							}
							if (arriving == glm::vec3(0.0f))
								continue;
							const glm::vec3 sent = arriving * hit.Reflectance * (4.0f / static_cast<float>(RayCount));
							const glm::vec3 local = room.Box.ToLocal * directions[ray];
							for (int axis = 0; axis < 3; axis++)
								gathered[r][probe][static_cast<size_t>(axis * 2 + (local[axis] < 0.0f ? 1 : 0))] += sent * std::abs(local[axis]);
						}
					});
				}
				// Each round holds only its own light, so that rooms it no longer reaches cost nothing.
				float most = 0.0f;
				for (size_t r = 0; r < open.size(); r++)
				{
					FillBuried(open[r].Count, open[r].Valid, gathered[r]);
					brightest[r] = 0.0f;
					for (size_t probe = 0; probe < open[r].Probes; probe++)
					{
						brightest[r] = std::max(brightest[r], Math::Luminance(AverageOf(gathered[r][probe])));
						for (size_t face = 0; face < 6; face++)
							total[r][probe][face] += gathered[r][probe][face];
					}
					most = std::max(most, brightest[r]);
					last[r].Count = open[r].Count;
					last[r].Probes = std::move(gathered[r]);
				}
				any = any || most > 0.0f;
				if (most <= LeastBounce)
					break;
			}
			return any;
		}

		// Does the way from one point to another come within `radius` of a third?
		bool PassesNear(const glm::vec3& from, const glm::vec3& to, const glm::vec3& centre, float radius)
		{
			const glm::vec3 way = to - from;
			const float squared = glm::dot(way, way);
			const float t = squared > 1e-8f ? std::clamp(glm::dot(centre - from, way) / squared, 0.0f, 1.0f) : 0.0f;
			const glm::vec3 offset = from + way * t - centre;
			return glm::dot(offset, offset) <= radius * radius;
		}

	}

	BounceLight::BounceLight() = default;
	BounceLight::~BounceLight() = default;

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
		return SampleProbes(Count, Probes, local, halfExtents);
	}

	void BounceLight::Bake(Scene& scene)
	{
		m_Rooms.clear();
		m_Open.reset();
		m_States.clear();
		m_Untouched.clear();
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
				lamp->SolidAngle = 2.0f * glm::pi<float>() * (1.0f - std::cos(glm::radians(std::clamp(light.OuterAngle, 0.0f, 90.0f))));
			}
		}

		const std::unordered_map<UUID, glm::vec3> surfaces = GatherSurfaces(scene);
		const std::array<glm::vec3, RayCount> directions = RayDirections();
		size_t probeTotal = 0, lampTotal = 0;
		for (const RoomBox& room : rooms)
		{
			if (room.Bounce <= 0.0f || room.Open || glm::any(glm::lessThanEqual(room.HalfExtents, glm::vec3(1e-3f))))
				continue;
			const glm::ivec3 count = ProbeCount(room, ProbeSpacing);
			const size_t probes = static_cast<size_t>(count.x) * static_cast<size_t>(count.y) * static_cast<size_t>(count.z);

			// What each probe sees.
			std::vector<Hit> hits(probes * RayCount);
			std::vector<uint8_t> valid(probes, 1);
			const PhysicsEntityFilter seen = [&](UUID entity) { return surfaces.contains(entity); };
			const float reach = glm::length(room.HalfExtents) * 2.0f + 1.0f;
			ParallelFor(probes, [&](size_t probe) {
				const glm::vec3 origin = ProbePosition(room, count, probe);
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
						direct[i] = DirectLight(*physics, lamp, hit, shades);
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
					FillBuried(count, valid, gathered);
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

		// The open rooms, all at once: a probe's ray that leaves by a doorway gathers what the next room sends back.
		m_Open = CreateScope<OpenTrace>();
		m_Open->Surfaces = surfaces;
		m_Open->Lamps = lamps;
		for (const RoomBox& room : rooms)
		{
			if (room.Bounce <= 0.0f || !room.Open || glm::any(glm::lessThanEqual(room.HalfExtents, glm::vec3(1e-3f))))
				continue;
			OpenRoom& entry = m_Open->Rooms.emplace_back();
			entry.Box = room;
			entry.Count = ProbeCount(room, OpenProbeSpacing);
			entry.Probes = static_cast<size_t>(entry.Count.x) * static_cast<size_t>(entry.Count.y) * static_cast<size_t>(entry.Count.z);
			entry.Hits.resize(entry.Probes * RayCount);
			entry.Where.assign(entry.Probes * RayCount, -1);
			entry.Valid.assign(entry.Probes, 1);
		}
		std::vector<OpenRoom>& open = m_Open->Rooms;
		std::vector<double> sums(open.size(), 0.0);
		std::vector<size_t> counts(open.size(), 0);
		for (OpenRoom& room : open)
		{
			ParallelFor(room.Probes, [&](size_t probe) { TraceProbe(*physics, *m_Open, open, room, probe); });
			for (size_t i = 0; i < room.Hits.size(); i++)
				if (room.Valid[i / RayCount] && room.Where[i] >= 0)
				{
					sums[static_cast<size_t>(room.Where[i])] += static_cast<double>(Math::Luminance(room.Hits[i].Reflectance));
					counts[static_cast<size_t>(room.Where[i])]++;
				}
		}
		for (size_t r = 0; r < open.size(); r++)
			m_Open->Scales.push_back(sums[r] > 1e-6 ? open[r].Box.Bounce * static_cast<float>(static_cast<double>(counts[r]) / sums[r]) : 0.0f);
		for (OpenRoom& room : open)
		{
			for (size_t i = 0; i < room.Hits.size(); i++)
				room.Hits[i].Reflectance = SentBack(*m_Open, room, i);
			TracedRoom& traced = m_Rooms[room.Box.Owner];
			traced.Count = room.Count;
			traced.HalfExtents = room.Box.HalfExtents;
			traced.Open = true;
			probeTotal += room.Probes;
		}
		m_Open->Direct.resize(lamps.size());
		for (size_t l = 0; l < lamps.size(); l++)
		{
			const Lamp& lamp = lamps[l];
			if (open.empty() || lamp.SolidAngle <= 1e-4f)
				break;
			std::vector<std::vector<float>>& direct = m_Open->Direct[l];
			direct.resize(open.size());
			for (size_t r = 0; r < open.size(); r++)
			{
				direct[r].resize(open[r].Hits.size());
				ParallelFor(open[r].Probes, [&](size_t probe) {
					for (size_t ray = 0; ray < RayCount; ray++)
						direct[r][probe * RayCount + ray] = OpenDirect(*physics, *m_Open, lamp, open[r].Hits[probe * RayCount + ray]);
				});
			}
			std::vector<std::vector<BounceFaces>> total;
			lampTotal += Spread(open, direct, total) ? 1 : 0;
			for (size_t r = 0; r < open.size(); r++)
				m_Rooms[open[r].Box.Owner].Lamps[lamp.Entity] = { open[r].Box.ToLocal * (lamp.Position - open[r].Box.Center), std::move(total[r]) };
		}
		if (open.empty())
			m_Open.reset();
		const float milliseconds = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - started).count();
		PN_CORE_INFO("Bounced light: {} rooms, {} probes, {} lamps traced in {:.0f} ms", m_Rooms.size(), probeTotal, lampTotal, milliseconds);
	}

	int BounceLight::AddState(Scene& scene, const glm::vec3& centre, float radius)
	{
		const PhysicsWorld* physics = scene.GetPhysicsWorld();
		if (!physics || !m_Open)
			return -1;
		static const std::array<glm::vec3, RayCount> directions = RayDirections();
		std::vector<OpenRoom> open = m_Open->Rooms;
		std::vector<std::vector<uint8_t>> changed(open.size()); // per hit
		std::vector<uint8_t> touched(open.size(), 0);
		for (size_t r = 0; r < open.size(); r++)
		{
			OpenRoom& room = open[r];
			changed[r].assign(room.Hits.size(), 0);
			ParallelFor(room.Probes, [&](size_t probe) {
				const size_t first = probe * RayCount;
				const glm::vec3 origin = ProbePosition(room.Box, room.Count, probe);
				bool again = PassesNear(origin, origin, centre, radius);
				for (size_t ray = 0; ray < RayCount && !again && room.Valid[probe]; ray++)
				{
					const Hit& hit = room.Hits[first + ray];
					again = PassesNear(origin, hit.Normal == glm::vec3(0.0f) ? origin + directions[ray] * OpenReach(room) : hit.Point, centre, radius);
				}
				if (!again)
					return;
				room.Valid[probe] = 1;
				std::fill_n(room.Hits.begin() + static_cast<std::ptrdiff_t>(first), RayCount, Hit{});
				std::fill_n(room.Where.begin() + static_cast<std::ptrdiff_t>(first), RayCount, -1);
				TraceProbe(*physics, *m_Open, m_Open->Rooms, room, probe);
				for (size_t i = first; i < first + RayCount; i++)
				{
					room.Hits[i].Reflectance = SentBack(*m_Open, room, i);
					const Hit& was = m_Open->Rooms[r].Hits[i];
					changed[r][i] = room.Hits[i].Point != was.Point || room.Hits[i].Reflectance != was.Reflectance;
				}
			});
			touched[r] = std::find(changed[r].begin(), changed[r].end(), uint8_t(1)) != changed[r].end();
		}

		State& state = m_States.emplace_back();
		for (size_t l = 0; l < m_Open->Lamps.size(); l++)
		{
			const Lamp& lamp = m_Open->Lamps[l];
			if (m_Open->Direct[l].empty())
				continue;
			std::vector<std::vector<float>> direct = m_Open->Direct[l];
			std::atomic<bool> differs{ false };
			for (size_t r = 0; r < open.size(); r++)
			{
				ParallelFor(open[r].Probes, [&](size_t probe) {
					for (size_t i = probe * RayCount; i < (probe + 1) * RayCount; i++)
					{
						const Hit& hit = open[r].Hits[i];
						if (!changed[r][i] && (glm::distance(hit.Point, lamp.Position) >= lamp.Range || !PassesNear(hit.Point, lamp.Position, centre, radius)))
							continue;
						direct[r][i] = OpenDirect(*physics, *m_Open, lamp, hit);
						if (direct[r][i] != m_Open->Direct[l][r][i])
							differs = true;
					}
				});
				// Its light off the walls goes another way where it reaches a room whose view has changed.
				if (touched[r] && !differs)
					for (const BounceFaces& probe : m_Rooms.at(open[r].Box.Owner).Lamps.at(lamp.Entity).Shape)
						if (Math::Luminance(AverageOf(probe)) > LeastBounce)
						{
							differs = true;
							break;
						}
			}
			if (!differs)
				continue;
			std::vector<std::vector<BounceFaces>> total;
			Spread(open, direct, total);
			for (size_t r = 0; r < open.size(); r++)
			{
				const std::vector<BounceFaces>& base = BaseShape(open[r].Box.Owner, lamp.Entity);
				float most = 0.0f;
				for (size_t probe = 0; probe < total[r].size(); probe++)
					for (size_t face = 0; face < 6; face++)
					{
						total[r][probe][face] -= base[probe][face];
						most = std::max(most, Math::Luminance(glm::abs(total[r][probe][face])));
					}
				if (most > LeastBounce)
					state.Changes.push_back({ open[r].Box.Owner, lamp.Entity, std::move(total[r]) });
			}
		}
		return static_cast<int>(m_States.size()) - 1;
	}

	const std::vector<BounceFaces>& BounceLight::BaseShape(UUID room, UUID lamp) const
	{
		for (const Untouched& kept : m_Untouched)
			if (kept.Room == room && kept.Lamp == lamp)
				return kept.Shape;
		return m_Rooms.at(room).Lamps.at(lamp).Shape;
	}

	bool BounceLight::SetState(int index, float weight)
	{
		if (index < 0 || index >= static_cast<int>(m_States.size()))
			return false;
		State& state = m_States[static_cast<size_t>(index)];
		weight = std::clamp(weight, 0.0f, 1.0f);
		if (state.Weight == weight)
			return true;
		state.Weight = weight;
		for (const Change& change : state.Changes)
		{
			TracedRoom& room = m_Rooms.at(change.Room);
			std::vector<BounceFaces>& shape = room.Lamps.at(change.Lamp).Shape;
			if (std::none_of(m_Untouched.begin(), m_Untouched.end(), [&](const Untouched& kept) { return kept.Room == change.Room && kept.Lamp == change.Lamp; }))
				m_Untouched.push_back({ change.Room, change.Lamp, shape });
			shape = BaseShape(change.Room, change.Lamp);
			for (const State& other : m_States)
				for (const Change& part : other.Changes)
					if (other.Weight > 0.0f && part.Room == change.Room && part.Lamp == change.Lamp)
						for (size_t probe = 0; probe < shape.size(); probe++)
							for (size_t face = 0; face < 6; face++)
								shape[probe][face] += part.Difference[probe][face] * other.Weight;
			for (BounceFaces& probe : shape)
				for (glm::vec3& face : probe)
					face = glm::max(face, glm::vec3(0.0f));
			room.Combined.reset();
		}
		return true;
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
			if (traced.Open)
			{
				// How much was traced too. One that was not (a lantern in a hand, a new lamp) fills only the room it is in.
				if (shape != traced.Lamps.end() && glm::distance(shape->second.Position, lamp.Position) <= MovedDistance)
				{
					for (size_t probe = 0; probe < grid->Probes.size(); probe++)
						for (size_t face = 0; face < 6; face++)
							grid->Probes[probe][face] += shape->second.Shape[probe][face] * lamp.Power;
				}
				else if (glm::all(glm::lessThanEqual(glm::abs(lamp.Position), halfExtents)))
					even += lamp.Power * gain;
				continue;
			}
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

	glm::vec3 BounceLight::From(UUID room, const glm::vec3& local, UUID lamp) const
	{
		const auto found = m_Rooms.find(room);
		if (found == m_Rooms.end() || !found->second.Open)
			return glm::vec3(0.0f);
		const auto traced = found->second.Lamps.find(lamp);
		if (traced == found->second.Lamps.end())
			return glm::vec3(0.0f);
		return AverageOf(SampleProbes(found->second.Count, traced->second.Shape, local, found->second.HalfExtents));
	}

}
