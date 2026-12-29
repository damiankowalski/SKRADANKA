#pragma once

#include "Penumbra/Core/Base.h"
#include "Penumbra/Core/UUID.h"

#include <glm/glm.hpp>

#include <array>
#include <memory>
#include <unordered_map>
#include <vector>

// Bounced light (RoomComponent::Bounce): where a room's lamps' light lands after it comes back off the walls, the floor
// and the furniture. When a scene starts, rays from a grid of probes in each room find what each still lamp lights and
// what that sends back, tinted by the surface's colour. The light itself (how much on average) stays RoomBox::Fill's;
// the probes say where it falls. Shared by the renderer (Renderer/SceneRenderer.cpp uploads the grids, sampled by
// FillAt in shaders/ViewBindings.hlsli) and the perception system: a guard sees the same bright wall as the player.

namespace Penumbra {

	class Scene;

	// The irradiance on a surface facing each way along the room's axes.
	using BounceFaces = std::array<glm::vec3, 6>; // +x, -x, +y, -y, +z, -z

	struct BounceSample
	{
		BounceFaces Faces{};
		glm::mat3 ToLocal{ 1.0f }; // world directions into the room's axes

		glm::vec3 Facing(const glm::vec3& normal) const;
		glm::vec3 Average() const;
	};

	// A room's probes: Count along each of its axes, each in the middle of its cell, x fastest.
	struct BounceGrid
	{
		glm::ivec3 Count{ 0 };
		std::vector<BounceFaces> Probes;

		size_t Index(int x, int y, int z) const { return static_cast<size_t>((z * Count.y + y) * Count.x + x); }
		// Between the eight probes around a point in the room's axes (from its centre).
		BounceFaces Sample(const glm::vec3& local, const glm::vec3& halfExtents) const;
	};

	// A lamp shining in a room now.
	struct BounceLamp
	{
		UUID Entity = UUID::Invalid;
		glm::vec3 Position{ 0.0f }; // in the room's axes, from its centre
		glm::vec3 Power{ 0.0f };    // its flux (linear RGB)
	};

	class BounceLight
	{
	public:
		struct OpenTrace; // Bake's work on the open rooms (BounceLight.cpp)

		BounceLight();
		~BounceLight();

		// Traces every room with Bounce against the physics world's still bodies. Deterministic.
		void Bake(Scene& scene);

		// A room's grid for the lamps shining now: each traced lamp's light where it falls, the others' (lit later, or
		// moved from where they were traced) evenly. gain: RoomBox::Fill per unit of flux. Null for a room that was not
		// traced. Kept until the lamps change.
		std::shared_ptr<const BounceGrid> Combine(UUID room, const glm::vec3& halfExtents, const std::vector<BounceLamp>& lamps, float gain);

		// The open rooms (RoomComponent::Open) once more, for a world in which something has moved since Bake, all of it
		// within `radius` of `centre`: a door that stands open now. Only what goes past there is traced again. It changes
		// nothing until SetState. Returns the state's number; -1 when there are no open rooms.
		int AddState(Scene& scene, const glm::vec3& centre, float radius);
		// How much of a state holds now, 0 (Bake's world) to 1. Several states add up: light that needs two of them at
		// once, through two doors in a row, is left out. False: there is no such state.
		bool SetState(int state, float weight);

		// What one lamp alone sends back at a point of an open room (RoomComponent::Open) when it burns: the average
		// irradiance per unit of its flux. local: in the room's axes, from its centre. 0 for a lamp that was not traced.
		glm::vec3 From(UUID room, const glm::vec3& local, UUID lamp) const;

	private:
		struct TracedLamp
		{
			glm::vec3 Position{ 0.0f };
			// Per probe. Its mean luminance over the room is 1; in an open room: the irradiance per unit of the lamp's flux.
			std::vector<BounceFaces> Shape;
		};
		struct TracedRoom
		{
			glm::ivec3 Count{ 0 };
			glm::vec3 HalfExtents{ 0.0f };
			bool Open = false;
			std::unordered_map<UUID, TracedLamp> Lamps;
			std::vector<BounceLamp> Current; // what Combined was made from
			float CurrentGain = 0.0f;
			std::shared_ptr<const BounceGrid> Combined;
		};

		struct Change
		{
			UUID Room, Lamp;
			std::vector<BounceFaces> Difference; // from Bake's world, per probe
		};
		struct State
		{
			std::vector<Change> Changes;
			float Weight = 0.0f;
		};
		struct Untouched
		{
			UUID Room, Lamp;
			std::vector<BounceFaces> Shape;
		};

		// A lamp's light in a room as Bake traced it, whatever states hold.
		const std::vector<BounceFaces>& BaseShape(UUID room, UUID lamp) const;

		std::unordered_map<UUID, TracedRoom> m_Rooms;
		Scope<OpenTrace> m_Open;
		std::vector<State> m_States;
		std::vector<Untouched> m_Untouched; // what states have changed, as it was
	};

}
