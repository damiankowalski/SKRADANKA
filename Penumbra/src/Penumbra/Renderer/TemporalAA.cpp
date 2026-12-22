#include "pnpch.h"
#include "Penumbra/Renderer/TemporalAA.h"

namespace Penumbra {

	namespace {

		float Halton(uint32_t index, uint32_t base)
		{
			float result = 0.0f, fraction = 1.0f;
			while (index > 0)
			{
				fraction /= static_cast<float>(base);
				result += fraction * static_cast<float>(index % base);
				index /= base;
			}
			return result;
		}

	}

	glm::vec2 TemporalJitter(uint64_t index, uint32_t phases)
	{
		// Halton from 1: index 0 would be the corner (0, 0).
		const uint32_t phase = static_cast<uint32_t>(index % std::max(phases, 1u)) + 1;
		return glm::vec2(Halton(phase, 2), Halton(phase, 3)) - 0.5f;
	}

	uint32_t TemporalJitterPhaseCount(float sceneScale)
	{
		const float scale = std::isfinite(sceneScale) ? std::clamp(sceneScale, MinSceneScale, 1.0f) : 1.0f;
		return static_cast<uint32_t>(std::ceil(static_cast<float>(TemporalJitterPhases) / (scale * scale)));
	}

	glm::uvec2 ScaledRenderSize(uint32_t width, uint32_t height, float sceneScale)
	{
		const float scale = std::isfinite(sceneScale) ? std::clamp(sceneScale, MinSceneScale, 1.0f) : 1.0f;
		return glm::max(glm::uvec2(glm::round(glm::vec2(static_cast<float>(width), static_cast<float>(height)) * scale)), glm::uvec2(1));
	}

	glm::mat4 JitterProjection(const glm::mat4& projection, const glm::vec2& jitterPixels, uint32_t width, uint32_t height)
	{
		// Clip x and y gain the shift times w (2 clip units a screen), so after the divide by w every depth moves alike;
		// for a perspective camera w comes from the depth, for an orthographic one it is 1.
		glm::mat4 jittered = projection;
		const glm::vec2 shift = jitterPixels * glm::vec2(2.0f / static_cast<float>(std::max(width, 1u)), -2.0f / static_cast<float>(std::max(height, 1u)));
		for (int column = 0; column < 4; column++)
		{
			jittered[column][0] += shift.x * projection[column][3];
			jittered[column][1] += shift.y * projection[column][3];
		}
		return jittered;
	}

}
