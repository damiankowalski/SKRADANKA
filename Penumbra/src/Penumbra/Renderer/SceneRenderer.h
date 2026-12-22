#pragma once

#include "Penumbra/Core/Base.h"
#include "Penumbra/Renderer/DebugDraw.h"
#include "Penumbra/Renderer/LevelOfDetail.h"
#include "Penumbra/Renderer/RenderCamera.h"
#include "Penumbra/Renderer/RenderQuality.h"
#include "Penumbra/Renderer/RendererTypes.h"
#include "Penumbra/Renderer/ShadowSlots.h"
#include "Penumbra/Scene/FogUtils.h"

#include <nvrhi/nvrhi.h>

#include <array>
#include <filesystem>
#include <optional>
#include <string>

namespace Penumbra {

	class RenderDevice;
	class Scene;
	class GpuResourceCache;

	// The parts of Render() timed on the GPU one by one (GetGpuPassTimesMs): where the frame's GPU time goes.
	enum class GpuPass : uint32_t
	{
		Shadows,  // shadow maps drawn this frame (cascades, the lamps' maps that changed, the player's eye)
		Fog,      // volumetric fog: lighting the froxels and summing them along the view rays
		Prepass,  // depth and normals
		SSAO,
		Lighting, // the lit opaque meshes, the sky, translucent meshes, fire and smoke
		Post,     // fog of war mask, bloom, tonemap, debug lines and the HUD
		Count
	};
	constexpr size_t GpuPassCount = static_cast<size_t>(GpuPass::Count);
	using GpuPassTimes = std::array<float, GpuPassCount>;
	// "shadows", "fog", "prepass", "ssao", "lighting", "post": the names in the frame-statistics log.
	const char* GetGpuPassName(GpuPass pass);

	struct SceneRendererSettings
	{
		// The quality level the fields below it come from (RenderQuality.h; ApplyRenderQuality sets them, the defaults
		// are Medium's). Change it with SceneRenderer::SetQuality, which makes the shadow maps and the fog's grid again.
		RenderQuality Quality = RenderQuality::Medium;
		uint32_t CascadeResolution = 2048;
		uint32_t SpotShadowResolution = 1024;
		uint32_t PointShadowResolution = 256; // 32 cube maps at 256 take the memory 8 at 512 did
		uint32_t EyeMapResolution = 1024; // fog of war: the player's eye depth cube (per face)
		// Volumetric fog: the froxel grid over the view frustum (columns, rows, depth slices) and how far it reaches.
		uint32_t FogGridWidth = 160;
		uint32_t FogGridHeight = 90;
		uint32_t FogGridDepth = 64;
		float FogDistance = 64.0f;
		float FogUnshadowedLight = Penumbra::FogUnshadowedLight; // share of a lamp without a shadow map that lights the fog (it would shine through walls; perception uses the same, Scene/FogUtils.h)
		float ShadowDistance = 60.0f;
		// Lamps with PointLightComponent::HighShadows get the shadow maps those with CastShadows leave (High and Ultra).
		// --debug-ui nohighshadows to compare.
		bool HighShadows = false;
		// Lamps keep a still shadow layer and draw only the moving casters over a copy of it (ShadowRefresh). Off: any
		// change in a lamp's reach draws its whole map again (the earlier way; --debug-ui noshadowcache, to compare).
		bool ShadowStillLayers = true;
		// Copies of one mesh part with one set of textures are drawn with one call. Off: one call each (the earlier
		// way; --debug-ui noinstancing, to compare).
		bool Instancing = true;
		// Light culling: the screen is cut into clusters (tiles by depth slices) listing the lights that reach them, and a
		// pixel loops over its cluster's lights only (LightClusters.h). Off: every pixel over every light (the earlier
		// way; --debug-ui nolightculling, to compare).
		bool LightCulling = true;
		// Levels of detail and draw distance: a model small on screen is drawn from its lighter files, or not at all, cast
		// shadow included (LevelOfDetail.h). Off: every model at full detail at any distance (the earlier way;
		// --debug-ui nolod, to compare).
		bool LevelsOfDetail = true;
		// Block compression of textures (BC7, normal maps BC5; docs/Rendering.md, "Texture compression"), applied to
		// textures as they are first uploaded. Off: 8-bit RGBA with mips, as before (--debug-ui nocompress, to compare).
		bool TextureCompression = true;
		// Edge smoothing after the tone curve (shaders/Post.hlsl, PSEdgeSmooth): a short blur along each edge the
		// picture's brightness shows, no history (nothing smears). Off: hard stair-stepped edges, as before
		// (--debug-ui noedgesmooth, to compare).
		bool EdgeSmoothing = true;
		// Temporal anti-aliasing (TemporalAA.h, shaders/TemporalAA.hlsl): the camera jitters by a fraction of a pixel each
		// frame and each frame is blended into the ones before, followed along the motion vectors. Edges, thin rails and
		// fine texture stop crawling; the edge smoothing above is left out while it is on. Off on Low (RenderQuality.h);
		// --debug-ui notaa to compare.
		bool TemporalAA = true;
		// Upscaling: the share of the screen's width and height the scene is drawn at (0.5 to 1); the temporal
		// anti-aliasing gathers the full-size picture from the jittered frames (docs/Rendering.md). The HUD, the fire, the
		// bloom and the tone curve stay full size. Without TemporalAA the scene is always drawn full size. A picture of
		// one frame has nothing to gather from: draw stills at 1. --debug-ui scale100 to compare. (The user's render scale,
		// UserSettings::RenderScale, is another thing: the size of the whole viewport, the HUD included.)
		float SceneScale = 0.75f;
		LodThresholds Lods;
		uint32_t CascadeCount = 4;
		bool DrawOverlay = true;
	};

