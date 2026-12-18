#include "TestHelpers.h"

#include "Penumbra/Renderer/LightClusters.h"
#include "Penumbra/Renderer/RenderCamera.h"
#include "Penumbra/Scene/RoomUtils.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <chrono>
#include <algorithm>
#include <random>

using namespace Penumbra;

// Light culling (Renderer/LightClusters.h): the clusters' lists must hold every light reaching a point in them (or a
// pixel goes dark where it should be lit) and should hold few others (or culling saves nothing). The renderer's picture
// with and without culling is compared in RendererTests.cpp.

namespace {

	GPU::Light PointLight(const glm::vec3& position, float range)
	{
		GPU::Light light{};
		light.Type = GPU::LightPoint;
		light.Position = position;
		light.Range = range;
		light.ShadowIndex = -1;
		return light;
	}

	// A room box as SceneRenderer fills it: world to the room's axes as rows, the centre folded into w.
	GPU::LightRoom Room(const glm::vec3& center, const glm::vec3& halfExtents, float yawDegrees = 0.0f)
	{
		const glm::mat3 toLocal = glm::transpose(glm::mat3_cast(glm::angleAxis(glm::radians(yawDegrees), glm::vec3(0.0f, 1.0f, 0.0f))));
		const glm::vec3 offset = -(toLocal * center);
		GPU::LightRoom room;
		room.Row0 = glm::vec4(toLocal[0][0], toLocal[1][0], toLocal[2][0], offset.x);
		room.Row1 = glm::vec4(toLocal[0][1], toLocal[1][1], toLocal[2][1], offset.y);
		room.Row2 = glm::vec4(toLocal[0][2], toLocal[1][2], toLocal[2][2], offset.z);
		room.HalfExtents = glm::vec4(halfExtents, 1.0f);
		return room;
	}

	bool Inside(const GPU::LightRoom& room, const glm::vec3& point)
	{
		if (room.HalfExtents.w == 0.0f)
			return true;
		const glm::vec4 p(point, 1.0f);
		const glm::vec3 local = glm::abs(glm::vec3(glm::dot(room.Row0, p), glm::dot(room.Row1, p), glm::dot(room.Row2, p)));
		return glm::all(glm::lessThanEqual(local, glm::vec3(room.HalfExtents)));
	}

	// 0..1 from the generator's raw output: std::uniform_real_distribution differs between standard libraries, so
	// the same seed would make other scenes on Windows than on macOS.
	struct UnitRandom
	{
		std::mt19937 Generator;
		float operator()() { return static_cast<float>(Generator() >> 8) / 16777216.0f; }
	};

	bool Lists(const LightClusters& clusters, uint32_t cluster, uint32_t light)
	{
		const glm::uvec4 cell = clusters.Cells[cluster];
		for (uint32_t j = 0; j < cell.y; j++)
			if (clusters.Indices[cell.x + j] == light)
				return true;
		return false;
	}

	// The world point a pixel shows at a view depth.
	glm::vec3 Unproject(const RenderCamera& camera, const LightClusterGrid& grid, const glm::vec2& pixel, float depth)
	{
		const glm::vec4 point = glm::inverse(camera.Projection) *
								glm::vec4(pixel.x / grid.Width * 2.0f - 1.0f, 1.0f - pixel.y / grid.Height * 2.0f, 1.0f, 1.0f);
		glm::vec3 ray = glm::vec3(point) / point.w;
		ray /= -ray.z;
		return glm::vec3(glm::inverse(camera.View) * glm::vec4(ray * depth, 1.0f));
	}

}

