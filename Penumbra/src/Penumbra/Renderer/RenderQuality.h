#pragma once

#include "Penumbra/Core/Base.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace Penumbra {

	struct SceneRendererSettings;

	// The picture's quality (docs/Rendering.md, "Quality levels"): how sharp the shadows are, how far the sun's reach,
	// how fine the volumetric fog. Medium is the picture at 60 frames a second on the owner's M1 Pro (1600 x 900);
	// High the same on the target card, an RTX 3060 at 1080p (about 23 ms of the M1 Pro's GPU at 1600 x 900); Ultra goes
	// beyond; Low for older machines. Only the picture changes: the guards see the same in every one (they read the
	// shared light, fog and room math, never a shadow map's resolution or the fog's grid).
	enum class RenderQuality : uint8_t
	{
		Low,
		Medium,
		High,
		Ultra
	};

	inline constexpr std::array<RenderQuality, 4> AllRenderQualities = { RenderQuality::Low, RenderQuality::Medium, RenderQuality::High,
		RenderQuality::Ultra };

	const char* RenderQualityName(RenderQuality quality); // "low", "medium", "high", "ultra"
	std::optional<RenderQuality> RenderQualityFromName(std::string_view name); // case-insensitive; nullopt when unknown

	// Sets the fields a quality decides (shadow map sizes, cascades, the sun's shadow distance, the fog's grid, the
	// temporal anti-aliasing and the size the scene is drawn at) and
	// leaves the rest as they are.
	void ApplyRenderQuality(RenderQuality quality, SceneRendererSettings& settings);

}
