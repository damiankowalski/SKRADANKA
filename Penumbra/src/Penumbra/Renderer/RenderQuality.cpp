#include "pnpch.h"
#include "Penumbra/Renderer/RenderQuality.h"

#include "Penumbra/Renderer/SceneRenderer.h"

#include <cctype>

namespace Penumbra {

	namespace {

		struct QualityLevel
		{
			const char* Name;
			uint32_t CascadeResolution, SpotShadowResolution, PointShadowResolution, CascadeCount;
			float ShadowDistance;
			uint32_t FogGridWidth, FogGridHeight, FogGridDepth;
			bool HighShadows; // PointLightComponent::HighShadows
			bool TemporalAA;
			float SceneScale;
		};

		// Shadow maps (depth, 4 bytes a texel; the lamps' maps twice, with their still layers): Medium about 300 MB,
		// High about 800 MB, Ultra about 1 GB. The fog's grid keeps the screen's 16:9 shape; a finer one than Medium's
		// costs about 1.4 ms on the M1 Pro and shows nothing in the tavern or the street, so only Ultra has it.
		constexpr QualityLevel Levels[] = {
			{ "low", 1024, 512, 128, 3, 40.0f, 120, 68, 48, false, false, 1.0f },
			{ "medium", 2048, 1024, 256, 4, 60.0f, 160, 90, 64, false, true, 0.75f },
			{ "high", 3072, 2048, 512, 4, 80.0f, 160, 90, 64, true, true, 1.0f },
			{ "ultra", 4096, 2048, 512, 4, 100.0f, 240, 135, 96, true, true, 1.0f },
		};

		const QualityLevel& LevelOf(RenderQuality quality) { return Levels[static_cast<size_t>(quality)]; }

	}

	const char* RenderQualityName(RenderQuality quality) { return LevelOf(quality).Name; }

	std::optional<RenderQuality> RenderQualityFromName(std::string_view name)
	{
		for (RenderQuality quality : AllRenderQualities)
		{
			const std::string_view candidate = RenderQualityName(quality);
			if (candidate.size() == name.size() &&
				std::equal(candidate.begin(), candidate.end(), name.begin(),
					[](char a, char b) { return a == static_cast<char>(std::tolower(static_cast<unsigned char>(b))); }))
				return quality;
		}
		return std::nullopt;
	}

	void ApplyRenderQuality(RenderQuality quality, SceneRendererSettings& settings)
	{
		const QualityLevel& level = LevelOf(quality);
		settings.Quality = quality;
		settings.CascadeResolution = level.CascadeResolution;
		settings.SpotShadowResolution = level.SpotShadowResolution;
		settings.PointShadowResolution = level.PointShadowResolution;
		settings.CascadeCount = level.CascadeCount;
		settings.ShadowDistance = level.ShadowDistance;
		settings.FogGridWidth = level.FogGridWidth;
		settings.FogGridHeight = level.FogGridHeight;
		settings.FogGridDepth = level.FogGridDepth;
		settings.HighShadows = level.HighShadows;
		settings.TemporalAA = level.TemporalAA;
		settings.SceneScale = level.SceneScale;
	}

}
