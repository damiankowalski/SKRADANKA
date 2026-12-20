#pragma once

#include "Penumbra/Core/Base.h"

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>

// Per-copy variation (MeshComponent::Variation): copies of one prop differ a little in shade and warmth by where they
// stand, so a row of crates or a room of chairs does not look stamped out. The copy's place (its world origin, to the
// centimetre) seeds it, so the same scene always looks the same and copies keep being drawn together (the shade rides in
// each instance's constants). The renderer computes it here and the shader (Mesh.hlsl, GetSurface) tints the albedo by
// VariationTint; perception darkens what it reads by VariationAlbedo, the tint's luminance, so a thief against a dark
// crate is judged against the crate as drawn. Change both or neither.

namespace Penumbra {

	// How far a copy strays at Variation 1: its albedo times 1 +- MaxShade, warmer or cooler by up to MaxWarmth.
	constexpr float VariationMaxShade = 0.22f;
	constexpr float VariationMaxWarmth = 0.08f;

	struct CopyVariation
	{
		float Shade = 0.0f;  // the albedo times 1 + Shade (below 0: a darker, grimier copy)
		float Warmth = 0.0f; // red up and blue down by it (below 0: cooler)
	};

	namespace Detail {
		inline uint32_t VariationHash(uint32_t x)
		{
			// A 32-bit integer mix (lowbias32): every input bit reaches every output bit.
			x ^= x >> 16;
			x *= 0x7feb352du;
			x ^= x >> 15;
			x *= 0x846ca68bu;
			x ^= x >> 16;
			return x;
		}

		inline float VariationUnit(uint32_t h) { return static_cast<float>(h >> 8) * (1.0f / 16777216.0f) * 2.0f - 1.0f; }
	}

	// The variation of the copy whose origin is at `origin`, at `amount` (0 none .. 1 full).
	inline CopyVariation VariationAt(const glm::vec3& origin, float amount)
	{
		const float a = std::isfinite(amount) ? std::clamp(amount, 0.0f, 1.0f) : 0.0f;
		if (a <= 0.0f)
			return {};
		uint32_t h = 0x9e3779b9u;
		for (int axis = 0; axis < 3; axis++)
		{
			const float cm = std::isfinite(origin[axis]) ? std::round(origin[axis] * 100.0f) : 0.0f;
			h = Detail::VariationHash(h ^ static_cast<uint32_t>(static_cast<int32_t>(std::clamp(cm, -2.0e9f, 2.0e9f))));
		}
		const uint32_t h2 = Detail::VariationHash(h ^ 0x68e31da4u);
		return { Detail::VariationUnit(h) * VariationMaxShade * a, Detail::VariationUnit(h2) * VariationMaxWarmth * a };
	}

	// What the albedo is multiplied by (shaders/Mesh.hlsl mirrors it).
	inline glm::vec3 VariationTint(const CopyVariation& v)
	{
		return (1.0f + v.Shade) * glm::vec3(1.0f + v.Warmth, 1.0f, 1.0f - v.Warmth);
	}

	// The tint's luminance (Rec. 709, as Math::Luminance): what perception multiplies a copy's albedo by.
	inline float VariationAlbedo(const CopyVariation& v)
	{
		const glm::vec3 t = VariationTint(v);
		return 0.2126f * t.r + 0.7152f * t.g + 0.0722f * t.b;
	}

}