TEST_SUITE("Renderer")
{
	TEST_CASE("Light clusters: a perspective view gets a grid of 64-pixel tiles and log-spaced slices; other views get none")
	{
		const RenderCamera camera = RenderCamera::Perspective({ 0.0f, 1.5f, 0.0f }, glm::quat(1.0f, 0.0f, 0.0f, 0.0f), 60.0f, 1600.0f / 900.0f, 0.05f, 500.0f);
		const LightClusterGrid grid = MakeLightClusterGrid(1600, 900, camera.Projection);
		CHECK(grid.CountX == 25);
		CHECK(grid.CountY == 15);
		CHECK(grid.CountZ == LightClusterSlices);
		CHECK(grid.NearClip == doctest::Approx(0.05f));
		CHECK(grid.FarClip == doctest::Approx(500.0f).epsilon(0.01));

		// Slices: nearer than Near is slice 0, each depth falls in the slice whose ends hold it, the far plane in the last.
		CHECK(LightClusterSlice(grid, 0.5f) == 0);
		for (float depth : { 1.5f, 3.0f, 7.0f, 20.0f, 60.0f, 110.0f })
		{
			const uint32_t slice = LightClusterSlice(grid, depth);
			CHECK(LightClusterSliceStart(grid, slice) <= doctest::Approx(depth));
			CHECK(LightClusterSliceEnd(grid, slice) >= doctest::Approx(depth));
		}
		CHECK(LightClusterSlice(grid, 400.0f) == LightClusterSlices - 1);
		CHECK(LightClusterSliceEnd(grid, LightClusterSlices - 1) == doctest::Approx(500.0f).epsilon(0.01));
		CHECK(LightClusterIndex(grid, { 1599.5f, 899.5f }, 0.5f) == 25 * 15 - 1);

		// An orthographic view or an empty viewport: no grid (every pixel takes every light).
		CHECK(MakeLightClusterGrid(1600, 900, glm::orthoRH_ZO(-10.0f, 10.0f, -10.0f, 10.0f, 0.1f, 100.0f)).CountX == 0);
		CHECK(MakeLightClusterGrid(0, 900, camera.Projection).CountX == 0);
	}

	TEST_CASE("Light clusters list every light reaching a point in them, in and out of rooms, and few others")
	{
		UnitRandom unit{ std::mt19937(7) };
		const RenderCamera camera = RenderCamera::Perspective({ 2.0f, 1.7f, 6.0f },
			glm::angleAxis(glm::radians(25.0f), glm::vec3(0.0f, 1.0f, 0.0f)) * glm::angleAxis(glm::radians(-10.0f), glm::vec3(1.0f, 0.0f, 0.0f)),
			60.0f, 1600.0f / 900.0f, 0.05f, 500.0f);
		const LightClusterGrid grid = MakeLightClusterGrid(1600, 900, camera.Projection);

		// A sun first (never listed), then lamps all round the eye, some bounded by rooms turned every which way.
		std::vector<GPU::Light> lights;
		std::vector<GPU::LightRoom> rooms;
		GPU::Light sun{};
		sun.Type = GPU::LightDirectional;
		sun.Direction = glm::vec3(0.0f, -1.0f, 0.0f);
		lights.push_back(sun);
		rooms.emplace_back();
		for (int i = 0; i < 120; i++)
		{
			const float x = unit(), y = unit(), z = unit(), range = unit();
			const glm::vec3 position(-40.0f + 80.0f * x, 4.0f * y, -40.0f + 80.0f * z);
			lights.push_back(PointLight(position, 0.5f + 9.5f * range));
			if (i % 3 == 0)
			{
				const float ox = unit(), oz = unit(), sx = unit(), sz = unit(), yaw = unit();
				rooms.push_back(Room(position + glm::vec3(ox - 0.5f, 0.0f, oz - 0.5f), glm::vec3(1.0f + 4.0f * sx, 1.5f, 1.0f + 4.0f * sz),
					360.0f * yaw));
			}
			else
				rooms.emplace_back();
		}
		LightClusters clusters;
		const auto begin = std::chrono::steady_clock::now();
		for (int pass = 0; pass < 3; pass++)
			BuildLightClusters(grid, camera.View, camera.Projection, lights, rooms, 1, {}, clusters);
		MESSAGE("clusters built in ", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count() / 3.0, " ms");
		REQUIRE(clusters.Cells.size() == grid.CellCount());

		size_t reached = 0;
		for (int sample = 0; sample < 20000; sample++)
		{
			const float px = unit(), py = unit();
			const glm::vec2 pixel(1600.0f * px, 900.0f * py);
			const float depth = std::exp(std::log(0.06f) + (std::log(150.0f) - std::log(0.06f)) * unit());
			const glm::vec3 point = Unproject(camera, grid, pixel, depth);
			const uint32_t cluster = LightClusterIndex(grid, pixel, depth);
			for (uint32_t i = 1; i < lights.size(); i++)
			{
				if (glm::distance(point, lights[i].Position) >= lights[i].Range || !Inside(rooms[i], point))
					continue;
				reached++;
				if (!Lists(clusters, cluster, i))
				{
					INFO("light ", i, " at depth ", depth, " pixel ", pixel.x, ", ", pixel.y);
					CHECK(Lists(clusters, cluster, i));
				}
			}
		}
		CHECK(reached > 2000);
		for (uint32_t index : clusters.Indices)
			CHECK(index >= 1); // the sun is every pixel's anyway

		// Few others: a pixel looks at a small part of the 120 lamps.
		const double average = static_cast<double>(clusters.Indices.size()) / static_cast<double>(clusters.Cells.size());
		CHECK(average < 4.0);
		CHECK(clusters.MostLights < 40);
	}

	TEST_CASE("Room grime: creases where two sides meet darken, a face's middle and the open room stay clean")
	{
		RoomBox room;
		room.Center = { 0.0f, 1.5f, 0.0f };
		room.HalfExtents = { 3.0f, 1.5f, 2.0f };
		room.Grime = 0.6f;
		room.GrimeReach = 0.5f;
		const std::vector<RoomBox> rooms = { room };
		CHECK(GrimeAt(rooms, { 0.0f, 0.0f, -2.0f }) == doctest::Approx(0.4f));  // the foot of the north wall
		CHECK(GrimeAt(rooms, { 3.0f, 1.5f, -2.0f }) == doctest::Approx(0.4f));  // the north-east corner, halfway up
		CHECK(GrimeAt(rooms, { 0.0f, 3.0f, 2.0f }) == doctest::Approx(0.4f));   // under the ceiling, the south wall
		CHECK(GrimeAt(rooms, { 0.0f, 1.5f, -2.0f }) == doctest::Approx(1.0f));  // the middle of a wall
		CHECK(GrimeAt(rooms, { 0.0f, 0.0f, 0.0f }) == doctest::Approx(1.0f));   // the middle of the floor
		CHECK(GrimeAt(rooms, { 0.0f, 1.5f, 0.0f }) == doctest::Approx(1.0f));   // the air in the middle
		const float near = GrimeAt(rooms, { 0.0f, 0.2f, -2.0f }), far = GrimeAt(rooms, { 0.0f, 0.4f, -2.0f });
		CHECK(near > 0.4f);
		CHECK(far > near);                                                       // fading up the wall
		CHECK(GrimeAt(rooms, { 0.0f, 0.0f, -2.08f }) == doctest::Approx(0.4f));  // a wall's face just outside the box
		CHECK(GrimeAt(rooms, { 0.0f, 0.0f, -2.5f }) == doctest::Approx(1.0f));  // beyond the room
		room.Grime = 0.0f;
		CHECK(GrimeAt(std::vector<RoomBox>{ room }, { 0.0f, 0.0f, -2.0f }) == doctest::Approx(1.0f));
	}

	TEST_CASE("Light clusters list every room holding a point in them, the smaller rooms first")
	{
		UnitRandom unit{ std::mt19937(11) };
		const RenderCamera camera = RenderCamera::Perspective({ 0.0f, 1.7f, 0.0f }, glm::angleAxis(glm::radians(-40.0f), glm::vec3(0.0f, 1.0f, 0.0f)),
			60.0f, 1600.0f / 900.0f, 0.05f, 500.0f);
		const LightClusterGrid grid = MakeLightClusterGrid(1600, 900, camera.Projection);

		// Rooms turned every which way, some nested, sorted smallest first as the renderer sorts them.
		std::vector<GPU::Room> rooms;
		for (int i = 0; i < 40; i++)
		{
			const float x = unit(), z = unit(), sx = unit(), sy = unit(), sz = unit(), yaw = unit();
			const GPU::LightRoom box = Room(glm::vec3(-30.0f + 60.0f * x, 1.5f, -30.0f + 60.0f * z),
				glm::vec3(0.5f + 6.0f * sx, 0.5f + 2.0f * sy, 0.5f + 6.0f * sz), 360.0f * yaw);
			rooms.push_back({ box.Row0, box.Row1, box.Row2, glm::vec4(glm::vec3(box.HalfExtents), 0.5f) });
		}
		auto volume = [](const GPU::Room& room) { return room.HalfExtents.x * room.HalfExtents.y * room.HalfExtents.z; };
		std::sort(rooms.begin(), rooms.end(), [&](const GPU::Room& a, const GPU::Room& b) { return volume(a) < volume(b); });

		LightClusters clusters;
		BuildLightClusters(grid, camera.View, camera.Projection, {}, {}, 0, rooms, clusters);
		size_t inside = 0;
		for (int sample = 0; sample < 20000; sample++)
		{
			const float px = unit(), py = unit();
			const glm::vec2 pixel(1600.0f * px, 900.0f * py);
			const float depth = std::exp(std::log(0.06f) + (std::log(80.0f) - std::log(0.06f)) * unit());
			const glm::vec3 point = Unproject(camera, grid, pixel, depth);
			const glm::uvec4 cell = clusters.Cells[LightClusterIndex(grid, pixel, depth)];
			for (uint32_t r = 0; r < rooms.size(); r++)
			{
				GPU::LightRoom box{ rooms[r].Row0, rooms[r].Row1, rooms[r].Row2, glm::vec4(glm::vec3(rooms[r].HalfExtents), 1.0f) };
				if (!Inside(box, point))
					continue;
				inside++;
				bool listed = false;
				for (uint32_t j = 0; j < cell.w; j++)
					listed = listed || clusters.Indices[cell.z + j] == r;
				CHECK(listed);
			}
		}
		CHECK(inside > 1000);
		// Each list in increasing order: the first room holding a point is the smallest.
		for (const glm::uvec4& cell : clusters.Cells)
			for (uint32_t j = 1; j < cell.w; j++)
				CHECK(clusters.Indices[cell.z + j - 1] < clusters.Indices[cell.z + j]);
	}

	TEST_CASE("Light clusters leave out a lamp behind the eye, and a roomed lamp beyond its room's walls")
	{
		const RenderCamera camera = RenderCamera::Perspective({ 0.0f, 1.5f, 20.0f }, glm::quat(1.0f, 0.0f, 0.0f, 0.0f), 60.0f, 1600.0f / 900.0f, 0.05f, 500.0f);
		const LightClusterGrid grid = MakeLightClusterGrid(1600, 900, camera.Projection);
		const std::vector<GPU::Light> lights = { PointLight({ 0.0f, 1.5f, 0.0f }, 10.0f), PointLight({ 0.0f, 1.5f, 0.0f }, 10.0f),
			PointLight({ 0.0f, 1.5f, 30.0f }, 5.0f) };
		const std::vector<GPU::LightRoom> rooms = { GPU::LightRoom{}, Room({ 0.0f, 1.5f, 0.0f }, { 2.0f, 1.5f, 2.0f }), GPU::LightRoom{} };
		LightClusters clusters;
		BuildLightClusters(grid, camera.View, camera.Projection, lights, rooms, 0, {}, clusters);

		auto clusterAt = [&](const glm::vec3& world) {
			const glm::vec4 clip = camera.Projection * camera.View * glm::vec4(world, 1.0f);
			const glm::vec2 pixel((clip.x / clip.w * 0.5f + 0.5f) * grid.Width, (0.5f - clip.y / clip.w * 0.5f) * grid.Height);
			return LightClusterIndex(grid, pixel, clip.w);
		};
		// In the room both lamps light; 6 m to the side (in range, beyond the room's wall) only the unbounded one.
		CHECK(Lists(clusters, clusterAt({ 0.5f, 1.0f, 0.5f }), 0));
		CHECK(Lists(clusters, clusterAt({ 0.5f, 1.0f, 0.5f }), 1));
		CHECK(Lists(clusters, clusterAt({ 6.0f, 1.0f, 0.0f }), 0));
		CHECK_FALSE(Lists(clusters, clusterAt({ 6.0f, 1.0f, 0.0f }), 1));
		// The lamp 10 m behind the eye, reaching 5 m, is in no list.
		for (uint32_t index : clusters.Indices)
			CHECK(index != 2);
	}
}