	struct SceneRendererStatistics
	{
		uint32_t DrawCalls = 0;
		uint32_t Triangles = 0;
		uint32_t Lights = 0;
		uint32_t ShadowViews = 0; // shadow map views drawn this frame (the cascades, and the lamps' maps whose still layer changed)
		uint32_t ShadowCopies = 0; // lamps' map views brought up to date by copying the still layer and drawing the movers
		uint32_t ShadowMaps = 0;  // lamps with a shadow map this frame (most of them kept from earlier frames)
		uint32_t LeftOutLamps = 0; // lamps in view with CastShadows, no shadow map left and no room: left out, not lit through walls
		uint32_t CulledObjects = 0; // left out of the frame: outside the view and casting no shadow, or too small to draw
		uint32_t LighterObjects = 0; // drawn from a lighter level of detail (LevelOfDetail.h)
		uint32_t MostClusterLights = 0; // the most point and spot lights one pixel loops over (its light cluster's)
	};

	// Physically based forward renderer:
	//   shadows (cascades, spot, point cube maps; PCSS soft filtering) -> volumetric fog (froxels lit by the
	//   lamps, integrated along every view ray) -> depth/normal prepass -> SSAO -> forward PBR with IBL, seen
	//   through the fog -> sky -> translucent + smoke -> temporal anti-aliasing (then the fire) -> bloom -> ACES tonemap
	//   -> HUD.
	// The final sRGB-encoded image is GetOutputTexture(); Present() copies it into a swap chain.
	class SceneRenderer
	{
	public:
		explicit SceneRenderer(RenderDevice& device, const SceneRendererSettings& settings = {});
		~SceneRenderer();

		SceneRenderer(const SceneRenderer&) = delete;
		SceneRenderer& operator=(const SceneRenderer&) = delete;

		void SetViewportSize(uint32_t width, uint32_t height);
		uint32_t GetViewportWidth() const { return m_Width; }
		uint32_t GetViewportHeight() const { return m_Height; }
		// The size the last frame's scene was drawn at (SceneRendererSettings::SceneScale of the viewport's).
		glm::uvec2 GetRenderSize() const { return { m_RenderWidth, m_RenderHeight }; }

		void Render(Scene& scene, const RenderCamera& camera);
		void Present(nvrhi::IFramebuffer* target);

		nvrhi::ITexture* GetOutputTexture() const { return m_Output; }
		DebugDraw& GetDebugDraw() { return m_DebugDraw; }
		const SceneRendererStatistics& GetStatistics() const { return m_Statistics; }
		// Milliseconds the GPU spent on a recent Render() (a few frames old: queries are read back
		// once finished). Empty until the first result arrives.
		std::optional<float> GetGpuTimeMs() const;
		// The same frame's GPU time by pass (GpuPass), in milliseconds; empty with GetGpuTimeMs().
		std::optional<GpuPassTimes> GetGpuPassTimesMs() const;
		SceneRendererSettings& GetSettings() { return m_Settings; }
		// Switches the quality level (RenderQuality.h): waits for the GPU, then makes the shadow maps and the fog's grid
		// at the new sizes (every lamp's map is drawn again on the next frame). Nothing happens when it is already in use.
		void SetQuality(RenderQuality quality);

		// Reads the last rendered frame back to the CPU (RGBA8, sRGB encoded).
		bool ReadOutputPixels(std::vector<uint8_t>& pixels, uint32_t& width, uint32_t& height);
		// Tests and tools: reads the last frame's integrated volumetric fog back (shaders/FogIntegrate.hlsl), one
		// texel per froxel, x fastest then y then the depth slice: rgb = light scattered in from the eye to the
		// slice's far end, a = transmittance over the same stretch. size is the grid (FogGrid* settings).
		bool ReadFogVolume(std::vector<glm::vec4>& texels, glm::uvec3& size);
		bool SaveScreenshot(const std::filesystem::path& path);

	private:
		// The size the scene should be drawn at with the settings as they are.
		glm::uvec2 DesiredRenderSize() const;
		void CreateTargets(); // at the viewport's size and DesiredRenderSize(), once the GPU is idle

		struct Impl;
		Scope<Impl> m_Impl;

		SceneRendererSettings m_Settings;
		SceneRendererStatistics m_Statistics;
		DebugDraw m_DebugDraw;
		uint32_t m_Width = 0;
		uint32_t m_Height = 0;
		uint32_t m_RenderWidth = 0; // the size the scene is drawn at (SceneRendererSettings::SceneScale)
		uint32_t m_RenderHeight = 0;
		nvrhi::TextureHandle m_Output;
	};

}
