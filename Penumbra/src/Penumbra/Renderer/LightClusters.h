#pragma once

#include "Penumbra/Core/Base.h"
#include "Penumbra/Renderer/RendererTypes.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <span>
#include <vector>

namespace Penumbra {

	// Light culling: the view frustum cut into clusters (screen tiles by depth slices), each listing the point and
	// spot lights whose light may reach it. A pixel (and a fog froxel) loops over its cluster's list instead of over
	// every light. Slices are spaced by the logarithm of the depth: slice 0 runs from the eye to Near, the others
	// each Scale-th of a natural log step deeper, the last one to the far plane. Keep ClusterIndex in step with
	// ClusterIndex in shaders/ViewBindings.hlsli.
	struct LightClusterGrid
	{
		uint32_t CountX = 0;   // 0: no grid (every pixel loops over every light)
		uint32_t CountY = 0;
		uint32_t CountZ = 0;
		float TileSize = 64.0f; // pixels
		float Width = 0.0f;     // the viewport (pixels)
		float Height = 0.0f;
		float Near = 1.0f;      // where slice 1 begins (view depth, metres)
		float Scale = 1.0f;     // slices per natural log step of the depth
		float NearClip = 0.05f; // the camera's near and far planes: the first and last slices' ends
		float FarClip = 500.0f;

		uint32_t CellCount() const { return CountX * CountY * CountZ; }
	};

	constexpr float LightClusterTileSize = 64.0f;
	constexpr uint32_t LightClusterSlices = 24;
	constexpr float LightClusterNear = 1.0f;  // metres: nearer than this is one slice
	constexpr float LightClusterFar = 120.0f; // metres: the last slice begins about here and runs to the far plane

	// The grid for a viewport (pixels) and a camera's projection; no grid (CountX 0) for one that is not a perspective
	// projection with D3D depth range (glm::perspectiveRH_ZO).
	LightClusterGrid MakeLightClusterGrid(uint32_t width, uint32_t height, const glm::mat4& projection);

	// The slice of a view depth, and the cluster of a pixel (from the viewport's top left) at a view depth.
	uint32_t LightClusterSlice(const LightClusterGrid& grid, float viewDepth);
	uint32_t LightClusterIndex(const LightClusterGrid& grid, const glm::vec2& pixel, float viewDepth);
	// Where slice `slice` begins and ends (view depth).
	float LightClusterSliceStart(const LightClusterGrid& grid, uint32_t slice);
	float LightClusterSliceEnd(const LightClusterGrid& grid, uint32_t slice);

	struct LightClusters
	{
		// Per cluster: x where its lights begin in Indices, y how many; z where its rooms begin, w how many.
		std::vector<glm::uvec4> Cells;
		// Light indices, cluster after cluster, then room indices likewise; each cluster's in increasing order.
		std::vector<uint32_t> Indices;
		uint32_t MostLights = 0;        // the longest list
		std::vector<glm::uvec2> Pairs;  // scratch: (cluster, light) as found, kept to reuse its memory
	};

	// Lists, for every cluster, the lights from firstLight on (point and spot lights; directional lights come first
	// and every pixel takes them) whose range meets the cluster, and whose room (lightRooms[i], HalfExtents.w 0: none)
	// meets it too; and the rooms (dimming the sky's light) whose box meets it. Conservative: a point a light reaches,
	// or a room holds, is always in a cluster listing it. view and projection are the camera's, the projection the one
	// the grid was made for.
	void BuildLightClusters(const LightClusterGrid& grid, const glm::mat4& view, const glm::mat4& projection, std::span<const GPU::Light> lights,
		std::span<const GPU::LightRoom> lightRooms, uint32_t firstLight, std::span<const GPU::Room> rooms, LightClusters& clusters);

}
