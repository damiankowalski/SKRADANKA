#pragma once

#include "Penumbra/Core/Base.h"
#include "Penumbra/Renderer/RenderCamera.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <unordered_map>
#include <vector>

namespace Penumbra {

	// A point or spot light with CastShadows, asking for one of the renderer's few shadow maps.
	struct ShadowCandidate
	{
		size_t LightIndex = 0; // the caller's own index
		glm::vec3 Position{ 0.0f };
		float Range = 0.0f;
	};

	struct ShadowSlotAssignment
	{
		std::vector<size_t> Shadowed; // LightIndex of the lamps that get a map; the position is the slot
		std::vector<size_t> LeftOut;  // LightIndex of the lamps left out of the picture
		uint32_t Overflow = 0;        // of those, lamps in view that found no map left
	};

	// A lamp with CastShadows never lights through walls. The shadow maps go to the lamps whose light reaches the
	// view (the sphere of their range meets the frustum), the nearest to the eye first. A lamp out of view lights
	// nothing on screen and is left out; a lamp in view with no map left (the farthest ones) is left out too rather
	// than drawn without its shadow, shining through every wall around it. Perception always shadows lamps by ray.
	ShadowSlotAssignment AssignShadowSlots(const std::vector<ShadowCandidate>& candidates, const Frustum& view, const glm::vec3& eye,
		uint32_t slots);

	// One slot of the shadow map cache: whose map it holds and what the map was drawn from. A lamp's shadow map is
	// drawn again only when that changes (a lamp moves, a door swings, someone walks within its reach), so a street
	// of lanterns costs its shadows once, not every frame.
	struct ShadowCacheSlot
	{
		uint64_t Lamp = 0;     // the lamp's UUID; 0: free
		uint64_t Pose = 0;     // where the lamp stood and how far it reached when its map was drawn; 0: not drawn
		uint64_t Content = 0;  // what its still map shows: the casters in its reach that stand still
		uint64_t Moving = 0;   // what was drawn over it: the casters in its reach that move (0: none)
		uint64_t LastUsed = 0; // the frame it last served
	};

	// What a lamp's map would show this frame: its pose, the casters in its reach that stand still and those that move
	// (characters, carried things, a swinging door: ShadowMotion).
	struct ShadowContent
	{
		uint64_t Pose = 0;
		uint64_t Still = 0;
		uint64_t Moving = 0; // 0: nothing moving in its reach
	};

	// How a cached map is brought up to date. Every map keeps two layers: the still casters, drawn once and kept, and
	// the live map the lights sample, which is the still layer copied with the moving casters drawn over it. A thief
	// walking past a candle costs a copy and his own body, not the room's every prop again.
	enum class ShadowRefresh
	{
		None,   // the map still shows what it should
		Moving, // copy the still layer into the live map and draw the moving casters over it
		Full    // draw the still layer anew, then as Moving
	};

	// What a slot needs this frame. A lamp that moved, or a slot never drawn, is always drawn in full; a change among the
	// still casters (a door coming to rest, a prop taken) waits while `stillBudget` is false (drawn in a frame or two:
	// MaxShadowRefreshes); a change among the moving ones only needs the copy. Updates the slot to what is drawn.
	ShadowRefresh UpdateShadowSlot(ShadowCacheSlot& slot, const ShadowContent& now, bool stillBudget);

	// Which meshes move: a mesh whose world transform changed in the last `settleFrames` frames, and every skinned mesh
	// (posed anew each frame), is drawn as a moving caster; one that keeps still that long joins the still layer.
	class ShadowMotion
	{
	public:
		static constexpr uint64_t SettleFrames = 30;

		// Records an entity's transform this frame; true while it moves (or settled less than SettleFrames ago).
		bool Update(uint64_t key, const glm::mat4& world, uint64_t frame);
		// Forgets the entities not seen for a while (destroyed, or a new scene).
		void Prune(uint64_t frame);
		void Clear() { m_States.clear(); }
		size_t Size() const { return m_States.size(); }

	private:
		struct State
		{
			glm::mat4 World{ 1.0f };
			uint64_t LastMoved = 0; // 0: never seen moving
			uint64_t LastSeen = 0;
		};
		std::unordered_map<uint64_t, State> m_States;
	};

	// Gives each lamp that gets a shadow map this frame (UUIDs, nearest first) a slot of the cache: the one that already
	// holds its map, else a slot no such lamp holds, the longest unused first (cleared: Pose = Content = 0).
	// Returns the slot of each lamp in the same order.
	std::vector<uint32_t> AssignCacheSlots(const std::vector<uint64_t>& lamps, std::vector<ShadowCacheSlot>& cache, uint64_t frame);

}
