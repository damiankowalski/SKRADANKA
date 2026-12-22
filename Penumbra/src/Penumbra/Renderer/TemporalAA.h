#pragma once

#include "Penumbra/Core/Base.h"

#include <glm/glm.hpp>

#include <cstdint>

namespace Penumbra {

	// Temporal anti-aliasing (shaders/TemporalAA.hlsl, docs/Rendering.md): the camera's sub-pixel offset in frame
	// `index` of a run of frames with a history, in pixels within (-0.5, 0.5). Eight points of the Halton (2, 3)
	// sequence: spread evenly over the pixel whichever eight frames in a row are taken, and the same every run.
	glm::vec2 TemporalJitter(uint64_t index);
	constexpr uint32_t TemporalJitterPhases = 8;

	// The projection moved by `jitterPixels` on a viewport of `width` x `height` pixels: every point lands that many
	// pixels over on screen, whatever its depth.
	glm::mat4 JitterProjection(const glm::mat4& projection, const glm::vec2& jitterPixels, uint32_t width, uint32_t height);

	// The share of a new frame in the picture where nothing moves: the rest is the history's. About ten frames make
	// most of the picture, a sixth of a second at 60 frames a second.
	constexpr float TemporalNewFrameShare = 0.1f;
	// A camera that moved farther than this in one frame has cut to another place: the history is dropped.
	constexpr float TemporalCutDistance = 2.0f;

}
