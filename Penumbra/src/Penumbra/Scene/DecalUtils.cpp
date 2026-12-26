#include "pnpch.h"
#include "Penumbra/Scene/DecalUtils.h"

#include "Penumbra/Math/Math.h"
#include "Penumbra/Scene/Components.h"
#include "Penumbra/Scene/Entity.h"
#include "Penumbra/Scene/Scene.h"

#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>

namespace Penumbra {

	namespace {

		float Hash(int32_t x, int32_t y, int32_t z)
		{
			uint32_t h = static_cast<uint32_t>(x) * 73856093u ^ static_cast<uint32_t>(y) * 19349663u ^ static_cast<uint32_t>(z) * 83492791u;
			h = (h ^ (h >> 13)) * 1274126177u;
			h ^= h >> 16;
			return static_cast<float>(h & 0xFFFFFFu) / 16777215.0f;
		}

		float ValueNoise(const glm::vec3& p)
		{
			const glm::vec3 cell = glm::floor(p);
			const glm::vec3 f = p - cell;
			const glm::vec3 u = f * f * (3.0f - 2.0f * f);
			const int32_t x = static_cast<int32_t>(cell.x), y = static_cast<int32_t>(cell.y), z = static_cast<int32_t>(cell.z);
			auto lerp = [](float a, float b, float t) { return a + (b - a) * t; };
			const float x00 = lerp(Hash(x, y, z), Hash(x + 1, y, z), u.x), x10 = lerp(Hash(x, y + 1, z), Hash(x + 1, y + 1, z), u.x);
			const float x01 = lerp(Hash(x, y, z + 1), Hash(x + 1, y, z + 1), u.x),
						x11 = lerp(Hash(x, y + 1, z + 1), Hash(x + 1, y + 1, z + 1), u.x);
			return lerp(lerp(x00, x10, u.y), lerp(x01, x11, u.y), u.z);
		}

		float SmoothStep(float edge0, float edge1, float x)
		{
			const float t = std::clamp((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
			return t * t * (3.0f - 2.0f * t);
		}

	}

	std::vector<DecalBox> GatherDecals(Scene& scene, const glm::vec3& camera, size_t limit)
	{
		std::vector<DecalBox> decals;
		for (auto [handle, decal] : scene.GetRegistry().view<DecalComponent>().each())
		{
			const float strength = std::clamp(Math::Finite(decal.Strength, 0.0f), 0.0f, 1.0f);
			if (!decal.Enabled || strength <= 0.0f)
				continue;
			Entity entity(handle, &scene);
			DecalBox box;
			box.Center = scene.GetWorldPosition(entity);
			box.ToLocal = glm::mat3_cast(glm::inverse(glm::normalize(scene.GetWorldRotation(entity))));
			box.HalfExtents = glm::max(Math::Finite(decal.HalfExtents, glm::vec3(0.0f)), glm::vec3(0.001f));
			box.Color = glm::clamp(Math::Finite(decal.Color, glm::vec3(0.0f)), glm::vec3(0.0f), glm::vec3(1.0f));
			box.Strength = strength;
			box.Softness = std::clamp(Math::Finite(decal.Softness, 0.5f), 0.01f, 1.0f);
			box.Breakup = std::clamp(Math::Finite(decal.Breakup, 0.5f), 0.0f, 1.0f);
			box.NoiseScale = std::max(Math::Finite(decal.NoiseScale, 0.2f), 0.01f);
			box.Wetness = std::clamp(Math::Finite(decal.Wetness, 0.0f), 0.0f, 1.0f);
			box.Puddles = std::clamp(Math::Finite(decal.Puddles, 0.0f), 0.0f, 1.0f);
			decals.push_back(box);
		}
		if (decals.size() > limit)
		{
			std::stable_sort(decals.begin(), decals.end(), [&](const DecalBox& a, const DecalBox& b) {
				return glm::length(a.Center - camera) < glm::length(b.Center - camera);
			});
			decals.resize(limit);
		}
		return decals;
	}

	float DecalNoise(const glm::vec3& point)
	{
		return 0.65f * ValueNoise(point) + 0.35f * ValueNoise(point * 2.03f + glm::vec3(17.0f));
	}

	float DecalCoverage(const DecalBox& decal, const glm::vec3& point)
	{
		const glm::vec3 local = decal.ToLocal * (point - decal.Center);
		const glm::vec3 inside = 1.0f - glm::abs(local) / decal.HalfExtents; // 1 at the middle, 0 at a side
		if (inside.x <= 0.0f || inside.y <= 0.0f || inside.z <= 0.0f)
			return 0.0f;
		const float edge = SmoothStep(0.0f, decal.Softness, inside.x) * SmoothStep(0.0f, decal.Softness, inside.y) *
						   SmoothStep(0.0f, decal.Softness, inside.z);
		const float noise = DecalNoise(local / decal.NoiseScale);
		// The noise eats in from the edges: where the box fades, only the noise's high blotches stay.
		const float broken = SmoothStep(decal.Breakup * (1.0f - edge), decal.Breakup * (1.0f - edge) + 0.35f, noise);
		return decal.Strength * edge * (decal.Breakup > 0.0f ? broken : 1.0f);
	}

	glm::vec3 ApplyDecals(const std::vector<DecalBox>& decals, const glm::vec3& point, glm::vec3 albedo)
	{
		for (const DecalBox& decal : decals)
		{
			const float cover = DecalCoverage(decal, point);
			if (cover > 0.0f)
				albedo = albedo + (decal.Color - albedo) * cover;
		}
		return albedo;
	}

	float ApplyDecals(const std::vector<DecalBox>& decals, const glm::vec3& point, float reflectance)
	{
		for (const DecalBox& decal : decals)
		{
			const float cover = DecalCoverage(decal, point);
			if (cover > 0.0f)
				reflectance = reflectance + (Math::Luminance(decal.Color) - reflectance) * cover;
		}
		return reflectance;
	}

}
