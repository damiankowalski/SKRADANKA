#pragma once

#include "Penumbra/Core/Base.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

// Decals (DecalComponent): soot over a torch, a stain on the floor, a damp streak down a wall. A box that darkens and
// tints what is drawn inside it, broken up by a world-space noise. Shared by the renderer (mirrored in
// shaders/ViewBindings.hlsli, DecalNoise and ApplyDecals) and the perception system, so a guard sees the thief against
// the same sooty wall the player sees. Change both or neither.

namespace Penumbra {

	class Scene;

	struct DecalBox
	{
		glm::vec3 Center{ 0.0f };
		glm::mat3 ToLocal{ 1.0f }; // world directions into the decal's axes (its rotation, inverted)
		glm::vec3 HalfExtents{ 0.5f };
		glm::vec3 Color{ 0.0f };   // DecalComponent::Color, linear
		float Strength = 0.0f;     // 0..1
		float Softness = 0.5f;     // 0.01..1: the share of each half extent over which it fades in from the box's sides
		float Breakup = 0.5f;      // 0..1: how much the noise eats into it
		float NoiseScale = 0.2f;   // metres: the size of the noise's blotches
		float Wetness = 0.0f;      // 0..1: how much smoother (wetter) the surface gets (the picture only)
		float Puddles = 0.0f;      // 0..1: how high water stands in the relief's hollows (the picture only)
	};

	// The scene's enabled decals; past `limit`, the ones nearest the camera (the renderer keeps MaxDecals, perception
	// all of them).
	constexpr uint32_t MaxDecals = 256;
	std::vector<DecalBox> GatherDecals(Scene& scene, const glm::vec3& camera, size_t limit = MaxDecals);

	// Value noise in [0, 1] on a 3D lattice (two octaves), from integer hashing: the same on the CPU and the GPU.
	float DecalNoise(const glm::vec3& point);

	// How much of the decal covers a point (0..1): its soft box times its broken-up noise times its strength.
	float DecalCoverage(const DecalBox& decal, const glm::vec3& point);

	// The albedo at a point once every decal holding it is laid over (in the order given).
	glm::vec3 ApplyDecals(const std::vector<DecalBox>& decals, const glm::vec3& point, glm::vec3 albedo);
	// The same for a reflectance (perception's albedo, a luminance): the luminance of the colour above, exactly.
	float ApplyDecals(const std::vector<DecalBox>& decals, const glm::vec3& point, float reflectance);

}
