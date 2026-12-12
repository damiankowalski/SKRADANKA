#include "pnpch.h"
#include "Penumbra/Renderer/LightClusters.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace Penumbra {

	LightClusterGrid MakeLightClusterGrid(uint32_t width, uint32_t height, const glm::mat4& projection)
	{
		LightClusterGrid grid;
		// glm::perspectiveRH_ZO: [2][3] = -1, [3][3] = 0, [2][2] = f / (n - f), [3][2] = -f n / (f - n).
		const bool perspective = projection[2][3] == -1.0f && projection[3][3] == 0.0f && projection[3][2] < 0.0f;
		if (width == 0 || height == 0 || !perspective)
			return grid;
		const float nearClip = projection[3][2] / projection[2][2];
		const float farDivisor = projection[2][2] + 1.0f;
		float farClip = std::abs(farDivisor) > 1e-7f ? projection[3][2] / farDivisor : std::numeric_limits<float>::infinity();
		if (!(nearClip > 0.0f) || !std::isfinite(nearClip))
			return grid;
		if (!std::isfinite(farClip) || farClip <= nearClip)
			farClip = 1e4f;

		grid.TileSize = LightClusterTileSize;
		grid.Width = static_cast<float>(width);
		grid.Height = static_cast<float>(height);
		grid.CountX = static_cast<uint32_t>(std::ceil(grid.Width / grid.TileSize));
		grid.CountY = static_cast<uint32_t>(std::ceil(grid.Height / grid.TileSize));
		grid.CountZ = LightClusterSlices;
		grid.NearClip = nearClip;
		grid.FarClip = farClip;
		grid.Near = std::max(LightClusterNear, nearClip);
		const float far = std::max(LightClusterFar, grid.Near * 2.0f);
		grid.Scale = static_cast<float>(grid.CountZ - 1) / std::log(far / grid.Near);
		return grid;
	}

	uint32_t LightClusterSlice(const LightClusterGrid& grid, float viewDepth)
	{
		if (grid.CountZ == 0 || !(viewDepth > grid.Near))
			return 0;
		const float slice = std::floor(std::log(viewDepth / grid.Near) * grid.Scale) + 1.0f;
		return std::min(static_cast<uint32_t>(std::max(slice, 0.0f)), grid.CountZ - 1);
	}

	uint32_t LightClusterIndex(const LightClusterGrid& grid, const glm::vec2& pixel, float viewDepth)
	{
		if (grid.CountX == 0)
			return 0;
		const uint32_t x = std::min(static_cast<uint32_t>(std::max(pixel.x / grid.TileSize, 0.0f)), grid.CountX - 1);
		const uint32_t y = std::min(static_cast<uint32_t>(std::max(pixel.y / grid.TileSize, 0.0f)), grid.CountY - 1);
		return (LightClusterSlice(grid, viewDepth) * grid.CountY + y) * grid.CountX + x;
	}

	float LightClusterSliceStart(const LightClusterGrid& grid, uint32_t slice)
	{
		if (slice == 0)
			return grid.NearClip;
		return grid.Near * std::exp(static_cast<float>(slice - 1) / grid.Scale);
	}

	float LightClusterSliceEnd(const LightClusterGrid& grid, uint32_t slice)
	{
		if (slice + 1 >= grid.CountZ)
			return std::max(grid.FarClip, LightClusterSliceStart(grid, slice));
		return grid.Near * std::exp(static_cast<float>(slice) / grid.Scale);
	}

	namespace {

		// A box in view space, held as the transform into its own axes (centred) and its half extents.
		struct ClusterRoom
		{
			glm::mat4 ToLocal{ 1.0f };
			glm::vec3 HalfExtents{ 0.0f };
		};

		ClusterRoom MakeClusterRoom(const glm::vec4& row0, const glm::vec4& row1, const glm::vec4& row2, const glm::vec3& halfExtents,
			const glm::mat4& inverseView)
		{
			glm::mat4 worldToRoom(1.0f);
			for (int column = 0; column < 4; column++)
			{
				worldToRoom[column][0] = row0[column];
				worldToRoom[column][1] = row1[column];
				worldToRoom[column][2] = row2[column];
			}
			return { worldToRoom * inverseView, halfExtents };
		}

		// The room's box in view space (axis-aligned around it).
		void RoomBounds(const ClusterRoom& room, glm::vec3& lo, glm::vec3& hi)
		{
			const glm::mat4 toView = glm::inverse(room.ToLocal);
			lo = glm::vec3(std::numeric_limits<float>::max());
			hi = glm::vec3(std::numeric_limits<float>::lowest());
			for (int corner = 0; corner < 8; corner++)
			{
				const glm::vec3 local((corner & 1) ? room.HalfExtents.x : -room.HalfExtents.x, (corner & 2) ? room.HalfExtents.y : -room.HalfExtents.y,
					(corner & 4) ? room.HalfExtents.z : -room.HalfExtents.z);
				const glm::vec3 point = glm::vec3(toView * glm::vec4(local, 1.0f));
				lo = glm::min(lo, point);
				hi = glm::max(hi, point);
			}
		}

		// Visits the clusters meeting a reach (a view-space box), and within it a sphere (radius > 0) and a room (if any),
		// adding (cluster, index) for each.
		void CoverClusters(const LightClusterGrid& grid, const glm::mat4& projection, const std::vector<glm::vec3>& rays, glm::vec3 reachLo,
			glm::vec3 reachHi, const glm::vec3& center, float radius, const ClusterRoom* room, uint32_t index, std::vector<glm::uvec2>& pairs)
		{
			if (glm::any(glm::greaterThan(reachLo, reachHi)))
				return;
			// View space looks down -Z: the reach's nearest and farthest visible depths.
			const float nearest = std::max(-reachHi.z, grid.NearClip);
			const float farthest = -reachLo.z;
			if (farthest <= grid.NearClip)
				return;
			const uint32_t cornersX = grid.CountX + 1;

			const uint32_t z0 = LightClusterSlice(grid, nearest), z1 = LightClusterSlice(grid, farthest);
			for (uint32_t z = z0; z <= z1; z++)
			{
				// A little deeper both ways, and a little wider below: the GPU's rounding of a point near a boundary.
				const float start = LightClusterSliceStart(grid, z) * 0.999f;
				const float end = LightClusterSliceEnd(grid, z) * 1.001f;
				const float slack = 0.002f * end;

				// The tiles the reach's box covers within this slice (its corners there, projected).
				const float sliceNear = std::max(nearest, start), sliceFar = std::min(farthest, end);
				glm::vec2 lo(std::numeric_limits<float>::max()), hi(std::numeric_limits<float>::lowest());
				for (int corner = 0; corner < 8; corner++)
				{
					const glm::vec4 point((corner & 1) ? reachHi.x : reachLo.x, (corner & 2) ? reachHi.y : reachLo.y,
						(corner & 4) ? -sliceFar : -sliceNear, 1.0f);
					const glm::vec4 clip = projection * point;
					const glm::vec2 ndc = glm::vec2(clip) / clip.w;
					const glm::vec2 pixel((ndc.x * 0.5f + 0.5f) * grid.Width, (0.5f - ndc.y * 0.5f) * grid.Height);
					lo = glm::min(lo, pixel);
					hi = glm::max(hi, pixel);
				}
				if (hi.x < 0.0f || hi.y < 0.0f || lo.x > grid.Width || lo.y > grid.Height)
					continue;
				auto tile = [&](float pixel, uint32_t count) {
					return std::min(static_cast<uint32_t>(std::clamp(pixel / grid.TileSize, 0.0f, static_cast<float>(count - 1))), count - 1);
				};
				const uint32_t x0 = tile(lo.x - 1.0f, grid.CountX), x1 = tile(hi.x + 1.0f, grid.CountX);
				const uint32_t y0 = tile(lo.y - 1.0f, grid.CountY), y1 = tile(hi.y + 1.0f, grid.CountY);

				for (uint32_t y = y0; y <= y1; y++)
				{
					for (uint32_t x = x0; x <= x1; x++)
					{
						glm::vec3 boxLo(std::numeric_limits<float>::max()), boxHi(std::numeric_limits<float>::lowest());
						for (int corner = 0; corner < 8; corner++)
						{
							const glm::vec3 point = rays[(y + ((corner >> 1) & 1)) * cornersX + x + (corner & 1)] * ((corner & 4) ? end : start);
							boxLo = glm::min(boxLo, point);
							boxHi = glm::max(boxHi, point);
						}
						boxLo -= slack;
						boxHi += slack;
						if (radius > 0.0f)
						{
							const glm::vec3 offset = glm::clamp(center, boxLo, boxHi) - center;
							if (glm::dot(offset, offset) > radius * radius)
								continue;
						}
						if (room)
						{
							// The cluster's box in the room's axes: its centre moved, its half size through |rotation|.
							const glm::mat4& m = room->ToLocal;
							const glm::vec3 middle = glm::vec3(m * glm::vec4((boxLo + boxHi) * 0.5f, 1.0f));
							const glm::vec3 extent = (boxHi - boxLo) * 0.5f;
							const glm::vec3 reach(glm::abs(m[0][0]) * extent.x + glm::abs(m[1][0]) * extent.y + glm::abs(m[2][0]) * extent.z,
								glm::abs(m[0][1]) * extent.x + glm::abs(m[1][1]) * extent.y + glm::abs(m[2][1]) * extent.z,
								glm::abs(m[0][2]) * extent.x + glm::abs(m[1][2]) * extent.y + glm::abs(m[2][2]) * extent.z);
							if (glm::any(glm::greaterThan(glm::abs(middle), room->HalfExtents + reach + slack)))
								continue;
						}
						pairs.emplace_back((z * grid.CountY + y) * grid.CountX + x, index);
					}
				}
			}
		}

		// Counting sort of (cluster, index) pairs into Indices from `offset` on; each cluster's first and count land in
		// its cell's components `first` and `first + 1`. Returns the longest list.
		uint32_t SortPairs(const std::vector<glm::uvec2>& pairs, std::vector<glm::uvec4>& cells, std::vector<uint32_t>& indices, uint32_t offset,
			int first)
		{
			for (const glm::uvec2& pair : pairs)
				cells[pair.x][first + 1]++;
			uint32_t longest = 0;
			for (glm::uvec4& cell : cells)
			{
				cell[first] = offset;
				offset += cell[first + 1];
				longest = std::max(longest, cell[first + 1]);
				cell[first + 1] = 0;
			}
			indices.resize(offset);
			for (const glm::uvec2& pair : pairs)
			{
				glm::uvec4& cell = cells[pair.x];
				indices[cell[first] + cell[first + 1]++] = pair.y;
			}
			return longest;
		}

	}

	void BuildLightClusters(const LightClusterGrid& grid, const glm::mat4& view, const glm::mat4& projection, std::span<const GPU::Light> lights,
		std::span<const GPU::LightRoom> lightRooms, uint32_t firstLight, std::span<const GPU::Room> rooms, LightClusters& clusters)
	{
		clusters.Cells.assign(grid.CellCount(), glm::uvec4(0));
		clusters.Indices.clear();
		clusters.MostLights = 0;
		if (grid.CellCount() == 0)
			return;

		// The view-space rays through the tiles' corners, scaled to view depth 1 (a point at depth d is ray * d).
		const glm::mat4 inverseProjection = glm::inverse(projection);
		const uint32_t cornersX = grid.CountX + 1;
		std::vector<glm::vec3> rays(static_cast<size_t>(cornersX) * (grid.CountY + 1));
		for (uint32_t y = 0; y <= grid.CountY; y++)
		{
			for (uint32_t x = 0; x <= grid.CountX; x++)
			{
				const float px = std::min(static_cast<float>(x) * grid.TileSize, grid.Width);
				const float py = std::min(static_cast<float>(y) * grid.TileSize, grid.Height);
				const glm::vec4 point = inverseProjection * glm::vec4(px / grid.Width * 2.0f - 1.0f, 1.0f - py / grid.Height * 2.0f, 1.0f, 1.0f);
				const glm::vec3 ray = glm::vec3(point) / point.w;
				rays[y * cornersX + x] = ray / -ray.z;
			}
		}

		const glm::mat4 inverseView = glm::inverse(view);
		std::vector<glm::uvec2>& pairs = clusters.Pairs; // (cluster, light or room)
		pairs.clear();
		for (uint32_t i = firstLight; i < static_cast<uint32_t>(lights.size()); i++)
		{
			const GPU::Light& light = lights[i];
			if (light.Type == GPU::LightDirectional || !(light.Range > 0.0f))
				continue;
			const glm::vec3 center = glm::vec3(view * glm::vec4(light.Position, 1.0f));
			// The light's reach: the sphere of its range, within its room's box when it stands in one.
			glm::vec3 reachLo = center - light.Range, reachHi = center + light.Range;
			if (i < lightRooms.size() && lightRooms[i].HalfExtents.w != 0.0f)
			{
				const GPU::LightRoom& bound = lightRooms[i];
				const ClusterRoom room = MakeClusterRoom(bound.Row0, bound.Row1, bound.Row2, glm::vec3(bound.HalfExtents), inverseView);
				glm::vec3 roomLo, roomHi;
				RoomBounds(room, roomLo, roomHi);
				CoverClusters(grid, projection, rays, glm::max(reachLo, roomLo), glm::min(reachHi, roomHi), center, light.Range, &room, i, pairs);
			}
			else
				CoverClusters(grid, projection, rays, reachLo, reachHi, center, light.Range, nullptr, i, pairs);
		}
		clusters.MostLights = SortPairs(pairs, clusters.Cells, clusters.Indices, 0, 0);

		pairs.clear();
		for (uint32_t i = 0; i < static_cast<uint32_t>(rooms.size()); i++)
		{
			const GPU::Room& bound = rooms[i];
			const ClusterRoom room = MakeClusterRoom(bound.Row0, bound.Row1, bound.Row2, glm::vec3(bound.HalfExtents), inverseView);
			glm::vec3 roomLo, roomHi;
			RoomBounds(room, roomLo, roomHi);
			CoverClusters(grid, projection, rays, roomLo, roomHi, glm::vec3(0.0f), 0.0f, &room, i, pairs);
		}
		SortPairs(pairs, clusters.Cells, clusters.Indices, static_cast<uint32_t>(clusters.Indices.size()), 2);
	}

}
