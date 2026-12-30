#include "pnpch.h"
#include "Penumbra/Renderer/SceneRenderer.h"

#include "Penumbra/AI/FogOfWarSystem.h"
#include "Penumbra/Animation/AnimationSystem.h"
#include "Penumbra/Animation/PoseCache.h"
#include "Penumbra/Asset/AssetManager.h"
#include "Penumbra/Asset/Importers.h"
#include "Penumbra/Core/Timer.h"
#include "Penumbra/Renderer/GpuResourceCache.h"
#include "Penumbra/Renderer/LevelOfDetail.h"
#include "Penumbra/Renderer/LightClusters.h"
#include "Penumbra/Renderer/RenderDevice.h"
#include "Penumbra/Renderer/ShadowSlots.h"
#include "Penumbra/Renderer/ShaderLibrary.h"
#include "Penumbra/Renderer/TemporalAA.h"
#include "Penumbra/Scene/Entity.h"
#include "Penumbra/Scene/FogUtils.h"
#include "Penumbra/Scene/LightUtils.h"
#include "Penumbra/Scene/DecalUtils.h"
#include "Penumbra/Scene/LookUtils.h"
#include "Penumbra/Scene/RoomUtils.h"
#include "Penumbra/Scene/VariationUtils.h"
#include "Penumbra/UI/HudFont.h"
#include "Penumbra/UI/Overlay.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/packing.hpp>


#include <map>
#include <tuple>

namespace Penumbra {

	namespace {

		constexpr nvrhi::Format DepthFormat = nvrhi::Format::D32;
		constexpr nvrhi::Format NormalFormat = nvrhi::Format::RGBA16_FLOAT;
		constexpr nvrhi::Format AOFormat = nvrhi::Format::R8_UNORM;
		constexpr nvrhi::Format ContactShadowFormat = nvrhi::Format::RG16_FLOAT; // factor, its lamp's index
		constexpr nvrhi::Format HDRFormat = nvrhi::Format::RGBA16_FLOAT;
		constexpr nvrhi::Format MotionFormat = nvrhi::Format::RG16_FLOAT; // the motion vectors (Mesh.hlsl, PSPrepass)
		constexpr float NoMotion = -16.0f; // where the prepass drew nothing (shaders/TemporalAA.hlsl)
		constexpr nvrhi::Format OutputFormat = nvrhi::Format::RGBA8_UNORM;
		constexpr nvrhi::Format CubeFormat = nvrhi::Format::RGBA16_FLOAT;

		constexpr uint32_t EnvironmentSize = 512;
		constexpr uint32_t IrradianceSize = 32;
		constexpr uint32_t PrefilteredSize = 128;
		constexpr uint32_t PrefilteredMips = 6;
		constexpr uint32_t BRDFLutSize = 128;
		constexpr uint32_t MaxBloomMips = 6;
		constexpr float ShadowNearPlane = 0.05f;
		// Shadow maps drawn again in a frame because something moved in their lamp's reach (ShadowSlots.h); the rest wait a
		// frame or two. Maps for lamps that are new to their slot, or moved, are always drawn.
		constexpr uint32_t MaxShadowRefreshes = 8;

		// FNV-1a over raw bytes: a fingerprint of what a shadow map shows.
		void HashBytes(uint64_t& hash, const void* data, size_t size)
		{
			const auto* bytes = static_cast<const uint8_t*>(data);
			for (size_t i = 0; i < size; i++)
			{
				hash ^= bytes[i];
				hash *= 1099511628211ull;
			}
		}

		uint32_t MipCount(uint32_t size)
		{
			uint32_t count = 1;
			while (size > 1)
			{
				size /= 2;
				count++;
			}
			return count;
		}

		nvrhi::ShaderHandle LoadShader(nvrhi::IDevice* device, const char* name, nvrhi::ShaderType type)
		{
			const ShaderBytecode bytecode = ShaderLibrary::Find(name, device->getGraphicsAPI() == nvrhi::GraphicsAPI::VULKAN ? ShaderFormat::Spirv : ShaderFormat::Dxil);
			PN_CORE_VERIFY(bytecode, "Shader missing from the shader library");
			return device->createShader(nvrhi::ShaderDesc().setShaderType(type).setDebugName(name), bytecode.Data, bytecode.Size);
		}

		nvrhi::RenderState MakeRenderState(bool depthTest, bool depthWrite, nvrhi::ComparisonFunc depthFunc, nvrhi::RasterCullMode cull,
			bool alphaBlend = false, bool additive = false, bool depthClip = true)
		{
			nvrhi::RenderState state;
			state.depthStencilState.setDepthTestEnable(depthTest).setDepthWriteEnable(depthWrite).setDepthFunc(depthFunc);
			state.rasterState.setCullMode(cull).setFrontCounterClockwise(true).setDepthClipEnable(depthClip);
			auto& target = state.blendState.targets[0];
			if (alphaBlend)
			{
				target.enableBlend()
					.setSrcBlend(nvrhi::BlendFactor::SrcAlpha)
					.setDestBlend(nvrhi::BlendFactor::InvSrcAlpha)
					.setSrcBlendAlpha(nvrhi::BlendFactor::One)
					.setDestBlendAlpha(nvrhi::BlendFactor::InvSrcAlpha);
			}
			else if (additive)
			{
				target.enableBlend().setSrcBlend(nvrhi::BlendFactor::One).setDestBlend(nvrhi::BlendFactor::One);
			}
			return state;
		}

		nvrhi::ViewportState FullViewport(uint32_t width, uint32_t height)
		{
			return nvrhi::ViewportState().addViewportAndScissorRect(nvrhi::Viewport(static_cast<float>(width), static_cast<float>(height)));
		}

		struct DrawItem
		{
			const GpuMesh* Mesh = nullptr;
			nvrhi::IBuffer* VertexBuffer = nullptr; // the mesh's, or the skinned copy of a skinned instance
			uint32_t IndexOffset = 0;
			uint32_t IndexCount = 0;
			GPU::DrawConstants Constants{};
			nvrhi::IBindingSet* MaterialSet = nullptr;
			glm::mat4 World{ 1.0f };
			BoundingBox Bounds;
			bool CastShadows = true;
			bool Translucent = false;
			// Alpha tested (MaterialData::AlphaCutoff): the cutout pipelines, which cut where the albedo's alpha is below
			// Constants.AlphaCutoff, cull no face, and in the shadows read the albedo.
			bool Cutout = false;
			bool TwoSided = false; // MaterialData::DoubleSided without a cutoff: no face culled, nothing cut

			nvrhi::ITexture* Albedo = nullptr; // the albedo texture, for a cutout shadow caster (white when none)
			bool SightBlocker = false; // drawn into the fog of war's eye map
			bool TakesDecals = false;  // static: decals mark it (skinned bodies walk through them)
			bool Moving = false;       // skinned, or moved lately (ShadowMotion): drawn over the lamps' still shadow layer
			// The model at full detail, set on its first opaque part only: the lamps' still shadow layers know a caster by it and
			// its place, not by the level of detail it is drawn at (LevelOfDetail.h), so a prop turning lighter as the eye
			// walks away does not draw a lamp's map again.
			const MeshData* Model = nullptr;
			float CameraDistance = 0.0f;
		};

		// Copies of one mesh part drawn with one call: Count instances from Base in the frame's instance buffer.
		struct MeshBatch
		{
			const DrawItem* Draw = nullptr; // the first copy: mesh, vertex buffer, index range, textures
			uint32_t Base = 0;
			uint32_t Count = 0;
			uint32_t IndexCount = 0; // the draw's, or more: a body's parts that follow each other in one shadow draw
		};

		// What makes two draws one batch: the same mesh part from the same vertex buffer (a skinned body has its own)
		// and, for the lit passes, the same textures. Everything else is per instance.
		struct BatchKey
		{
			const void* Mesh = nullptr;
			const void* VertexBuffer = nullptr;
			const void* MaterialSet = nullptr;
			uint32_t IndexOffset = 0;
			uint32_t IndexCount = 0;
			bool Cutout = false;
			bool TwoSided = false;
			bool operator==(const BatchKey&) const = default;
		};
		struct BatchKeyHash
		{
			size_t operator()(const BatchKey& key) const
			{
				size_t hash = std::hash<const void*>()(key.Mesh);
				auto mix = [&hash](size_t value) { hash ^= value + 0x9e3779b97f4a7c15ull + (hash << 6) + (hash >> 2); };
				mix(std::hash<const void*>()(key.VertexBuffer));
				mix(std::hash<const void*>()(key.MaterialSet));
				mix(key.IndexOffset);
				mix(key.IndexCount);
				mix((key.Cutout ? 1u : 0u) | (key.TwoSided ? 2u : 0u));
				return hash;
			}
		};

		struct ShadowView
		{
			glm::mat4 ViewProj;
			nvrhi::IFramebuffer* Framebuffer = nullptr;
			nvrhi::ITexture* Texture = nullptr;
			uint32_t Slice = 0;
			uint32_t Resolution = 0;
			// A lamp's cached map (ShadowSlots.h): its still layer and how this frame brings it up to date. Without a
			// still layer (the cascades, the eye map) every caster is drawn into Texture.
			nvrhi::IFramebuffer* StillFramebuffer = nullptr;
			nvrhi::ITexture* StillTexture = nullptr;
			ShadowRefresh Refresh = ShadowRefresh::Full;
			uint8_t* HasMovers = nullptr; // whether movers are drawn over the live map's copy of the still layer
		};

		struct SampledTexture
		{
			nvrhi::ITexture* Texture = nullptr;
			int Mip = -1; // -1 = all mips
			nvrhi::TextureDimension Dimension = nvrhi::TextureDimension::Unknown;

			auto Key() const { return std::make_tuple(Texture, Mip, static_cast<int>(Dimension)); }
		};

		// GPU state of one skinned entity: its joint palette and the skinned vertices all passes draw.
		struct SkinInstance
		{
			const MeshData* Source = nullptr;
			// The mesh's shapes this entity shows ((index into MeshData::Morphs, weight), MeshComponent::Shapes) and its
			// own bind-pose vertices with them blended in, the skinning's input in place of the mesh's (none: no shapes).
			std::vector<std::pair<uint32_t, float>> Shapes;
			nvrhi::BufferHandle ShapedVertices;
			std::vector<Vertex> PendingShapedVertices; // written before the next skinning
			nvrhi::BufferHandle Vertices;
			nvrhi::BufferHandle JointMatrices;
			nvrhi::BindingSetHandle BindingSet;
			uint64_t LastUsedFrame = 0;
		};

		struct SkinJob
		{
			SkinInstance* Instance = nullptr;
			std::vector<glm::mat4> JointMatrices;
			uint32_t VertexCount = 0;
		};

		// One face of a cube depth map (point light shadows, the fog of war's eye map). Faces in D3D order
		// (+X, -X, +Y, -Y, +Z, -Z); mirrored X to match D3D cube addressing. Sampled in Lighting.hlsli and FogOfWar.hlsl.
		glm::mat4 CubeFaceViewProj(const glm::vec3& position, uint32_t face, float nearPlane, float farPlane)
		{
			static const glm::vec3 s_FaceDirections[6] = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };
			static const glm::vec3 s_FaceUps[6] = { { 0, 1, 0 }, { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 }, { 0, 1, 0 }, { 0, 1, 0 } };
			const glm::mat4 projection = glm::scale(glm::mat4(1.0f), glm::vec3(-1.0f, 1.0f, 1.0f)) *
										 glm::perspectiveRH_ZO(glm::radians(90.0f), 1.0f, nearPlane, farPlane);
			return projection * glm::lookAtRH(position, position + s_FaceDirections[face], s_FaceUps[face]);
		}

		// Skinned instances not drawn for this many frames release their buffers (several scenes,
		// such as the editor and play mode, can share one renderer).
		constexpr uint64_t SkinInstanceLifetime = 120;

	}

	struct SceneRenderer::Impl
	{
		nvrhi::IDevice* Device = nullptr;
		Scope<GpuResourceCache> Cache;
		nvrhi::CommandListHandle CommandList;

		// GPU time of Render(), whole and by pass: a few frames' timestamp pairs in flight, read back frames later.
		struct GpuTimer
		{
			nvrhi::TimerQueryHandle Whole;
			std::array<nvrhi::TimerQueryHandle, GpuPassCount> Passes;
			bool Pending = false;
		};
		std::array<GpuTimer, 4> GpuTimers;
		std::optional<float> GpuTimeMs;
		std::optional<GpuPassTimes> GpuPassMs;

		void CollectGpuTimers()
		{
			for (GpuTimer& timer : GpuTimers)
			{
				if (!timer.Pending || !Device->pollTimerQuery(timer.Whole))
					continue;
				bool passesDone = true;
				for (const nvrhi::TimerQueryHandle& pass : timer.Passes)
					passesDone = passesDone && Device->pollTimerQuery(pass);
				if (!passesDone)
					continue;
				GpuTimeMs = Device->getTimerQueryTime(timer.Whole) * 1000.0f;
				GpuPassTimes passes{};
				for (size_t i = 0; i < GpuPassCount; i++)
				{
					passes[i] = Device->getTimerQueryTime(timer.Passes[i]) * 1000.0f;
					Device->resetTimerQuery(timer.Passes[i]);
				}
				GpuPassMs = passes;
				Device->resetTimerQuery(timer.Whole);
				timer.Pending = false;
			}
		}

		GpuTimer* NextGpuTimer()
		{
			for (GpuTimer& timer : GpuTimers)
			{
				if (timer.Pending)
					continue;
				if (!timer.Whole)
				{
					timer.Whole = Device->createTimerQuery();
					for (nvrhi::TimerQueryHandle& pass : timer.Passes)
						pass = Device->createTimerQuery();
				}
				if (!timer.Whole || std::any_of(timer.Passes.begin(), timer.Passes.end(), [](const auto& pass) { return !pass; }))
					return nullptr;
				timer.Pending = true;
				return &timer;
			}
			return nullptr; // every query still in flight: this frame goes unmeasured
		}

		nvrhi::ShaderHandle PrepassCutoutPS, ForwardCutoutPS, ShadowCutoutVS, ShadowCutoutPS; // alpha-tested materials
		nvrhi::ShaderHandle ContactShadowPS;
		nvrhi::ShaderHandle MeshVS, PrepassPS, ForwardPS, ShadowVS, FullscreenVS, SkyVS, SkyPS, SSAOPS, SSAOBlurPS, BloomDownPS, BloomUpPS,
			TonemapPS, EdgeSmoothPS, TemporalResolvePS, UpscaleDepthPS, BlitPS, SmokePS, Overlay2DVS, Overlay3DVS, OverlayPS, FlameVS, FlamePS, FogMaskPS;
		nvrhi::ShaderHandle EquirectCS, DownsampleCS, IrradianceCS, PrefilterCS, BRDFCS, SkinningCS, FogScatterCS, FogIntegrateCS;

		nvrhi::BindingLayoutHandle CutoutLayout; // an alpha-tested shadow caster's albedo (Shadow.hlsl, space 1)
		nvrhi::BindingLayoutHandle ViewLayout, MaterialLayout, ShadowLayout, PostLayout, IBLLayout, SkinningLayout, FogLayout, FogIntegrateLayout;
		nvrhi::InputLayoutHandle MeshInput, ShadowInput, ShadowCutoutInput, OverlayInput;
		nvrhi::SamplerHandle LinearWrap, ShadowSampler, LinearClamp, PointClamp;

		nvrhi::BufferHandle ViewBuffer, LightBuffer, LightRoomBuffer, OverlayBuffer;
		size_t OverlayCapacity = 0;

		nvrhi::TextureHandle CascadeShadows, SpotShadows, PointShadows, EyeDepth;
		std::vector<nvrhi::FramebufferHandle> CascadeFramebuffers, SpotFramebuffers, PointFramebuffers, EyeFramebuffers;
		// The lamps' still shadow layers, slice for slice beside SpotShadows and PointShadows (ShadowRefresh).
		nvrhi::TextureHandle SpotStillShadows, PointStillShadows;
		std::vector<nvrhi::FramebufferHandle> SpotStillFramebuffers, PointStillFramebuffers;
		// This frame's instances: the lit passes' (DrawConstants, ViewBindings' g_Instances) and the shadow maps' (world
		// rows, Shadow.hlsl), uploaded once each before their passes. The buffers grow as scenes need.
		nvrhi::BufferHandle InstanceBuffer, ShadowInstanceBuffer;
		size_t InstanceCapacity = 0, ShadowInstanceCapacity = 0;
		std::vector<GPU::DrawConstants> Instances;
		std::vector<GPU::ShadowInstance> ShadowInstances;
		std::unordered_map<BatchKey, size_t, BatchKeyHash> BatchIndex; // scratch for GroupDraws

		void ReserveInstances(size_t instances, size_t shadowInstances);
		// Groups draws into batches in the order each batch's first draw comes (front to back stays roughly so);
		// `group` false keeps every draw its own batch, in order (translucent meshes, sorted back to front).
		std::vector<std::vector<const DrawItem*>> GroupDraws(const std::vector<const DrawItem*>& items, bool group, bool withMaterial);
		std::vector<MeshBatch> BatchMeshes(const std::vector<const DrawItem*>& items, bool group);
		std::vector<MeshBatch> BatchShadowCasters(const std::vector<const DrawItem*>& items);
		bool Instancing = true; // SceneRendererSettings::Instancing this frame

		// Light culling (LightClusters.h): this frame's cluster grid and lists, in buffers that grow as views need.
		LightClusterGrid ClusterGrid;
		LightClusters Clusters;
		nvrhi::BufferHandle ClusterCellBuffer, ClusterLightBuffer, RoomBuffer, DecalBuffer;
		// The rooms' bounce light (Scene/BounceLight.h): every grid in one 3D texture, uploaded when one changes.
		nvrhi::TextureHandle BounceProbes;
		std::vector<std::shared_ptr<const BounceGrid>> BounceGrids; // what it holds, in the rooms' order
		std::vector<uint64_t> BounceTexels;                         // RGBA16F
		glm::uvec3 BounceSize{ 0 };
		bool BounceDirty = true;
		size_t ClusterCellCapacity = 0, ClusterLightCapacity = 0, RoomCapacity = 0;
		std::vector<GPU::Room> Rooms; // the rooms dimming the sky's light this frame, smallest first (RoomUtils.h)
		std::vector<GPU::Decal> Decals; // the decals this frame (DecalUtils.h)
		void UploadClusters(nvrhi::ICommandList* commandList);

		ShadowMotion Motion;
		const Scene* MotionScene = nullptr;
		bool StillLayers = true; // SceneRendererSettings::ShadowStillLayers this frame
		std::optional<LodThresholds> Lods; // SceneRendererSettings::LevelsOfDetail this frame (none: every model at LOD0)
		// Each model's lighter levels (LOD1, LOD2; null where it has no such file), looked up once by its full mesh.
		std::unordered_map<const MeshData*, std::array<std::shared_ptr<const MeshData>, 2>> MeshLevels;
		nvrhi::BindingSetHandle ShadowSet;

		nvrhi::TextureHandle Depth, Normals, AO, AOTemp, HDR, Bloom, FogMask, FogMaskTemp;
		nvrhi::TextureHandle ContactShadow; // ContactShadow.hlsl: each pixel's contact shadow and its lamp
		nvrhi::FramebufferHandle ContactShadowFramebuffer;
		nvrhi::GraphicsPipelineHandle ContactShadowPipeline;
		uint32_t BloomMips = 1;
		nvrhi::TextureHandle Graded; // the tone-mapped picture before edge smoothing (SceneRendererSettings::EdgeSmoothing)
		nvrhi::FramebufferHandle GradedFramebuffer;
		// Temporal anti-aliasing (TemporalAA.h): each mesh's screen motion since the last frame (from the prepass), and the
		// resolved picture of the frames before, in two textures used in turn (one read, the other written).
		nvrhi::TextureHandle MotionVectors;
		nvrhi::TextureHandle Resolved; // this frame's resolved picture, with the fire drawn over it (not kept in the history)
		nvrhi::FramebufferHandle ResolvedFramebuffer; // Resolved with the depth, for the fire
		nvrhi::TextureHandle OutputDepth; // the depth at the picture's size (Depth itself unless the scene is drawn smaller)
		nvrhi::FramebufferHandle OutputDepthOnlyFramebuffer; // null unless the scene is drawn smaller
		std::array<nvrhi::TextureHandle, 2> History;
		std::array<nvrhi::FramebufferHandle, 2> HistoryFramebuffers;
		uint32_t HistoryIndex = 0;
		bool HistoryValid = false;
		const Scene* HistoryScene = nullptr;
		uint64_t JitterIndex = 0;
		glm::mat4 PrevViewProjNoJitter{ 1.0f };
		glm::vec3 PrevCameraPosition{ 0.0f };
		nvrhi::GraphicsPipelineHandle TemporalResolvePipeline, UpscaleDepthPipeline;
		// Each entity's world matrix in the frame it was last drawn (by UUID): a mesh's motion vectors.
		struct PreviousWorld
		{
			glm::mat4 World{ 1.0f };
			uint64_t Frame = 0;
		};
		std::unordered_map<uint64_t, PreviousWorld> PreviousWorlds;
		const Scene* PreviousWorldScene = nullptr;
		glm::mat4 TakePreviousWorld(uint64_t id, const glm::mat4& world)
		{
			PreviousWorld& entry = PreviousWorlds[id];
			const glm::mat4 previous = entry.Frame + 1 == FrameIndex ? entry.World : world;
			entry = { world, FrameIndex };
			return previous;
		}
		nvrhi::FramebufferHandle PrepassFramebuffer, ForwardFramebuffer, HDRFramebuffer, AOFramebuffer, AOTempFramebuffer, OutputFramebuffer,
			OutputDepthFramebuffer, FogMaskFramebuffer, FogMaskTempFramebuffer;
		std::vector<nvrhi::FramebufferHandle> BloomFramebuffers;

		nvrhi::GraphicsPipelineHandle ShadowCutoutPipeline, PrepassCutoutPipeline, ForwardCutoutPipeline; // alpha-tested, both sides
		nvrhi::GraphicsPipelineHandle PrepassTwoSidedPipeline, ForwardTwoSidedPipeline; // double-sided, nothing cut
		nvrhi::GraphicsPipelineHandle ShadowPipeline, PrepassPipeline, ForwardPipeline, TranslucentPipeline, SkyPipeline, SSAOPipeline,
			SSAOBlurPipeline, BloomDownPipeline, BloomUpPipeline, TonemapPipeline, EdgeSmoothPipeline, SmokePipeline, Overlay2DPipeline, Overlay3DPipeline, OverlayWorldPipeline, FlamePipeline, FogMaskPipeline;
		std::map<nvrhi::Format, nvrhi::GraphicsPipelineHandle> BlitPipelines;
		nvrhi::ComputePipelineHandle EquirectPipeline, DownsamplePipeline, IrradiancePipeline, PrefilterPipeline, BRDFPipeline, SkinningPipeline,
			FogScatterPipeline, FogIntegratePipeline;

		// Volumetric fog: two froxel volumes (this frame's and last frame's, swapped), the integrated one the
		// mesh and sky shaders read, and the fog boxes. History is used only for the next frame of the same scene.
		nvrhi::TextureHandle FogScatter[2], FogIntegrated;
		nvrhi::BufferHandle FogVolumeBuffer;
		nvrhi::BindingSetHandle FogScatterSets[2], FogIntegrateSets[2];
		uint32_t FogCurrent = 0;
		bool FogHistoryValid = false;
		const Scene* FogScene = nullptr;
		float FogTime = 0.0f;
		glm::mat4 PrevViewProj{ 1.0f };

		nvrhi::TextureHandle BRDFLut, EnvironmentCube, IrradianceCube, PrefilteredCube, DummyUAVArray, DummyUAV2D;
		std::string EnvironmentPath;
		uint64_t EnvironmentGeneration = 0;
		bool HasEnvironment = false;

		// The view set of the lit passes; of the prepass (no prepass target: it writes it); of the contact shadow pass (no
		// contact shadows: it writes them).
		nvrhi::BindingSetHandle ViewSet, PrepassViewSet, ContactViewSet;
		bool ViewSetDirty = true;
		std::map<std::array<nvrhi::ITexture*, 4>, nvrhi::BindingSetHandle> MaterialSets;
		std::unordered_map<nvrhi::ITexture*, nvrhi::BindingSetHandle> CutoutSets; // by albedo texture
		nvrhi::IBindingSet* GetCutoutSet(nvrhi::ITexture* albedo);
		using SampledTextureKey = std::tuple<nvrhi::ITexture*, int, int>;
		std::map<std::tuple<SampledTextureKey, SampledTextureKey, SampledTextureKey, SampledTextureKey>, nvrhi::BindingSetHandle> PostSets;
		uint64_t AssetGeneration = 0;

		std::vector<DrawItem> Draws;
		std::map<std::pair<const Scene*, entt::entity>, SkinInstance> SkinInstances;
		std::vector<SkinJob> SkinJobs;
		uint64_t FrameIndex = 0;
		std::vector<GPU::Light> Lights;
		std::vector<uint64_t> LightIds; // the UUID of each of Lights (0 for directional lights)
		std::vector<GPU::LightRoom> LightRooms; // the room of each of Lights (none for directional lights)
		uint32_t LeftOutLamps = 0; // lamps in view with CastShadows that found no shadow map (left out)
		uint32_t ShadowMaps = 0;   // lamps with a shadow map this frame
		// Shadow maps kept between frames (ShadowSlots.h), per scene: a lamp's map is drawn again only when the lamp or
		// a shadow caster in its reach changed, at most MaxShadowRefreshes a frame for what moved (new maps always).
		std::vector<ShadowCacheSlot> PointShadowCache, SpotShadowCache;
		std::vector<uint8_t> PointMovers, SpotMovers; // per map slice (a cube's face): ShadowView::HasMovers
		const Scene* ShadowCacheScene = nullptr;
		uint64_t ShadowCacheAssets = 0;
		// A draw's world-space bounds: its mesh part's box through its world matrix.
		static std::pair<glm::vec3, glm::vec3> WorldBounds(const DrawItem& draw)
		{
			glm::vec3 lo(std::numeric_limits<float>::max()), hi(std::numeric_limits<float>::lowest());
			for (int corner = 0; corner < 8; corner++)
			{
				const glm::vec3 local((corner & 1) ? draw.Bounds.Max.x : draw.Bounds.Min.x, (corner & 2) ? draw.Bounds.Max.y : draw.Bounds.Min.y,
					(corner & 4) ? draw.Bounds.Max.z : draw.Bounds.Min.z);
				const glm::vec3 world = glm::vec3(draw.World * glm::vec4(local, 1.0f));
				lo = glm::min(lo, world);
				hi = glm::max(hi, world);
			}
			return { lo, hi };
		}
		std::vector<std::pair<glm::vec3, glm::vec3>> DrawBounds; // world-space bounds of Draws, for the caches
		GPU::ViewConstants View{};
		Timer Clock; // animates effects in the editor, where scene time stands still

		void CreateShadersAndLayouts();
		void CreatePipelines();
		void CreateShadowMaps(const SceneRendererSettings& settings);
		// The still and the moving shadow casters in a lamp's reach, hashed (ShadowContent without its pose).
		std::pair<uint64_t, uint64_t> ShadowCasters(const glm::vec3& position, float range) const;
		void CreateTargets(uint32_t width, uint32_t height, uint32_t renderWidth, uint32_t renderHeight, nvrhi::TextureHandle& output);
		void CreateBRDFLut();
		void CreateFogVolumes(const SceneRendererSettings& settings);

		nvrhi::IBindingSet* GetMaterialSet(nvrhi::ITexture* albedo, nvrhi::ITexture* normal, nvrhi::ITexture* metallicRoughness, nvrhi::ITexture* emissive);
		nvrhi::IBindingSet* GetPostSet(SampledTexture t0 = {}, SampledTexture t1 = {}, SampledTexture t2 = {}, SampledTexture t3 = {});
		enum class ViewSetKind { Lit, Prepass, Contact };
		void PlaceBounceProbes(std::vector<std::shared_ptr<const BounceGrid>> grids);
		nvrhi::IBindingSet* GetViewSet(ViewSetKind kind = ViewSetKind::Lit);
		void UpdateEnvironment(const EnvironmentComponent* environment);
		void BuildIBL(const TextureData& equirect);

		void CollectDraws(Scene& scene, const RenderCamera& camera, SceneRendererStatistics& statistics);
		SkinInstance* GetSkinInstance(const Scene& scene, entt::entity entity, const std::shared_ptr<const MeshData>& mesh, const GpuMesh& gpuMesh,
			const std::vector<MeshShape>& shapes);
		void RunSkinning();
		void CollectLights(Scene& scene, const RenderCamera& camera, const SceneRendererSettings& settings, std::vector<ShadowView>& shadowViews);
		void ComputeCascades(const RenderCamera& camera, const glm::vec3& lightDirection, const SceneRendererSettings& settings);

		void DrawFullscreen(nvrhi::IGraphicsPipeline* pipeline, nvrhi::IFramebuffer* framebuffer, nvrhi::IBindingSet* set,
			const GPU::PostConstants& constants, uint32_t width, uint32_t height);
	};

	// ------------------------------------------------------------------------------------------
	// Setup
	// ------------------------------------------------------------------------------------------

	void SceneRenderer::Impl::CreateShadersAndLayouts()
	{
		using ST = nvrhi::ShaderType;
		MeshVS = LoadShader(Device, "MeshVS", ST::Vertex);
		PrepassPS = LoadShader(Device, "MeshPrepassPS", ST::Pixel);
		ForwardPS = LoadShader(Device, "MeshForwardPS", ST::Pixel);
		ShadowVS = LoadShader(Device, "ShadowVS", ST::Vertex);
		PrepassCutoutPS = LoadShader(Device, "MeshPrepassCutoutPS", ST::Pixel);
		ForwardCutoutPS = LoadShader(Device, "MeshForwardCutoutPS", ST::Pixel);
		ShadowCutoutVS = LoadShader(Device, "ShadowCutoutVS", ST::Vertex);
		ShadowCutoutPS = LoadShader(Device, "ShadowCutoutPS", ST::Pixel);
		FullscreenVS = LoadShader(Device, "FullscreenVS", ST::Vertex);
		SkyVS = LoadShader(Device, "SkyVS", ST::Vertex);
		SkyPS = LoadShader(Device, "SkyPS", ST::Pixel);
		SSAOPS = LoadShader(Device, "SSAOPS", ST::Pixel);
		ContactShadowPS = LoadShader(Device, "ContactShadowPS", ST::Pixel);
		SSAOBlurPS = LoadShader(Device, "SSAOBlurPS", ST::Pixel);
		BloomDownPS = LoadShader(Device, "BloomDownsamplePS", ST::Pixel);
		BloomUpPS = LoadShader(Device, "BloomUpsamplePS", ST::Pixel);
		TonemapPS = LoadShader(Device, "TonemapPS", ST::Pixel);
		BlitPS = LoadShader(Device, "BlitPS", ST::Pixel);
		EdgeSmoothPS = LoadShader(Device, "EdgeSmoothPS", ST::Pixel);
		TemporalResolvePS = LoadShader(Device, "TemporalResolvePS", ST::Pixel);
		UpscaleDepthPS = LoadShader(Device, "UpscaleDepthPS", ST::Pixel);
		SmokePS = LoadShader(Device, "SmokePS", ST::Pixel);
		FlameVS = LoadShader(Device, "FlameVS", ST::Vertex);
		FlamePS = LoadShader(Device, "FlamePS", ST::Pixel);
		Overlay2DVS = LoadShader(Device, "Overlay2DVS", ST::Vertex);
		Overlay3DVS = LoadShader(Device, "Overlay3DVS", ST::Vertex);
		OverlayPS = LoadShader(Device, "OverlayPS", ST::Pixel);
		FogMaskPS = LoadShader(Device, "FogMaskPS", ST::Pixel);
		EquirectCS = LoadShader(Device, "EquirectToCubeCS", ST::Compute);
		DownsampleCS = LoadShader(Device, "CubeDownsampleCS", ST::Compute);
		IrradianceCS = LoadShader(Device, "IrradianceCS", ST::Compute);
		PrefilterCS = LoadShader(Device, "PrefilterCS", ST::Compute);
		BRDFCS = LoadShader(Device, "BRDFLutCS", ST::Compute);
		SkinningCS = LoadShader(Device, "SkinningCS", ST::Compute);
		FogScatterCS = LoadShader(Device, "FogScatterCS", ST::Compute);
		FogIntegrateCS = LoadShader(Device, "FogIntegrateCS", ST::Compute);

		{
			nvrhi::BindingLayoutDesc desc;
			desc.registerSpaceIsDescriptorSet = true; // HLSL space N = Vulkan descriptor set N
			desc.visibility = ST::All;
			desc.registerSpace = 0;
			desc.bindings = { nvrhi::BindingLayoutItem::VolatileConstantBuffer(0), nvrhi::BindingLayoutItem::StructuredBuffer_SRV(0),
				nvrhi::BindingLayoutItem::Texture_SRV(1), nvrhi::BindingLayoutItem::Texture_SRV(2), nvrhi::BindingLayoutItem::Texture_SRV(3),
				nvrhi::BindingLayoutItem::Texture_SRV(4), nvrhi::BindingLayoutItem::Texture_SRV(5), nvrhi::BindingLayoutItem::Texture_SRV(6),
				nvrhi::BindingLayoutItem::Texture_SRV(7), nvrhi::BindingLayoutItem::Texture_SRV(8), nvrhi::BindingLayoutItem::StructuredBuffer_SRV(9),
				nvrhi::BindingLayoutItem::StructuredBuffer_SRV(10), nvrhi::BindingLayoutItem::StructuredBuffer_SRV(11),
				nvrhi::BindingLayoutItem::StructuredBuffer_SRV(12), nvrhi::BindingLayoutItem::StructuredBuffer_SRV(13),
				nvrhi::BindingLayoutItem::StructuredBuffer_SRV(14), nvrhi::BindingLayoutItem::Texture_SRV(15),
				nvrhi::BindingLayoutItem::Texture_SRV(16), nvrhi::BindingLayoutItem::Texture_SRV(17),
				nvrhi::BindingLayoutItem::Sampler(0),
				nvrhi::BindingLayoutItem::Sampler(1), nvrhi::BindingLayoutItem::Sampler(2), nvrhi::BindingLayoutItem::Sampler(3) };
			ViewLayout = Device->createBindingLayout(desc);
		}
		{
			// Fog.hlsl's own resources (space 1, next to the view set).
			nvrhi::BindingLayoutDesc desc;
			desc.registerSpaceIsDescriptorSet = true;
			desc.visibility = ST::Compute;
			desc.registerSpace = 1;
			desc.bindings = { nvrhi::BindingLayoutItem::PushConstants(0, sizeof(GPU::PostConstants)), nvrhi::BindingLayoutItem::Texture_SRV(0),
				nvrhi::BindingLayoutItem::StructuredBuffer_SRV(1), nvrhi::BindingLayoutItem::Texture_UAV(0) };
			FogLayout = Device->createBindingLayout(desc);
		}
		{
			// FogIntegrate.hlsl: no view set (that reads its output).
			nvrhi::BindingLayoutDesc desc;
			desc.registerSpaceIsDescriptorSet = true;
			desc.visibility = ST::Compute;
			desc.bindings = { nvrhi::BindingLayoutItem::PushConstants(0, sizeof(GPU::PostConstants)), nvrhi::BindingLayoutItem::Texture_SRV(0),
				nvrhi::BindingLayoutItem::Texture_UAV(0) };
			FogIntegrateLayout = Device->createBindingLayout(desc);
		}
		{
			nvrhi::BindingLayoutDesc desc;
			desc.registerSpaceIsDescriptorSet = true; // HLSL space N = Vulkan descriptor set N
			desc.visibility = ST::All;
			desc.registerSpace = 1;
			desc.bindings = { nvrhi::BindingLayoutItem::PushConstants(0, sizeof(GPU::InstanceConstants)), nvrhi::BindingLayoutItem::Texture_SRV(0),
				nvrhi::BindingLayoutItem::Texture_SRV(1), nvrhi::BindingLayoutItem::Texture_SRV(2), nvrhi::BindingLayoutItem::Texture_SRV(3) };
			MaterialLayout = Device->createBindingLayout(desc);
		}
		{
			nvrhi::BindingLayoutDesc desc;
			desc.registerSpaceIsDescriptorSet = true; // HLSL space N = Vulkan descriptor set N
			desc.visibility = ST::Vertex;
			desc.bindings = { nvrhi::BindingLayoutItem::PushConstants(0, sizeof(GPU::ShadowConstants)), nvrhi::BindingLayoutItem::StructuredBuffer_SRV(0) };
			ShadowLayout = Device->createBindingLayout(desc); // its set comes with the instance buffer (ReserveInstances)
		}
		{
			nvrhi::BindingLayoutDesc desc;
			desc.registerSpaceIsDescriptorSet = true; // HLSL space N = Vulkan descriptor set N
			desc.visibility = ST::Pixel;
			desc.registerSpace = 1;
			desc.bindings = { nvrhi::BindingLayoutItem::Texture_SRV(0), nvrhi::BindingLayoutItem::Sampler(0) };
			CutoutLayout = Device->createBindingLayout(desc);
		}
		{
			nvrhi::BindingLayoutDesc desc;
			desc.registerSpaceIsDescriptorSet = true; // HLSL space N = Vulkan descriptor set N
			desc.visibility = ST::All;
			desc.bindings = { nvrhi::BindingLayoutItem::VolatileConstantBuffer(0), nvrhi::BindingLayoutItem::PushConstants(1, sizeof(GPU::PostConstants)),
				nvrhi::BindingLayoutItem::Texture_SRV(0), nvrhi::BindingLayoutItem::Texture_SRV(1), nvrhi::BindingLayoutItem::Texture_SRV(2),
				nvrhi::BindingLayoutItem::Texture_SRV(3), nvrhi::BindingLayoutItem::Sampler(0), nvrhi::BindingLayoutItem::Sampler(1) };
			PostLayout = Device->createBindingLayout(desc);
		}
		{
			nvrhi::BindingLayoutDesc desc;
			desc.registerSpaceIsDescriptorSet = true; // HLSL space N = Vulkan descriptor set N
			desc.visibility = ST::Compute;
			desc.bindings = { nvrhi::BindingLayoutItem::PushConstants(0, sizeof(GPU::IBLConstants)), nvrhi::BindingLayoutItem::Texture_SRV(0),
				nvrhi::BindingLayoutItem::Texture_SRV(1), nvrhi::BindingLayoutItem::Texture_SRV(2), nvrhi::BindingLayoutItem::Texture_UAV(0),
				nvrhi::BindingLayoutItem::Texture_UAV(1), nvrhi::BindingLayoutItem::Sampler(0) };
			IBLLayout = Device->createBindingLayout(desc);
		}
		{
			nvrhi::BindingLayoutDesc desc;
			desc.registerSpaceIsDescriptorSet = true; // HLSL space N = Vulkan descriptor set N
			desc.visibility = ST::Compute;
			desc.bindings = { nvrhi::BindingLayoutItem::PushConstants(0, sizeof(GPU::SkinningConstants)),
				nvrhi::BindingLayoutItem::StructuredBuffer_SRV(0), nvrhi::BindingLayoutItem::StructuredBuffer_SRV(1),
				nvrhi::BindingLayoutItem::StructuredBuffer_SRV(2), nvrhi::BindingLayoutItem::StructuredBuffer_UAV(0) };
			SkinningLayout = Device->createBindingLayout(desc);
		}

		const nvrhi::VertexAttributeDesc meshAttributes[] = {
			nvrhi::VertexAttributeDesc().setName("POSITION").setFormat(nvrhi::Format::RGB32_FLOAT).setOffset(offsetof(Vertex, Position)).setElementStride(sizeof(Vertex)),
			nvrhi::VertexAttributeDesc().setName("NORMAL").setFormat(nvrhi::Format::RGB32_FLOAT).setOffset(offsetof(Vertex, Normal)).setElementStride(sizeof(Vertex)),
			nvrhi::VertexAttributeDesc().setName("TANGENT").setFormat(nvrhi::Format::RGBA32_FLOAT).setOffset(offsetof(Vertex, Tangent)).setElementStride(sizeof(Vertex)),
			nvrhi::VertexAttributeDesc().setName("TEXCOORD").setFormat(nvrhi::Format::RG32_FLOAT).setOffset(offsetof(Vertex, TexCoord)).setElementStride(sizeof(Vertex)),
		};
		MeshInput = Device->createInputLayout(meshAttributes, 4, MeshVS);
		ShadowInput = Device->createInputLayout(meshAttributes, 1, ShadowVS);
		const nvrhi::VertexAttributeDesc cutoutAttributes[] = { meshAttributes[0], meshAttributes[3] };
		ShadowCutoutInput = Device->createInputLayout(cutoutAttributes, 2, ShadowCutoutVS);

		const nvrhi::VertexAttributeDesc overlayAttributes[] = {
			nvrhi::VertexAttributeDesc().setName("POSITION").setFormat(nvrhi::Format::RGB32_FLOAT).setOffset(offsetof(GPU::OverlayVertex, Position)).setElementStride(sizeof(GPU::OverlayVertex)),
			nvrhi::VertexAttributeDesc().setName("COLOR").setFormat(nvrhi::Format::RGBA32_FLOAT).setOffset(offsetof(GPU::OverlayVertex, Color)).setElementStride(sizeof(GPU::OverlayVertex)),
			nvrhi::VertexAttributeDesc().setName("TEXCOORD").setFormat(nvrhi::Format::RG32_FLOAT).setOffset(offsetof(GPU::OverlayVertex, TexCoord)).setElementStride(sizeof(GPU::OverlayVertex)),
		};
		OverlayInput = Device->createInputLayout(overlayAttributes, 3, Overlay2DVS);

		LinearWrap = Device->createSampler(nvrhi::SamplerDesc().setAllAddressModes(nvrhi::SamplerAddressMode::Wrap).setMaxAnisotropy(8.0f));
		ShadowSampler = Device->createSampler(nvrhi::SamplerDesc()
				.setAllAddressModes(nvrhi::SamplerAddressMode::Clamp)
				.setReductionType(nvrhi::SamplerReductionType::Comparison));
		LinearClamp = Device->createSampler(nvrhi::SamplerDesc().setAllAddressModes(nvrhi::SamplerAddressMode::Clamp));
		PointClamp = Device->createSampler(nvrhi::SamplerDesc().setAllAddressModes(nvrhi::SamplerAddressMode::Clamp).setAllFilters(false));

		ViewBuffer = Device->createBuffer(nvrhi::BufferDesc()
				.setByteSize(sizeof(GPU::ViewConstants))
				.setIsConstantBuffer(true)
				.setIsVolatile(true)
				.setMaxVersions(64)
				.setDebugName("ViewConstants"));
		LightBuffer = Device->createBuffer(nvrhi::BufferDesc()
				.setByteSize(sizeof(GPU::Light) * GPU::MaxLights)
				.setStructStride(sizeof(GPU::Light))
				.setInitialState(nvrhi::ResourceStates::ShaderResource)
				.setKeepInitialState(true)
				.setDebugName("Lights"));
		LightRoomBuffer = Device->createBuffer(nvrhi::BufferDesc()
				.setByteSize(sizeof(GPU::LightRoom) * GPU::MaxLights)
				.setStructStride(sizeof(GPU::LightRoom))
				.setInitialState(nvrhi::ResourceStates::ShaderResource)
				.setKeepInitialState(true)
				.setDebugName("LightRooms"));
		ReserveInstances(4096, 16384);
		UploadClusters(nullptr);
	}

	void SceneRenderer::Impl::UploadClusters(nvrhi::ICommandList* commandList)
	{
		auto grow = [](size_t capacity, size_t needed) {
			while (capacity < needed)
				capacity = std::max<size_t>(capacity * 2, 4096);
			return capacity;
		};
		const size_t cells = std::max<size_t>(Clusters.Cells.size(), 1);
		const size_t lights = std::max<size_t>(Clusters.Indices.size(), 1);
		const size_t rooms = std::max<size_t>(Rooms.size(), 1);
		if (!RoomBuffer || rooms > RoomCapacity)
		{
			RoomCapacity = std::max<size_t>(RoomCapacity * 2, std::max<size_t>(rooms, 64));
			RoomBuffer = Device->createBuffer(nvrhi::BufferDesc()
					.setByteSize(sizeof(GPU::Room) * RoomCapacity)
					.setStructStride(sizeof(GPU::Room))
					.setInitialState(nvrhi::ResourceStates::ShaderResource)
					.setKeepInitialState(true)
					.setDebugName("Rooms"));
			ViewSetDirty = true;
		}
		if (!BounceProbes || BounceProbes->getDesc().width != BounceSize.x || BounceProbes->getDesc().height != BounceSize.y ||
			BounceProbes->getDesc().depth != BounceSize.z)
		{
			BounceSize = glm::max(BounceSize, glm::uvec3(1));
			BounceTexels.resize(static_cast<size_t>(BounceSize.x) * BounceSize.y * BounceSize.z, 0);
			nvrhi::TextureDesc desc;
			desc.width = BounceSize.x;
			desc.height = BounceSize.y;
			desc.depth = BounceSize.z;
			desc.dimension = nvrhi::TextureDimension::Texture3D;
			desc.format = nvrhi::Format::RGBA16_FLOAT;
			desc.debugName = "BounceProbes";
			desc.initialState = nvrhi::ResourceStates::ShaderResource;
			desc.keepInitialState = true;
			BounceProbes = Device->createTexture(desc);
			BounceDirty = true;
			ViewSetDirty = true;
		}
		if (commandList && BounceDirty)
		{
			const size_t rowPitch = BounceSize.x * sizeof(uint64_t);
			commandList->writeTexture(BounceProbes, 0, 0, BounceTexels.data(), rowPitch, rowPitch * BounceSize.y);
			BounceDirty = false;
		}
		if (!DecalBuffer)
		{
			DecalBuffer = Device->createBuffer(nvrhi::BufferDesc()
					.setByteSize(sizeof(GPU::Decal) * MaxDecals)
					.setStructStride(sizeof(GPU::Decal))
					.setInitialState(nvrhi::ResourceStates::ShaderResource)
					.setKeepInitialState(true)
					.setDebugName("Decals"));
			ViewSetDirty = true;
		}
		if (!ClusterCellBuffer || cells > ClusterCellCapacity)
		{
			ClusterCellCapacity = grow(ClusterCellCapacity, cells);
			ClusterCellBuffer = Device->createBuffer(nvrhi::BufferDesc()
					.setByteSize(sizeof(glm::uvec4) * ClusterCellCapacity)
					.setStructStride(sizeof(glm::uvec4))
					.setInitialState(nvrhi::ResourceStates::ShaderResource)
					.setKeepInitialState(true)
					.setDebugName("LightClusterCells"));
			ViewSetDirty = true;
		}
		if (!ClusterLightBuffer || lights > ClusterLightCapacity)
		{
			ClusterLightCapacity = grow(ClusterLightCapacity, lights);
			ClusterLightBuffer = Device->createBuffer(nvrhi::BufferDesc()
					.setByteSize(sizeof(uint32_t) * ClusterLightCapacity)
					.setStructStride(sizeof(uint32_t))
					.setInitialState(nvrhi::ResourceStates::ShaderResource)
					.setKeepInitialState(true)
					.setDebugName("LightClusterLights"));
			ViewSetDirty = true;
		}
		if (commandList && !Clusters.Cells.empty())
			commandList->writeBuffer(ClusterCellBuffer, Clusters.Cells.data(), Clusters.Cells.size() * sizeof(glm::uvec4));
		if (commandList && !Rooms.empty())
			commandList->writeBuffer(RoomBuffer, Rooms.data(), Rooms.size() * sizeof(GPU::Room));
		if (commandList && !Decals.empty())
			commandList->writeBuffer(DecalBuffer, Decals.data(), Decals.size() * sizeof(GPU::Decal));
		if (commandList && !Clusters.Indices.empty())
			commandList->writeBuffer(ClusterLightBuffer, Clusters.Indices.data(), Clusters.Indices.size() * sizeof(uint32_t));
	}

	void SceneRenderer::Impl::PlaceBounceProbes(std::vector<std::shared_ptr<const BounceGrid>> grids)
	{
		// The grids stand one behind another along Z, in as many columns along X as they need (a 3D texture reaches 2048).
		constexpr uint32_t MaxDepth = 1024;
		glm::uvec3 size(1);
		uint32_t column = 0, columnWidth = 0, depth = 0;
		for (size_t i = 0; i < grids.size(); i++)
		{
			if (!grids[i])
				continue;
			const glm::uvec3 count(grids[i]->Count);
			if (depth + count.z > MaxDepth)
			{
				column += columnWidth;
				columnWidth = 0;
				depth = 0;
			}
			Rooms[i].ProbeCount = glm::vec4(glm::vec3(count), 1.0f);
			Rooms[i].ProbeOffset = glm::vec4(static_cast<float>(column), 0.0f, static_cast<float>(depth), 0.0f);
			depth += count.z;
			columnWidth = std::max(columnWidth, count.x);
			size = glm::max(size, glm::uvec3(column + count.x, count.y * 6, depth));
		}
		if (grids == BounceGrids && size == BounceSize)
			return;
		BounceGrids = std::move(grids); // holding them keeps a changed grid from reusing the old one's address
		BounceSize = size;
		BounceTexels.assign(static_cast<size_t>(size.x) * size.y * size.z, 0);
		for (size_t i = 0; i < BounceGrids.size(); i++)
		{
			if (!BounceGrids[i])
				continue;
			const BounceGrid& grid = *BounceGrids[i];
			const glm::uvec3 offset(Rooms[i].ProbeOffset);
			for (int z = 0; z < grid.Count.z; z++)
				for (int y = 0; y < grid.Count.y; y++)
					for (int x = 0; x < grid.Count.x; x++)
						for (int face = 0; face < 6; face++)
						{
							const glm::uvec3 at = offset + glm::uvec3(x, face * grid.Count.y + y, z);
							BounceTexels[(static_cast<size_t>(at.z) * size.y + at.y) * size.x + at.x] =
								glm::packHalf4x16(glm::vec4(grid.Probes[grid.Index(x, y, z)][static_cast<size_t>(face)], 1.0f));
						}
		}
		BounceDirty = true;
	}

	void SceneRenderer::Impl::ReserveInstances(size_t instances, size_t shadowInstances)
	{
		auto grow = [](size_t capacity, size_t needed) {
			while (capacity < needed)
				capacity = std::max<size_t>(capacity * 2, 1024);
			return capacity;
		};
		if (!InstanceBuffer || instances > InstanceCapacity)
		{
			InstanceCapacity = grow(InstanceCapacity, instances);
			InstanceBuffer = Device->createBuffer(nvrhi::BufferDesc()
					.setByteSize(sizeof(GPU::DrawConstants) * InstanceCapacity)
					.setStructStride(sizeof(GPU::DrawConstants))
					.setInitialState(nvrhi::ResourceStates::ShaderResource)
					.setKeepInitialState(true)
					.setDebugName("Instances"));
			ViewSetDirty = true;
		}
		if (!ShadowInstanceBuffer || shadowInstances > ShadowInstanceCapacity)
		{
			ShadowInstanceCapacity = grow(ShadowInstanceCapacity, shadowInstances);
			ShadowInstanceBuffer = Device->createBuffer(nvrhi::BufferDesc()
					.setByteSize(sizeof(GPU::ShadowInstance) * ShadowInstanceCapacity)
					.setStructStride(sizeof(GPU::ShadowInstance))
					.setInitialState(nvrhi::ResourceStates::ShaderResource)
					.setKeepInitialState(true)
					.setDebugName("ShadowInstances"));
			ShadowSet = Device->createBindingSet(nvrhi::BindingSetDesc()
					.addItem(nvrhi::BindingSetItem::PushConstants(0, sizeof(GPU::ShadowConstants)))
					.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(0, ShadowInstanceBuffer)),
				ShadowLayout);
		}
	}

	std::vector<std::vector<const DrawItem*>> SceneRenderer::Impl::GroupDraws(const std::vector<const DrawItem*>& items,
		bool group, bool withMaterial)
	{
		std::vector<std::vector<const DrawItem*>> groups;
		if (!group)
		{
			groups.reserve(items.size());
			for (const DrawItem* draw : items)
				groups.push_back({ draw });
			return groups;
		}
		BatchIndex.clear();
		for (const DrawItem* draw : items)
		{
			// A cutout shadow caster reads its albedo: its copies share the textures too.
			const BatchKey key{ draw->Mesh, draw->VertexBuffer, withMaterial || draw->Cutout ? draw->MaterialSet : nullptr, draw->IndexOffset,
				draw->IndexCount, draw->Cutout, draw->TwoSided };
			auto [it, added] = BatchIndex.try_emplace(key, groups.size());
			if (added)
				groups.emplace_back();
			groups[it->second].push_back(draw);
		}
		return groups;
	}

	std::vector<MeshBatch> SceneRenderer::Impl::BatchMeshes(const std::vector<const DrawItem*>& items, bool group)
	{
		std::vector<MeshBatch> batches;
		for (const std::vector<const DrawItem*>& copies : GroupDraws(items, group && Instancing, true))
		{
			batches.push_back({ copies.front(), static_cast<uint32_t>(Instances.size()), static_cast<uint32_t>(copies.size()) });
			for (const DrawItem* draw : copies)
				Instances.push_back(draw->Constants);
		}
		return batches;
	}

	std::vector<MeshBatch> SceneRenderer::Impl::BatchShadowCasters(const std::vector<const DrawItem*>& items)
	{
		std::vector<MeshBatch> batches;
		for (const std::vector<const DrawItem*>& copies : GroupDraws(items, Instancing, false))
		{
			// A shadow needs no material: the opaque parts of one model (a body's clothes, hair, belt) that follow each other
			// in its index buffer are one draw.
			const DrawItem& next = *copies.front();
			if (Instancing && copies.size() == 1 && !next.Cutout && !batches.empty())
			{
				MeshBatch& last = batches.back();
				if (last.Count == 1 && !last.Draw->Cutout && last.Draw->Mesh == next.Mesh && last.Draw->VertexBuffer == next.VertexBuffer &&
					last.Draw->IndexOffset + last.IndexCount == next.IndexOffset && last.Draw->World == next.World)
				{
					last.IndexCount += next.IndexCount;
					continue;
				}
			}
			batches.push_back({ &next, static_cast<uint32_t>(ShadowInstances.size()), static_cast<uint32_t>(copies.size()), next.IndexCount });
			for (const DrawItem* draw : copies)
			{
				const GPU::DrawConstants& c = draw->Constants;
				ShadowInstances.push_back({ c.WorldRow0, c.WorldRow1, c.WorldRow2, glm::vec4(c.UVScale, c.UVOffset),
					glm::vec4(c.BaseColor.a, c.AlphaCutoff, (c.TextureFlags & GPU::HasAlbedo) ? 1.0f : 0.0f, 0.0f) });
			}
		}
		return batches;
	}

	void SceneRenderer::Impl::CreatePipelines()
	{
		using CF = nvrhi::ComparisonFunc;
		using Cull = nvrhi::RasterCullMode;

		auto graphics = [&](nvrhi::IShader* vs, nvrhi::IShader* ps, nvrhi::IInputLayout* input, std::initializer_list<nvrhi::IBindingLayout*> layouts,
							const nvrhi::RenderState& state, const nvrhi::FramebufferInfo& info,
							nvrhi::PrimitiveType primitive = nvrhi::PrimitiveType::TriangleList) {
			nvrhi::GraphicsPipelineDesc desc;
			desc.VS = vs;
			desc.PS = ps;
			desc.inputLayout = input;
			desc.primType = primitive;
			desc.renderState = state;
			for (nvrhi::IBindingLayout* layout : layouts)
				desc.bindingLayouts.push_back(layout);
			nvrhi::GraphicsPipelineHandle pipeline = Device->createGraphicsPipeline(desc, info);
			PN_CORE_VERIFY(pipeline, "Failed to create a graphics pipeline");
			return pipeline;
		};

		const auto depthOnly = nvrhi::FramebufferInfo().setDepthFormat(DepthFormat);
		const auto prepass = nvrhi::FramebufferInfo().addColorFormat(NormalFormat).addColorFormat(MotionFormat).setDepthFormat(DepthFormat);
		const auto hdrDepth = nvrhi::FramebufferInfo().addColorFormat(HDRFormat).setDepthFormat(DepthFormat);
		const auto hdr = nvrhi::FramebufferInfo().addColorFormat(HDRFormat);
		const auto ao = nvrhi::FramebufferInfo().addColorFormat(AOFormat);
		const auto output = nvrhi::FramebufferInfo().addColorFormat(OutputFormat);
		const auto outputDepth = nvrhi::FramebufferInfo().addColorFormat(OutputFormat).setDepthFormat(DepthFormat);

		nvrhi::RenderState shadowState = MakeRenderState(true, true, CF::LessOrEqual, Cull::None, false, false, false);
		shadowState.rasterState.depthBias = 2000;
		shadowState.rasterState.slopeScaledDepthBias = 2.0f;
		shadowState.rasterState.depthBiasClamp = 0.01f;
		ShadowPipeline = graphics(ShadowVS, nullptr, ShadowInput, { ShadowLayout }, shadowState, depthOnly);
		ShadowCutoutPipeline = graphics(ShadowCutoutVS, ShadowCutoutPS, ShadowCutoutInput, { ShadowLayout, CutoutLayout }, shadowState, depthOnly);
		PrepassCutoutPipeline = graphics(MeshVS, PrepassCutoutPS, MeshInput, { ViewLayout, MaterialLayout }, MakeRenderState(true, true, CF::Less, Cull::None),
			prepass);
		ForwardCutoutPipeline = graphics(MeshVS, ForwardCutoutPS, MeshInput, { ViewLayout, MaterialLayout },
			MakeRenderState(true, false, CF::LessOrEqual, Cull::None), hdrDepth);
		PrepassTwoSidedPipeline = graphics(MeshVS, PrepassPS, MeshInput, { ViewLayout, MaterialLayout }, MakeRenderState(true, true, CF::Less, Cull::None),
			prepass);
		ForwardTwoSidedPipeline = graphics(MeshVS, ForwardPS, MeshInput, { ViewLayout, MaterialLayout },
			MakeRenderState(true, false, CF::LessOrEqual, Cull::None), hdrDepth);

		PrepassPipeline = graphics(MeshVS, PrepassPS, MeshInput, { ViewLayout, MaterialLayout }, MakeRenderState(true, true, CF::Less, Cull::Back), prepass);
		ForwardPipeline = graphics(MeshVS, ForwardPS, MeshInput, { ViewLayout, MaterialLayout }, MakeRenderState(true, false, CF::LessOrEqual, Cull::Back), hdrDepth);
		TranslucentPipeline = graphics(MeshVS, ForwardPS, MeshInput, { ViewLayout, MaterialLayout },
			MakeRenderState(true, false, CF::LessOrEqual, Cull::None, true), hdrDepth);
		SkyPipeline = graphics(SkyVS, SkyPS, nullptr, { PostLayout }, MakeRenderState(true, false, CF::LessOrEqual, Cull::None), hdrDepth);

		const nvrhi::RenderState post = MakeRenderState(false, false, CF::Always, Cull::None);
		SSAOPipeline = graphics(FullscreenVS, SSAOPS, nullptr, { PostLayout }, post, ao);
		ContactShadowPipeline = graphics(FullscreenVS, ContactShadowPS, nullptr, { ViewLayout }, post,
			nvrhi::FramebufferInfo().addColorFormat(ContactShadowFormat));
		SSAOBlurPipeline = graphics(FullscreenVS, SSAOBlurPS, nullptr, { PostLayout }, post, ao);
		FogMaskPipeline = graphics(FullscreenVS, FogMaskPS, nullptr, { PostLayout }, post, ao);
		BloomDownPipeline = graphics(FullscreenVS, BloomDownPS, nullptr, { PostLayout }, post, hdr);
		BloomUpPipeline = graphics(FullscreenVS, BloomUpPS, nullptr, { PostLayout }, MakeRenderState(false, false, CF::Always, Cull::None, false, true), hdr);
		TonemapPipeline = graphics(FullscreenVS, TonemapPS, nullptr, { PostLayout }, post, output);
		EdgeSmoothPipeline = graphics(FullscreenVS, EdgeSmoothPS, nullptr, { PostLayout }, post, output);
		TemporalResolvePipeline = graphics(FullscreenVS, TemporalResolvePS, nullptr, { PostLayout }, post, nvrhi::FramebufferInfo().addColorFormat(HDRFormat).addColorFormat(HDRFormat));
		UpscaleDepthPipeline = graphics(FullscreenVS, UpscaleDepthPS, nullptr, { PostLayout }, MakeRenderState(true, true, CF::Always, Cull::None), depthOnly);
		FlamePipeline = graphics(FlameVS, FlamePS, nullptr, { PostLayout }, MakeRenderState(true, false, CF::LessOrEqual, Cull::None, false, true), hdrDepth);
		SmokePipeline = graphics(FullscreenVS, SmokePS, nullptr, { PostLayout }, MakeRenderState(false, false, CF::Always, Cull::None, true), hdr);
		Overlay2DPipeline = graphics(Overlay2DVS, OverlayPS, OverlayInput, { PostLayout }, MakeRenderState(false, false, CF::Always, Cull::None, true), output);
		Overlay3DPipeline = graphics(Overlay3DVS, OverlayPS, OverlayInput, { PostLayout },
			MakeRenderState(true, false, CF::LessOrEqual, Cull::None, true), outputDepth, nvrhi::PrimitiveType::LineList);
		OverlayWorldPipeline = graphics(Overlay3DVS, OverlayPS, OverlayInput, { PostLayout },
			MakeRenderState(true, false, CF::LessOrEqual, Cull::None, true), outputDepth);

		auto compute = [&](nvrhi::IShader* cs) {
			nvrhi::ComputePipelineDesc desc;
			desc.CS = cs;
			desc.bindingLayouts = { IBLLayout };
			nvrhi::ComputePipelineHandle pipeline = Device->createComputePipeline(desc);
			PN_CORE_VERIFY(pipeline, "Failed to create a compute pipeline");
			return pipeline;
		};
		EquirectPipeline = compute(EquirectCS);
		DownsamplePipeline = compute(DownsampleCS);
		IrradiancePipeline = compute(IrradianceCS);
		PrefilterPipeline = compute(PrefilterCS);
		BRDFPipeline = compute(BRDFCS);

		nvrhi::ComputePipelineDesc skinning;
		skinning.CS = SkinningCS;
		skinning.bindingLayouts = { SkinningLayout };
		SkinningPipeline = Device->createComputePipeline(skinning);
		PN_CORE_VERIFY(SkinningPipeline, "Failed to create the skinning pipeline");

		nvrhi::ComputePipelineDesc fogScatter;
		fogScatter.CS = FogScatterCS;
		fogScatter.bindingLayouts = { ViewLayout, FogLayout };
		FogScatterPipeline = Device->createComputePipeline(fogScatter);
		PN_CORE_VERIFY(FogScatterPipeline, "Failed to create the fog scatter pipeline");
		nvrhi::ComputePipelineDesc fogIntegrate;
		fogIntegrate.CS = FogIntegrateCS;
		fogIntegrate.bindingLayouts = { FogIntegrateLayout };
		FogIntegratePipeline = Device->createComputePipeline(fogIntegrate);
		PN_CORE_VERIFY(FogIntegratePipeline, "Failed to create the fog integrate pipeline");
	}

	std::pair<uint64_t, uint64_t> SceneRenderer::Impl::ShadowCasters(const glm::vec3& position, float range) const
	{
		uint64_t still = 1469598103934665603ull, moving = 1469598103934665603ull;
		bool anyMoving = false;
		for (size_t i = 0; i < Draws.size(); i++)
		{
			const DrawItem& draw = Draws[i];
			if (!draw.CastShadows || draw.Translucent)
				continue;
			const glm::vec3 closest = glm::clamp(position, DrawBounds[i].first, DrawBounds[i].second);
			if (glm::dot(closest - position, closest - position) > range * range)
				continue;
			uint64_t& hash = draw.Moving ? moving : still;
			anyMoving = anyMoving || draw.Moving;
			if (draw.Model)
			{
				HashBytes(hash, &draw.World, sizeof(draw.World));
				HashBytes(hash, &draw.Model, sizeof(draw.Model));
			}
			if (draw.VertexBuffer != draw.Mesh->VertexBuffer.Get()) // a skinned body: posed anew every frame
				HashBytes(hash, &FrameIndex, sizeof(FrameIndex));
		}
		return { still, anyMoving ? moving : 0 };
	}

	void SceneRenderer::Impl::CreateShadowMaps(const SceneRendererSettings& settings)
	{
		for (std::vector<nvrhi::FramebufferHandle>* framebuffers :
			{ &CascadeFramebuffers, &SpotFramebuffers, &PointFramebuffers, &EyeFramebuffers, &SpotStillFramebuffers, &PointStillFramebuffers })
			framebuffers->clear();
		auto create = [&](const char* name, uint32_t resolution, uint32_t slices, nvrhi::TextureDimension dimension,
						  std::vector<nvrhi::FramebufferHandle>& framebuffers) {
			nvrhi::TextureDesc desc;
			desc.width = resolution;
			desc.height = resolution;
			desc.arraySize = slices;
			desc.dimension = dimension;
			desc.format = DepthFormat;
			desc.isRenderTarget = true;
			desc.debugName = name;
			desc.setClearValue(nvrhi::Color(1.0f));
			desc.initialState = nvrhi::ResourceStates::ShaderResource;
			desc.keepInitialState = true;
			nvrhi::TextureHandle texture = Device->createTexture(desc);
			for (uint32_t slice = 0; slice < slices; slice++)
			{
				framebuffers.push_back(Device->createFramebuffer(
					nvrhi::FramebufferDesc().setDepthAttachment(texture, nvrhi::TextureSubresourceSet(0, 1, slice, 1))));
			}
			return texture;
		};
		CascadeShadows = create("CascadeShadows", settings.CascadeResolution, GPU::MaxCascades, nvrhi::TextureDimension::Texture2DArray, CascadeFramebuffers);
		SpotShadows = create("SpotShadows", settings.SpotShadowResolution, GPU::MaxSpotShadows, nvrhi::TextureDimension::Texture2DArray, SpotFramebuffers);
		PointShadows = create("PointShadows", settings.PointShadowResolution, GPU::MaxPointShadows * 6, nvrhi::TextureDimension::TextureCubeArray, PointFramebuffers);
		SpotStillShadows = create("SpotStillShadows", settings.SpotShadowResolution, GPU::MaxSpotShadows, nvrhi::TextureDimension::Texture2DArray,
			SpotStillFramebuffers);
		PointMovers.assign(static_cast<size_t>(GPU::MaxPointShadows) * 6, 0);
		SpotMovers.assign(GPU::MaxSpotShadows, 0);
		PointStillShadows = create("PointStillShadows", settings.PointShadowResolution, GPU::MaxPointShadows * 6,
			nvrhi::TextureDimension::TextureCubeArray, PointStillFramebuffers);
		PointShadowCache.assign(GPU::MaxPointShadows, {});
		SpotShadowCache.assign(GPU::MaxSpotShadows, {});
		EyeDepth = create("EyeDepth", settings.EyeMapResolution, 6, nvrhi::TextureDimension::TextureCube, EyeFramebuffers);
	}

	void SceneRenderer::Impl::CreateTargets(uint32_t width, uint32_t height, uint32_t renderWidth, uint32_t renderHeight, nvrhi::TextureHandle& output)
	{
		auto target = [&](const char* name, nvrhi::Format format, uint32_t w, uint32_t h, uint32_t mips, nvrhi::Color clear, bool depth = false) {
			nvrhi::TextureDesc desc;
			desc.width = w;
			desc.height = h;
			desc.mipLevels = mips;
			desc.format = format;
			desc.isRenderTarget = true;
			desc.debugName = name;
			desc.setClearValue(clear);
			desc.initialState = depth ? nvrhi::ResourceStates::DepthWrite : nvrhi::ResourceStates::RenderTarget;
			desc.keepInitialState = true;
			return Device->createTexture(desc);
		};

		// The scene, at its own size (SceneRendererSettings::SceneScale)...
		Depth = target("Depth", DepthFormat, renderWidth, renderHeight, 1, nvrhi::Color(1.0f), true);
		Normals = target("Normals", NormalFormat, renderWidth, renderHeight, 1, nvrhi::Color(0.0f));
		AO = target("AO", AOFormat, renderWidth, renderHeight, 1, nvrhi::Color(1.0f));
		AOTemp = target("AOTemp", AOFormat, renderWidth, renderHeight, 1, nvrhi::Color(1.0f));
		ContactShadow = target("ContactShadow", ContactShadowFormat, std::max(renderWidth / 2, 1u), std::max(renderHeight / 2, 1u), 1, nvrhi::Color(1.0f, 65504.0f, 0.0f, 0.0f));
		FogMask = target("FogMask", AOFormat, renderWidth, renderHeight, 1, nvrhi::Color(1.0f));
		FogMaskTemp = target("FogMaskTemp", AOFormat, renderWidth, renderHeight, 1, nvrhi::Color(1.0f));
		HDR = target("HDR", HDRFormat, renderWidth, renderHeight, 1, nvrhi::Color(0.0f));
		MotionVectors = target("MotionVectors", MotionFormat, renderWidth, renderHeight, 1, nvrhi::Color(NoMotion));
		// ...and the picture, at the screen's. The output outlives a change of the scene's size (the editor shows it).
		if (!output || output->getDesc().width != width || output->getDesc().height != height)
			output = target("Output", OutputFormat, width, height, 1, nvrhi::Color(0.0f, 0.0f, 0.0f, 1.0f));
		Graded = target("Graded", OutputFormat, width, height, 1, nvrhi::Color(0.0f, 0.0f, 0.0f, 1.0f));
		Resolved = target("Resolved", HDRFormat, width, height, 1, nvrhi::Color(0.0f));
		for (size_t i = 0; i < History.size(); i++)
		{
			History[i] = target(i == 0 ? "History0" : "History1", HDRFormat, width, height, 1, nvrhi::Color(0.0f));
			HistoryFramebuffers[i] = Device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(History[i]).addColorAttachment(Resolved));
		}
		HistoryValid = false;
		// The depth at the picture's size: the scene's own, or a copy brought up each frame (UpscaleDepthPS).
		const bool upscale = renderWidth != width || renderHeight != height;
		OutputDepth = upscale ? target("OutputDepth", DepthFormat, width, height, 1, nvrhi::Color(1.0f), true) : Depth;
		OutputDepthOnlyFramebuffer = upscale ? Device->createFramebuffer(nvrhi::FramebufferDesc().setDepthAttachment(OutputDepth)) : nullptr;

		const uint32_t bloomWidth = std::max(width / 2, 1u), bloomHeight = std::max(height / 2, 1u);
		BloomMips = std::clamp(MipCount(std::min(bloomWidth, bloomHeight)) - 2, 1u, MaxBloomMips);
		Bloom = target("Bloom", HDRFormat, bloomWidth, bloomHeight, BloomMips, nvrhi::Color(0.0f));

		PrepassFramebuffer = Device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(Normals).addColorAttachment(MotionVectors).setDepthAttachment(Depth));
		ForwardFramebuffer = Device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(HDR).setDepthAttachment(Depth));
		HDRFramebuffer = Device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(HDR));
		AOFramebuffer = Device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(AO));
		AOTempFramebuffer = Device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(AOTemp));
		ContactShadowFramebuffer = Device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(ContactShadow));
		FogMaskFramebuffer = Device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(FogMask));
		FogMaskTempFramebuffer = Device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(FogMaskTemp));
		OutputFramebuffer = Device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(output));
		GradedFramebuffer = Device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(Graded));
		ResolvedFramebuffer = Device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(Resolved).setDepthAttachment(OutputDepth));
		OutputDepthFramebuffer = Device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(output).setDepthAttachment(OutputDepth));
		BloomFramebuffers.clear();
		for (uint32_t mip = 0; mip < BloomMips; mip++)
			BloomFramebuffers.push_back(Device->createFramebuffer(
				nvrhi::FramebufferDesc().addColorAttachment(Bloom, nvrhi::TextureSubresourceSet(mip, 1, 0, 1))));

		PostSets.clear();
		ViewSetDirty = true;
	}

	void SceneRenderer::Impl::CreateFogVolumes(const SceneRendererSettings& settings)
	{
		auto volume = [&](const char* name) {
			nvrhi::TextureDesc desc;
			desc.width = std::max(settings.FogGridWidth, 1u);
			desc.height = std::max(settings.FogGridHeight, 1u);
			desc.depth = std::max(settings.FogGridDepth, 1u);
			desc.dimension = nvrhi::TextureDimension::Texture3D;
			desc.format = nvrhi::Format::RGBA16_FLOAT;
			desc.isUAV = true;
			desc.debugName = name;
			desc.initialState = nvrhi::ResourceStates::ShaderResource;
			desc.keepInitialState = true;
			return Device->createTexture(desc);
		};
		FogScatter[0] = volume("FogScatterA");
		FogScatter[1] = volume("FogScatterB");
		FogIntegrated = volume("FogIntegrated");
		FogVolumeBuffer = Device->createBuffer(nvrhi::BufferDesc()
				.setByteSize(sizeof(GPU::FogVolume) * GPU::MaxFogVolumes)
				.setStructStride(sizeof(GPU::FogVolume))
				.setInitialState(nvrhi::ResourceStates::ShaderResource)
				.setKeepInitialState(true)
				.setDebugName("FogVolumes"));
		for (uint32_t i = 0; i < 2; i++)
		{
			FogScatterSets[i] = Device->createBindingSet(nvrhi::BindingSetDesc()
					.addItem(nvrhi::BindingSetItem::PushConstants(0, sizeof(GPU::PostConstants)))
					.addItem(nvrhi::BindingSetItem::Texture_SRV(0, FogScatter[1 - i]))
					.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(1, FogVolumeBuffer))
					.addItem(nvrhi::BindingSetItem::Texture_UAV(0, FogScatter[i])),
				FogLayout);
			FogIntegrateSets[i] = Device->createBindingSet(nvrhi::BindingSetDesc()
					.addItem(nvrhi::BindingSetItem::PushConstants(0, sizeof(GPU::PostConstants)))
					.addItem(nvrhi::BindingSetItem::Texture_SRV(0, FogScatter[i]))
					.addItem(nvrhi::BindingSetItem::Texture_UAV(0, FogIntegrated)),
				FogIntegrateLayout);
		}
	}

	void SceneRenderer::Impl::CreateBRDFLut()
	{
		auto storage = [&](const char* name, nvrhi::Format format, uint32_t size, uint32_t slices, nvrhi::TextureDimension dimension, uint32_t mips) {
			nvrhi::TextureDesc desc;
			desc.width = size;
			desc.height = size;
			desc.arraySize = slices;
			desc.dimension = dimension;
			desc.mipLevels = mips;
			desc.format = format;
			desc.isUAV = true;
			desc.debugName = name;
			desc.initialState = nvrhi::ResourceStates::ShaderResource;
			desc.keepInitialState = true;
			return Device->createTexture(desc);
		};
		BRDFLut = storage("BRDFLut", nvrhi::Format::RG16_FLOAT, BRDFLutSize, 1, nvrhi::TextureDimension::Texture2D, 1);
		DummyUAVArray = storage("DummyUAVArray", CubeFormat, 1, 6, nvrhi::TextureDimension::Texture2DArray, 1);
		DummyUAV2D = storage("DummyUAV2D", nvrhi::Format::RG16_FLOAT, 1, 1, nvrhi::TextureDimension::Texture2D, 1);
		EnvironmentCube = storage("EnvironmentCube", CubeFormat, EnvironmentSize, 6, nvrhi::TextureDimension::TextureCube, MipCount(EnvironmentSize));
		IrradianceCube = storage("IrradianceCube", CubeFormat, IrradianceSize, 6, nvrhi::TextureDimension::TextureCube, 1);
		PrefilteredCube = storage("PrefilteredCube", CubeFormat, PrefilteredSize, 6, nvrhi::TextureDimension::TextureCube, PrefilteredMips);

		nvrhi::BindingSetDesc desc;
		desc.bindings = { nvrhi::BindingSetItem::PushConstants(0, sizeof(GPU::IBLConstants)),
			nvrhi::BindingSetItem::Texture_SRV(0, Cache->GetBlackTexture()), nvrhi::BindingSetItem::Texture_SRV(1, Cache->GetBlackCubeTexture()),
			nvrhi::BindingSetItem::Texture_SRV(2, Cache->GetBlackCubeTexture(), nvrhi::Format::UNKNOWN, nvrhi::AllSubresources, nvrhi::TextureDimension::Texture2DArray),
			nvrhi::BindingSetItem::Texture_UAV(0, DummyUAVArray, nvrhi::Format::UNKNOWN, nvrhi::TextureSubresourceSet(0, 1, 0, 6), nvrhi::TextureDimension::Texture2DArray),
			nvrhi::BindingSetItem::Texture_UAV(1, BRDFLut), nvrhi::BindingSetItem::Sampler(0, LinearClamp) };
		nvrhi::BindingSetHandle set = Device->createBindingSet(desc, IBLLayout);

		CommandList->open();
		CommandList->setComputeState(nvrhi::ComputeState().setPipeline(BRDFPipeline).addBindingSet(set));
		const GPU::IBLConstants constants{ BRDFLutSize, 0.0f, 0.0f, 256 };
		CommandList->setPushConstants(&constants, sizeof(constants));
		CommandList->dispatch((BRDFLutSize + 7) / 8, (BRDFLutSize + 7) / 8, 1);
		CommandList->close();
		Device->executeCommandList(CommandList);
	}

	// ------------------------------------------------------------------------------------------
	// Binding sets
	// ------------------------------------------------------------------------------------------

	nvrhi::IBindingSet* SceneRenderer::Impl::GetMaterialSet(nvrhi::ITexture* albedo, nvrhi::ITexture* normal, nvrhi::ITexture* metallicRoughness,
		nvrhi::ITexture* emissive)
	{
		const std::array<nvrhi::ITexture*, 4> key = { albedo, normal, metallicRoughness, emissive };
		if (const auto it = MaterialSets.find(key); it != MaterialSets.end())
			return it->second;
		nvrhi::BindingSetDesc desc;
		desc.bindings = { nvrhi::BindingSetItem::PushConstants(0, sizeof(GPU::InstanceConstants)), nvrhi::BindingSetItem::Texture_SRV(0, albedo),
			nvrhi::BindingSetItem::Texture_SRV(1, normal), nvrhi::BindingSetItem::Texture_SRV(2, metallicRoughness),
			nvrhi::BindingSetItem::Texture_SRV(3, emissive) };
		nvrhi::BindingSetHandle set = Device->createBindingSet(desc, MaterialLayout);
		return MaterialSets.emplace(key, set).first->second;
	}

	nvrhi::IBindingSet* SceneRenderer::Impl::GetCutoutSet(nvrhi::ITexture* albedo)
	{
		if (const auto it = CutoutSets.find(albedo); it != CutoutSets.end())
			return it->second;
		nvrhi::BindingSetDesc desc;
		desc.bindings = { nvrhi::BindingSetItem::Texture_SRV(0, albedo), nvrhi::BindingSetItem::Sampler(0, LinearWrap) };
		nvrhi::BindingSetHandle set = Device->createBindingSet(desc, CutoutLayout);
		return CutoutSets.emplace(albedo, set).first->second;
	}

	nvrhi::IBindingSet* SceneRenderer::Impl::GetPostSet(SampledTexture t0, SampledTexture t1, SampledTexture t2, SampledTexture t3)
	{
		auto fill = [&](SampledTexture& t) {
			if (!t.Texture)
				t.Texture = Cache->GetBlackTexture();
		};
		fill(t0);
		fill(t1);
		fill(t2);
		fill(t3);
		const auto key = std::make_tuple(t0.Key(), t1.Key(), t2.Key(), t3.Key());
		if (const auto it = PostSets.find(key); it != PostSets.end())
			return it->second;

		auto item = [](uint32_t slot, const SampledTexture& t) {
			const nvrhi::TextureSubresourceSet subresources = t.Mip < 0 ? nvrhi::AllSubresources
																		: nvrhi::TextureSubresourceSet(static_cast<uint32_t>(t.Mip), 1, 0, 1);
			return nvrhi::BindingSetItem::Texture_SRV(slot, t.Texture, nvrhi::Format::UNKNOWN, subresources, t.Dimension);
		};
		nvrhi::BindingSetDesc desc;
		desc.bindings = { nvrhi::BindingSetItem::ConstantBuffer(0, ViewBuffer), nvrhi::BindingSetItem::PushConstants(1, sizeof(GPU::PostConstants)),
			item(0, t0), item(1, t1), item(2, t2), item(3, t3), nvrhi::BindingSetItem::Sampler(0, LinearClamp), nvrhi::BindingSetItem::Sampler(1, PointClamp) };
		nvrhi::BindingSetHandle set = Device->createBindingSet(desc, PostLayout);
		return PostSets.emplace(key, set).first->second;
	}

	nvrhi::IBindingSet* SceneRenderer::Impl::GetViewSet(ViewSetKind kind)
	{
		auto pick = [&]() -> nvrhi::IBindingSet* {
			return kind == ViewSetKind::Prepass ? PrepassViewSet.Get() : kind == ViewSetKind::Contact ? ContactViewSet.Get() : ViewSet.Get();
		};
		if (!ViewSetDirty && ViewSet)
			return pick();
		nvrhi::ITexture* irradiance = HasEnvironment ? IrradianceCube.Get() : Cache->GetBlackCubeTexture();
		nvrhi::ITexture* prefiltered = HasEnvironment ? PrefilteredCube.Get() : Cache->GetBlackCubeTexture();
		nvrhi::BindingSetDesc desc;
		desc.bindings = { nvrhi::BindingSetItem::ConstantBuffer(0, ViewBuffer), nvrhi::BindingSetItem::StructuredBuffer_SRV(0, LightBuffer),
			nvrhi::BindingSetItem::Texture_SRV(1, CascadeShadows), nvrhi::BindingSetItem::Texture_SRV(2, SpotShadows),
			nvrhi::BindingSetItem::Texture_SRV(3, PointShadows), nvrhi::BindingSetItem::Texture_SRV(4, irradiance),
			nvrhi::BindingSetItem::Texture_SRV(5, prefiltered), nvrhi::BindingSetItem::Texture_SRV(6, BRDFLut),
			nvrhi::BindingSetItem::Texture_SRV(7, AO), nvrhi::BindingSetItem::Texture_SRV(8, FogIntegrated),
			nvrhi::BindingSetItem::StructuredBuffer_SRV(9, InstanceBuffer), nvrhi::BindingSetItem::StructuredBuffer_SRV(10, LightRoomBuffer),
			nvrhi::BindingSetItem::StructuredBuffer_SRV(11, ClusterCellBuffer), nvrhi::BindingSetItem::StructuredBuffer_SRV(12, ClusterLightBuffer),
			nvrhi::BindingSetItem::StructuredBuffer_SRV(13, RoomBuffer), nvrhi::BindingSetItem::StructuredBuffer_SRV(14, DecalBuffer),
			nvrhi::BindingSetItem::Texture_SRV(15, Normals), // the prepass's normals and view depth (contact shadows)
			nvrhi::BindingSetItem::Texture_SRV(16, ContactShadow), nvrhi::BindingSetItem::Texture_SRV(17, BounceProbes),
			nvrhi::BindingSetItem::Sampler(0, LinearWrap),
			nvrhi::BindingSetItem::Sampler(1, ShadowSampler), nvrhi::BindingSetItem::Sampler(2, LinearClamp),
			nvrhi::BindingSetItem::Sampler(3, PointClamp) };
		ViewSet = Device->createBindingSet(desc, ViewLayout);
		auto without = [&](uint32_t slot) {
			nvrhi::BindingSetDesc other = desc;
			for (nvrhi::BindingSetItem& item : other.bindings)
				if (item.slot == slot && item.type == nvrhi::ResourceType::Texture_SRV)
					item.resourceHandle = Cache->GetBlackTexture();
			return Device->createBindingSet(other, ViewLayout);
		};
		PrepassViewSet = without(15);
		ContactViewSet = without(16);
		ViewSetDirty = false;
		return pick();
	}

	// ------------------------------------------------------------------------------------------
	// Image-based lighting
	// ------------------------------------------------------------------------------------------

	void SceneRenderer::Impl::BuildIBL(const TextureData& equirect)
	{
		nvrhi::ITexture* source = Cache->GetTexture(&equirect, TextureUsage::Raw, CommandList);
		if (!source)
			return;

		auto set = [&](nvrhi::ITexture* t0, nvrhi::ITexture* t1, nvrhi::ITexture* t2, int t2Mip, nvrhi::ITexture* output, uint32_t outputMip) {
			nvrhi::BindingSetDesc desc;
			desc.bindings = { nvrhi::BindingSetItem::PushConstants(0, sizeof(GPU::IBLConstants)),
				nvrhi::BindingSetItem::Texture_SRV(0, t0 ? t0 : Cache->GetBlackTexture()),
				nvrhi::BindingSetItem::Texture_SRV(1, t1 ? t1 : Cache->GetBlackCubeTexture()),
				nvrhi::BindingSetItem::Texture_SRV(2, t2 ? t2 : Cache->GetBlackCubeTexture(), nvrhi::Format::UNKNOWN,
					t2 ? nvrhi::TextureSubresourceSet(static_cast<uint32_t>(t2Mip), 1, 0, 6) : nvrhi::AllSubresources, nvrhi::TextureDimension::Texture2DArray),
				nvrhi::BindingSetItem::Texture_UAV(0, output, nvrhi::Format::UNKNOWN, nvrhi::TextureSubresourceSet(outputMip, 1, 0, 6),
					nvrhi::TextureDimension::Texture2DArray),
				nvrhi::BindingSetItem::Texture_UAV(1, DummyUAV2D), nvrhi::BindingSetItem::Sampler(0, LinearClamp) };
			return Device->createBindingSet(desc, IBLLayout);
		};
		auto dispatch = [&](nvrhi::IComputePipeline* pipeline, nvrhi::IBindingSet* bindingSet, const GPU::IBLConstants& constants) {
			CommandList->setComputeState(nvrhi::ComputeState().setPipeline(pipeline).addBindingSet(bindingSet));
			CommandList->setPushConstants(&constants, sizeof(constants));
			CommandList->dispatch((constants.FaceSize + 7) / 8, (constants.FaceSize + 7) / 8, 6);
		};

		// 1. Equirectangular -> cube, then a box-filtered mip chain.
		dispatch(EquirectPipeline, set(source, nullptr, nullptr, 0, EnvironmentCube, 0), { EnvironmentSize, 0.0f, 0.0f, 0 });
		const uint32_t environmentMips = MipCount(EnvironmentSize);
		for (uint32_t mip = 1; mip < environmentMips; mip++)
		{
			const uint32_t size = std::max(EnvironmentSize >> mip, 1u);
			dispatch(DownsamplePipeline, set(nullptr, nullptr, EnvironmentCube, static_cast<int>(mip - 1), EnvironmentCube, mip), { size, 0.0f, 0.0f, 0 });
		}

		// 2. Diffuse irradiance from a low mip (it is a very wide filter anyway).
		dispatch(IrradiancePipeline, set(nullptr, EnvironmentCube, nullptr, 0, IrradianceCube, 0), { IrradianceSize, 0.0f, 4.0f, 0 });

		// 3. Specular prefiltered radiance, one roughness per mip.
		for (uint32_t mip = 0; mip < PrefilteredMips; mip++)
		{
			const float roughness = static_cast<float>(mip) / static_cast<float>(PrefilteredMips - 1);
			const uint32_t size = std::max(PrefilteredSize >> mip, 1u);
			const float sourceMip = mip == 0 ? 0.0f : 1.0f + roughness * 5.0f;
			dispatch(PrefilterPipeline, set(nullptr, EnvironmentCube, nullptr, 0, PrefilteredCube, mip), { size, roughness, sourceMip, 128 });
		}
	}

	void SceneRenderer::Impl::UpdateEnvironment(const EnvironmentComponent* environment)
	{
		const std::string path = environment ? environment->EnvironmentMap : std::string();
		const uint64_t generation = AssetManager::GetGeneration();
		if (path == EnvironmentPath && (path.empty() || generation == EnvironmentGeneration))
			return;
		EnvironmentPath = path;
		EnvironmentGeneration = generation;
		HasEnvironment = false;
		ViewSetDirty = true;
		if (path.empty())
			return;

		std::shared_ptr<const TextureData> equirect = AssetManager::GetTexture(path);
		if (!equirect)
			return;
		if (equirect->Format != TextureFormat::RGBA32F)
			PN_CORE_WARN("Environment map '{}' is not HDR; lighting will be clamped to LDR range", path);
		// The IBL build reads the texture through the cache; keep it alive for the cache entry.
		Cache->GetTexture(equirect, TextureUsage::Raw, CommandList);
		BuildIBL(*equirect);
		HasEnvironment = true;
		PN_CORE_INFO("Environment lighting built from '{}'", path);
	}

	// ------------------------------------------------------------------------------------------
	// Scene extraction
	// ------------------------------------------------------------------------------------------

	void SceneRenderer::Impl::CollectDraws(Scene& scene, const RenderCamera& camera, SceneRendererStatistics& statistics)
	{
		Draws.clear();
		if (MotionScene != &scene)
		{
			Motion.Clear();
			MotionScene = &scene;
		}
		if (FrameIndex % ShadowMotion::SettleFrames == 0)
			Motion.Prune(FrameIndex);
		if (PreviousWorldScene != &scene)
		{
			PreviousWorlds.clear();
			PreviousWorldScene = &scene;
		}
		if (FrameIndex % 120 == 0)
			std::erase_if(PreviousWorlds, [&](const auto& entry) { return entry.second.Frame + 1 < FrameIndex; });
		const Frustum frustum(camera.Projection * camera.View);
		auto& registry = scene.GetRegistry();

		// Fog of war: characters out of the player's sight are not drawn; walls, floors and
		// furniture (not characters, loose objects or the player himself) block his eye.
		FogOfWarSystem* fog = scene.IsRunning() ? scene.GetFogOfWarSystem() : nullptr;
		const bool fogActive = fog && fog->GetView().has_value();
		// Walls and furniture hide what lies behind them; characters do not (their bodies are skinned and left out), nor
		// does anything they carry on a bone (a staff, a sword), which the physics rays of FogOfWarSystem never meet.
		auto isSightBlocker = [&](Entity entity) {
			for (Entity current = entity; current; current = current.GetParent())
			{
				if (current.GetUUID() == fog->GetView()->Viewer || current.HasComponent<PerceptionComponent>() ||
					current.HasComponent<CharacterControllerComponent>() || current.HasComponent<RagdollComponent>() ||
					current.HasComponent<BoneAttachmentComponent>())
					return false;
				if (const RigidBodyComponent* body = current.TryGetComponent<RigidBodyComponent>();
					body && (body->TransparentToSight || body->IsTrigger || body->IsFoliage() || body->Type == RigidBodyType::Dynamic))
					return false;
			}
			return true;
		};

		for (auto [handle, meshComponent] : registry.view<MeshComponent>().each())
		{
			if (!meshComponent.Visible)
				continue;
			std::shared_ptr<const MeshData> mesh = AssetManager::GetMesh(meshComponent.Mesh);
			const GpuMesh* gpuMesh = Cache->GetMesh(mesh, CommandList);
			if (!gpuMesh)
				continue;

			Entity entity(handle, &scene);
			if (fogActive && fog->IsHidden(entity))
				continue;
			const glm::mat4 world = scene.GetWorldTransform(entity);

			// Skinned meshes: pose the skeleton now; the bounds follow the pose.
			BoundingBox bounds = mesh->Bounds;
			std::vector<glm::mat4> jointMatrices;
			const bool skinned = mesh->IsSkinned() && gpuMesh->SkinBuffer;
			if (skinned)
			{
				// The scene's pose cache: props on this skeleton's bones asked for the same pose this frame.
				if (const std::vector<glm::mat4>* globals = scene.GetPoseCache().GetGlobals(entity))
					Animation::ComputeSkinMatrices(*mesh, *globals, jointMatrices);
				else
					AnimationSystem::EvaluateSkinMatrices(*mesh, entity.TryGetComponent<AnimatorComponent>(), jointMatrices);
				bounds = Animation::ComputeSkinnedBounds(*mesh, jointMatrices);
			}

			const MeshData* model = mesh.get();
			// Levels of detail and draw distance (LevelOfDetail.h): the model's size on screen picks a lighter file, or
			// none: then it casts no shadow either. Skinned bodies keep theirs (their skin instance is the mesh's).
			if (Lods)
			{
				int level = SelectLevelOfDetail(ScreenHeightShare(bounds, world, camera.Position, camera.Projection), *Lods);
				const std::array<std::shared_ptr<const MeshData>, 2>* levels = nullptr;
				if (level < 0)
				{
					statistics.CulledObjects++;
					continue;
				}
				// The lightest level the files have, up to the one asked for.
				if (level > 0 && !skinned)
				{
					auto [it, inserted] = MeshLevels.try_emplace(mesh.get());
					if (inserted)
						it->second = { AssetManager::GetMeshLevel(meshComponent.Mesh, 1), AssetManager::GetMeshLevel(meshComponent.Mesh, 2) };
					levels = &it->second;
				}
				for (; level > 0 && levels; level--)
				{
					const std::shared_ptr<const MeshData>& lighter = (*levels)[static_cast<size_t>(level - 1)];
					if (const GpuMesh* lighterGpu = lighter ? Cache->GetMesh(lighter, CommandList) : nullptr)
					{
						mesh = lighter;
						gpuMesh = lighterGpu;
						statistics.LighterObjects++;
						break;
					}
				}
			}

			const bool visible = frustum.IntersectsBox(bounds, world);
			if (!visible && !meshComponent.CastShadows)
			{
				statistics.CulledObjects++;
				continue;
			}

			nvrhi::IBuffer* vertexBuffer = gpuMesh->VertexBuffer;
			if (skinned)
			{
				SkinInstance* instance = GetSkinInstance(scene, handle, mesh, *gpuMesh, meshComponent.Shapes);
				if (!instance)
					continue;
				vertexBuffer = instance->Vertices;
				SkinJobs.push_back({ instance, std::move(jointMatrices), static_cast<uint32_t>(mesh->Vertices.size()) });
			}

			const MaterialComponent* overrideMaterial = entity.TryGetComponent<MaterialComponent>();
			const bool moving = StillLayers && (Motion.Update(static_cast<uint64_t>(entity.GetUUID()), world, FrameIndex) || skinned);
			const glm::mat4 previousWorld = TakePreviousWorld(static_cast<uint64_t>(entity.GetUUID()), world);
			const bool sightBlocker = fogActive && !skinned && meshComponent.CastShadows && isSightBlocker(entity);
			const int variant = mesh->FindVariant(meshComponent.Variant);
			const CopyVariation copyVariation = skinned ? CopyVariation{} : VariationAt(glm::vec3(world[3]), meshComponent.Variation);
			bool modelMarked = false;
			for (const Submesh& submesh : mesh->Submeshes)
			{
				const std::vector<std::string>& hidden = meshComponent.HiddenNodes;
				if (!hidden.empty() && std::find(hidden.begin(), hidden.end(), submesh.Node) != hidden.end())
					continue;
				DrawItem draw;
				draw.Mesh = gpuMesh;
				draw.VertexBuffer = vertexBuffer;
				draw.IndexOffset = submesh.IndexOffset;
				draw.IndexCount = submesh.IndexCount;
				draw.World = world;
				draw.Bounds = bounds;
				draw.CastShadows = meshComponent.CastShadows;
				draw.SightBlocker = sightBlocker;
				draw.Moving = moving;
				draw.CameraDistance = glm::distance(glm::vec3(world[3]), camera.Position);
				GPU::PackWorldRows(world, draw.Constants.WorldRow0, draw.Constants.WorldRow1, draw.Constants.WorldRow2);
				GPU::PackWorldRows(previousWorld, draw.Constants.PrevWorldRow0, draw.Constants.PrevWorldRow1, draw.Constants.PrevWorldRow2);
				draw.Constants.Variation = glm::vec2(copyVariation.Shade, copyVariation.Warmth);
				draw.Constants.Blackness = glm::vec4(std::clamp(Math::Finite(meshComponent.Blackness, 0.0f), 0.0f, 1.0f), 0.0f, 0.0f, 0.0f);

				nvrhi::ITexture* albedo = nullptr;
				nvrhi::ITexture* normal = nullptr;
				nvrhi::ITexture* metallicRoughness = nullptr;
				nvrhi::ITexture* emissive = nullptr;
				if (overrideMaterial)
				{
					draw.Constants.BaseColor = overrideMaterial->BaseColor;
					draw.Constants.Metallic = overrideMaterial->Metallic;
					draw.Constants.Roughness = overrideMaterial->Roughness;
					draw.Constants.UVScale = overrideMaterial->UVScale;
					draw.Constants.UVOffset = overrideMaterial->UVOffset;
					draw.Constants.Emissive = overrideMaterial->EmissiveEnabled ? overrideMaterial->EmissiveColor * overrideMaterial->EmissiveIntensity : glm::vec3(0.0f);
					draw.Translucent = overrideMaterial->Translucent;
					draw.Constants.AlphaCutoff = std::clamp(overrideMaterial->AlphaCutoff, 0.0f, 1.0f);
					draw.Constants.Parallax = std::clamp(overrideMaterial->Parallax, 0.0f, 0.2f);
					draw.TwoSided = overrideMaterial->DoubleSided;
					albedo = Cache->GetTexture(AssetManager::GetTexture(overrideMaterial->AlbedoTexture), TextureUsage::Color, CommandList);
					normal = Cache->GetTexture(AssetManager::GetTexture(overrideMaterial->NormalTexture), TextureUsage::Normal, CommandList);
					metallicRoughness = Cache->GetTexture(AssetManager::GetTexture(overrideMaterial->MetallicRoughnessTexture), TextureUsage::Data, CommandList);
					emissive = Cache->GetTexture(AssetManager::GetTexture(overrideMaterial->EmissiveTexture), TextureUsage::Color, CommandList);
				}
				else if (const uint32_t materialIndex = mesh->MaterialOf(submesh, variant); materialIndex < mesh->Materials.size())
				{
					const MaterialData& material = mesh->Materials[materialIndex];
					draw.Constants.BaseColor = material.BaseColor;
					draw.Constants.Metallic = material.Metallic;
					draw.Constants.Roughness = material.Roughness;
					draw.Constants.Emissive = material.Emissive;
					draw.Translucent = material.AlphaBlend;
					draw.Constants.AlphaCutoff = material.AlphaCutoff;
					draw.TwoSided = material.DoubleSided;
					auto meshTexture = [&](TextureIndex index, TextureUsage usage) -> nvrhi::ITexture* {
						if (index < 0 || static_cast<size_t>(index) >= mesh->Textures.size())
							return nullptr;
						return Cache->GetTexture(mesh->Textures[static_cast<size_t>(index)], usage, CommandList);
					};
					albedo = meshTexture(material.AlbedoTexture, TextureUsage::Color);
					normal = meshTexture(material.NormalTexture, TextureUsage::Normal);
					metallicRoughness = meshTexture(material.MetallicRoughnessTexture, TextureUsage::Data);
					emissive = meshTexture(material.EmissiveTexture, TextureUsage::Color);
				}
				else
				{
					draw.Constants.BaseColor = glm::vec4(1.0f);
					draw.Constants.Roughness = 0.6f;
				}

				draw.Cutout = draw.Constants.AlphaCutoff > 0.0f && !draw.Translucent;
				draw.TwoSided = draw.TwoSided && !draw.Cutout && !draw.Translucent;
				draw.Albedo = albedo ? albedo : Cache->GetWhiteTexture();
				draw.Constants.TextureFlags = (albedo ? GPU::HasAlbedo : 0u) | (normal ? GPU::HasNormal : 0u) |
											  (metallicRoughness ? GPU::HasMetallicRoughness : 0u) | (emissive ? GPU::HasEmissive : 0u);
				draw.TakesDecals = !skinned; // characters walk through decals untouched
				if (!skinned)
					draw.Constants.TextureFlags |= GPU::Weathered; // and through the rain's wetness
				draw.MaterialSet = GetMaterialSet(albedo ? albedo : Cache->GetWhiteTexture(), normal ? normal : Cache->GetFlatNormalTexture(),
					metallicRoughness ? metallicRoughness : Cache->GetWhiteTexture(), emissive ? emissive : Cache->GetWhiteTexture());
				if (!modelMarked && !draw.Translucent)
				{
					draw.Model = model;
					modelMarked = true;
				}
				Draws.push_back(draw);
			}
		}
	}

	SkinInstance* SceneRenderer::Impl::GetSkinInstance(const Scene& scene, entt::entity entity, const std::shared_ptr<const MeshData>& mesh,
		const GpuMesh& gpuMesh, const std::vector<MeshShape>& shapeWeights)
	{
		std::vector<std::pair<uint32_t, float>> shapes;
		for (const MeshShape& shape : shapeWeights)
		{
			const int index = mesh->FindMorph(shape.Name);
			if (index >= 0 && shape.Weight != 0.0f)
				shapes.emplace_back(static_cast<uint32_t>(index), shape.Weight);
		}

		const std::pair<const Scene*, entt::entity> key{ &scene, entity };
		SkinInstance& instance = SkinInstances[key];
		instance.LastUsedFrame = FrameIndex;
		if (instance.Source == mesh.get() && instance.BindingSet && instance.Shapes == shapes)
			return &instance;

		instance = SkinInstance{};
		instance.LastUsedFrame = FrameIndex;
		instance.Shapes = std::move(shapes);
		if (!instance.Shapes.empty())
		{
			nvrhi::BufferDesc shapedDesc;
			shapedDesc.byteSize = mesh->Vertices.size() * sizeof(Vertex);
			shapedDesc.structStride = sizeof(Vertex);
			shapedDesc.debugName = mesh->Name + ".ShapedVertices";
			shapedDesc.initialState = nvrhi::ResourceStates::ShaderResource;
			shapedDesc.keepInitialState = true;
			instance.ShapedVertices = Device->createBuffer(shapedDesc);
			if (!instance.ShapedVertices)
			{
				SkinInstances.erase(key);
				return nullptr;
			}
			instance.PendingShapedVertices = mesh->ApplyMorphs(instance.Shapes);
		}
		nvrhi::BufferDesc vertexDesc;
		vertexDesc.byteSize = mesh->Vertices.size() * sizeof(Vertex);
		vertexDesc.structStride = sizeof(Vertex);
		vertexDesc.isVertexBuffer = true;
		vertexDesc.canHaveUAVs = true;
		vertexDesc.debugName = mesh->Name + ".SkinnedVertices";
		vertexDesc.initialState = nvrhi::ResourceStates::VertexBuffer;
		vertexDesc.keepInitialState = true;
		instance.Vertices = Device->createBuffer(vertexDesc);

		nvrhi::BufferDesc jointDesc;
		jointDesc.byteSize = std::max<size_t>(mesh->Joints.size(), 1) * sizeof(glm::mat4);
		jointDesc.structStride = sizeof(glm::mat4);
		jointDesc.debugName = mesh->Name + ".JointMatrices";
		jointDesc.initialState = nvrhi::ResourceStates::ShaderResource;
		jointDesc.keepInitialState = true;
		instance.JointMatrices = Device->createBuffer(jointDesc);
		if (!instance.Vertices || !instance.JointMatrices)
		{
			SkinInstances.erase(key);
			return nullptr;
		}

		nvrhi::BindingSetDesc desc;
		desc.bindings = { nvrhi::BindingSetItem::PushConstants(0, sizeof(GPU::SkinningConstants)),
			nvrhi::BindingSetItem::StructuredBuffer_SRV(0, instance.ShapedVertices ? instance.ShapedVertices : gpuMesh.VertexBuffer),
			nvrhi::BindingSetItem::StructuredBuffer_SRV(1, gpuMesh.SkinBuffer),
			nvrhi::BindingSetItem::StructuredBuffer_SRV(2, instance.JointMatrices), nvrhi::BindingSetItem::StructuredBuffer_UAV(0, instance.Vertices) };
		instance.BindingSet = Device->createBindingSet(desc, SkinningLayout);
		instance.Source = mesh.get();
		return &instance;
	}

	void SceneRenderer::Impl::RunSkinning()
	{
		for (const SkinJob& job : SkinJobs)
		{
			if (job.JointMatrices.empty())
				continue;
			if (!job.Instance->PendingShapedVertices.empty())
			{
				std::vector<Vertex>& shaped = job.Instance->PendingShapedVertices;
				CommandList->writeBuffer(job.Instance->ShapedVertices, shaped.data(), shaped.size() * sizeof(Vertex));
				shaped = {};
			}
			CommandList->writeBuffer(job.Instance->JointMatrices, job.JointMatrices.data(), job.JointMatrices.size() * sizeof(glm::mat4));
			CommandList->setComputeState(nvrhi::ComputeState().setPipeline(SkinningPipeline).addBindingSet(job.Instance->BindingSet));
			const GPU::SkinningConstants constants{ job.VertexCount, static_cast<uint32_t>(job.JointMatrices.size()), { 0, 0 } };
			CommandList->setPushConstants(&constants, sizeof(constants));
			CommandList->dispatch((job.VertexCount + 63) / 64, 1, 1);
		}
		SkinJobs.clear();

		// Release instances of entities that are gone (or have not been rendered for a while).
		std::erase_if(SkinInstances, [&](const auto& entry) { return FrameIndex - entry.second.LastUsedFrame > SkinInstanceLifetime; });
	}

	void SceneRenderer::Impl::ComputeCascades(const RenderCamera& camera, const glm::vec3& lightDirection, const SceneRendererSettings& settings)
	{
		const uint32_t cascades = std::clamp(settings.CascadeCount, 1u, GPU::MaxCascades);
		const float nearClip = camera.NearClip;
		const float farClip = std::min(camera.FarClip, settings.ShadowDistance);
		const float tanHalf = std::tan(glm::radians(camera.VerticalFOV) * 0.5f);
		const glm::mat4 inverseView = glm::inverse(camera.View);
		constexpr float Lambda = 0.8f;

		float previous = nearClip;
		for (uint32_t i = 0; i < GPU::MaxCascades; i++)
		{
			if (i >= cascades)
			{
				View.CascadeSplits[i] = farClip;
				View.CascadeViewProj[i] = View.CascadeViewProj[cascades - 1];
				continue;
			}
			const float t = static_cast<float>(i + 1) / static_cast<float>(cascades);
			const float logarithmic = nearClip * std::pow(farClip / nearClip, t);
			const float uniform = nearClip + (farClip - nearClip) * t;
			const float split = Lambda * logarithmic + (1.0f - Lambda) * uniform;

			std::array<glm::vec3, 8> corners;
			int index = 0;
			for (float depth : { previous, split })
			{
				const float h = depth * tanHalf;
				const float w = h * camera.AspectRatio;
				for (float sy : { -1.0f, 1.0f })
					for (float sx : { -1.0f, 1.0f })
						corners[index++] = glm::vec3(inverseView * glm::vec4(sx * w, sy * h, -depth, 1.0f));
			}
			glm::vec3 center(0.0f);
			for (const glm::vec3& corner : corners)
				center += corner;
			center /= 8.0f;
			float radius = 0.0f;
			for (const glm::vec3& corner : corners)
				radius = std::max(radius, glm::length(corner - center));
			radius = std::ceil(radius * 16.0f) / 16.0f;

			// Casters behind the cascade (towards the light) are captured by pulling the eye back.
			constexpr float CasterDistance = 60.0f;
			const glm::vec3 up = std::abs(lightDirection.y) > 0.99f ? glm::vec3(0, 0, 1) : glm::vec3(0, 1, 0);
			const glm::mat4 lightView = glm::lookAtRH(center - lightDirection * (radius + CasterDistance), center, up);
			glm::mat4 lightProjection = glm::orthoRH_ZO(-radius, radius, -radius, radius, 0.0f, 2.0f * radius + CasterDistance);

			// Snap the projection to whole texels so shadows do not shimmer when the camera moves.
			const glm::mat4 viewProjection = lightProjection * lightView;
			const float texels = static_cast<float>(settings.CascadeResolution) * 0.5f;
			glm::vec4 origin = viewProjection * glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
			origin *= texels;
			const glm::vec2 offset = (glm::round(glm::vec2(origin)) - glm::vec2(origin)) / texels;
			lightProjection[3][0] += offset.x;
			lightProjection[3][1] += offset.y;

			View.CascadeViewProj[i] = lightProjection * lightView;
			View.CascadeSplits[i] = split;
			previous = split;
		}
		View.CascadeCount = static_cast<float>(cascades);
	}

	void SceneRenderer::Impl::CollectLights(Scene& scene, const RenderCamera& camera, const SceneRendererSettings& settings,
		std::vector<ShadowView>& shadowViews)
	{
		Lights.clear();
		LightIds.clear();
		LightRooms.clear();
		auto& registry = scene.GetRegistry();
		const float time = scene.GetTime();
		// Fog of war: a lamp a hidden guard carries goes with him (lamps on walls stay lit for the player).
		FogOfWarSystem* fog = scene.IsRunning() ? scene.GetFogOfWarSystem() : nullptr;
		const bool fogActive = fog && fog->GetView().has_value();
		View.DirectionalShadowIndex = -1.0f;

		// One directional shadow map: the brightest shadow-casting light gets it (Scene::GetShadowedDirectionalLight);
		// the other shadow casters are left out meanwhile (as perception does), not drawn through walls.
		const Entity shadowed = scene.GetShadowedDirectionalLight();
		for (auto [handle, light] : registry.view<DirectionalLightComponent>().each())
		{
			if (!light.Enabled || Lights.size() >= GPU::MaxLights)
				continue;
			Entity entity(handle, &scene);
			if (light.CastShadows && entity != shadowed)
				continue;
			GPU::Light gpu{};
			gpu.Type = GPU::LightDirectional;
			gpu.Color = light.Color * light.Intensity;
			gpu.Direction = glm::normalize(Math::Forward(scene.GetWorldRotation(entity)));
			gpu.ShadowIndex = -1;
			if (light.CastShadows)
			{
				gpu.ShadowIndex = 0;
				View.DirectionalShadowIndex = 0.0f;
				View.ShadowSoftness = std::max(light.ShadowSoftness, 0.05f);
				ComputeCascades(camera, gpu.Direction, settings);
				for (uint32_t c = 0; c < static_cast<uint32_t>(View.CascadeCount); c++)
					shadowViews.push_back({ View.CascadeViewProj[c], CascadeFramebuffers[c], CascadeShadows, c, settings.CascadeResolution });
			}
			Lights.push_back(gpu);
			LightIds.push_back(0);
			LightRooms.emplace_back();
		}
		if (View.DirectionalShadowIndex < 0.0f)
			View.ShadowSoftness = 1.0f;

		std::vector<ShadowCandidate> spotCandidates, pointCandidates, highCandidates;
		// A lamp in a room lights only inside it (Scene/RoomUtils.h, as perception): one that gets no shadow map still
		// lights its own room, unshadowed, instead of going out.
		const std::vector<RoomBox> rooms = GatherRooms(scene);
		// The rooms dim the sky's ambient light inside them too: the smallest holding a point says how much (SkyLightAt).
		Rooms.clear();
		std::vector<std::shared_ptr<const BounceGrid>> grids;
		{
			std::vector<size_t> order(rooms.size());
			for (size_t i = 0; i < order.size(); i++)
				order[i] = i;
			auto volume = [&](size_t i) { return rooms[i].HalfExtents.x * rooms[i].HalfExtents.y * rooms[i].HalfExtents.z; };
			std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return volume(a) < volume(b); });
			for (size_t i : order)
			{
				// Every room, undimmed ones too: the smallest holding a point decides, as for the guards.
				const RoomBox& room = rooms[i];
				const glm::vec3 offset = -(room.ToLocal * room.Center);
				GPU::Room& gpu = Rooms.emplace_back();
				gpu.Row0 = glm::vec4(room.ToLocal[0][0], room.ToLocal[1][0], room.ToLocal[2][0], offset.x);
				gpu.Row1 = glm::vec4(room.ToLocal[0][1], room.ToLocal[1][1], room.ToLocal[2][1], offset.y);
				gpu.Row2 = glm::vec4(room.ToLocal[0][2], room.ToLocal[1][2], room.ToLocal[2][2], offset.z);
				gpu.HalfExtents = glm::vec4(room.HalfExtents, room.SkyLight);
				gpu.Grime = glm::vec4(room.Grime, room.GrimeReach, 0.0f, 0.0f);
				gpu.Fill = glm::vec4(room.Fill, 0.0f);
				grids.push_back(room.Probes);
			}
		}
		PlaceBounceProbes(std::move(grids));
		// Decals (DecalUtils.h): laid over the albedo, as for the guards.
		Decals.clear();
		std::vector<std::pair<glm::vec3, glm::vec3>> decalBounds;
		for (const DecalBox& decal : GatherDecals(scene, camera.Position))
		{
			const glm::vec3 offset = -(decal.ToLocal * decal.Center);
			GPU::Decal& gpu = Decals.emplace_back();
			gpu.Row0 = glm::vec4(decal.ToLocal[0][0], decal.ToLocal[1][0], decal.ToLocal[2][0], offset.x);
			gpu.Row1 = glm::vec4(decal.ToLocal[0][1], decal.ToLocal[1][1], decal.ToLocal[2][1], offset.y);
			gpu.Row2 = glm::vec4(decal.ToLocal[0][2], decal.ToLocal[1][2], decal.ToLocal[2][2], offset.z);
			gpu.HalfExtents = glm::vec4(decal.HalfExtents, decal.Softness);
			gpu.Color = glm::vec4(decal.Color, decal.Strength);
			gpu.Params = glm::vec4(decal.Breakup, decal.NoiseScale, decal.Wetness, decal.Puddles);
			// The decal's world bounds, for the draws' masks.
			const glm::mat3 toWorld = glm::transpose(decal.ToLocal);
			const glm::vec3 reach = glm::abs(toWorld[0]) * decal.HalfExtents.x + glm::abs(toWorld[1]) * decal.HalfExtents.y +
									glm::abs(toWorld[2]) * decal.HalfExtents.z;
			decalBounds.emplace_back(decal.Center - reach, decal.Center + reach);
		}
		// Each draw lists the decals its bounds meet: a pixel looks at those only.
		for (DrawItem& draw : Draws)
		{
			draw.Constants.DecalMask = glm::uvec2(0u);
			draw.Constants.TextureFlags &= ~static_cast<uint32_t>(GPU::AllDecals);
			if (!draw.TakesDecals || decalBounds.empty())
				continue;
			const auto [lo, hi] = WorldBounds(draw);
			for (size_t i = 0; i < decalBounds.size(); i++)
			{
				if (glm::any(glm::lessThan(hi, decalBounds[i].first)) || glm::any(glm::greaterThan(lo, decalBounds[i].second)))
					continue;
				if (i >= 64)
				{
					draw.Constants.TextureFlags |= GPU::AllDecals;
					break;
				}
				draw.Constants.DecalMask[static_cast<glm::length_t>(i / 32)] |= 1u << (i % 32);
			}
		}
		std::vector<bool> inRoom;
		auto setRoom = [&](const GPU::Light& gpu) {
			const std::optional<RoomBox> room = BoundingRoom(rooms, gpu.Position);
			inRoom.push_back(room.has_value());
			GPU::LightRoom& bound = LightRooms.emplace_back();
			if (!room)
				return;
			const glm::vec3 offset = -(room->ToLocal * room->Center);
			// Rows of ToLocal (glm is column-major: row r is (m[0][r], m[1][r], m[2][r])).
			bound.Row0 = glm::vec4(room->ToLocal[0][0], room->ToLocal[1][0], room->ToLocal[2][0], offset.x);
			bound.Row1 = glm::vec4(room->ToLocal[0][1], room->ToLocal[1][1], room->ToLocal[2][1], offset.y);
			bound.Row2 = glm::vec4(room->ToLocal[0][2], room->ToLocal[1][2], room->ToLocal[2][2], offset.z);
			bound.HalfExtents = glm::vec4(room->HalfExtents + RoomMargin, 1.0f);
		};
		inRoom.assign(Lights.size(), false);

		for (auto [handle, light] : registry.view<SpotLightComponent>().each())
		{
			if (!light.Enabled || Lights.size() >= GPU::MaxLights)
				continue;
			Entity entity(handle, &scene);
			if (fogActive && fog->IsHidden(entity))
				continue;
			GPU::Light gpu{};
			gpu.Type = GPU::LightSpot;
			gpu.Position = scene.GetWorldPosition(entity);
			gpu.Direction = glm::normalize(Math::Forward(scene.GetWorldRotation(entity)));
			gpu.Range = light.Range;
			gpu.Color = light.Color * light.Intensity;
			gpu.CosOuter = std::cos(glm::radians(light.OuterAngle));
			gpu.CosInner = std::cos(glm::radians(std::min(light.InnerAngle, light.OuterAngle)));
			gpu.ShadowIndex = -1;
			setRoom(gpu);
			if (light.CastShadows)
				spotCandidates.push_back({ Lights.size(), gpu.Position, gpu.Range });
			Lights.push_back(gpu);
			LightIds.push_back(static_cast<uint64_t>(entity.GetUUID()));
		}

		for (auto [handle, light] : registry.view<PointLightComponent>().each())
		{
			if (!light.Enabled || Lights.size() >= GPU::MaxLights)
				continue;
			Entity entity(handle, &scene);
			if (fogActive && fog->IsHidden(entity))
				continue;
			GPU::Light gpu{};
			gpu.Type = GPU::LightPoint;
			gpu.Position = scene.GetWorldPosition(entity);
			gpu.Range = light.Range;
			gpu.Color = light.Color * light.Intensity * LightUtils::Flicker(time, entity.GetUUID(), light.Flicker);
			gpu.CosOuter = LightUtils::ClampSourceRadius(light.SourceRadius);
			gpu.ShadowIndex = -1;
			setRoom(gpu);
			if (light.CastShadows)
				pointCandidates.push_back({ Lights.size(), gpu.Position, gpu.Range });
			else if (light.HighShadows && settings.HighShadows)
				highCandidates.push_back({ Lights.size(), gpu.Position, gpu.Range });
			Lights.push_back(gpu);
			LightIds.push_back(static_cast<uint64_t>(entity.GetUUID()));
		}

		// Lamps with CastShadows never light through walls: the ones whose light reaches the view get the shadow
		// maps, nearest first; the rest are left out of the picture (ShadowSlots.h).
		const Frustum frustum(camera.Projection * camera.View);
		const ShadowSlotAssignment spots = AssignShadowSlots(spotCandidates, frustum, camera.Position, GPU::MaxSpotShadows);
		ShadowSlotAssignment points = AssignShadowSlots(pointCandidates, frustum, camera.Position, GPU::MaxPointShadows);
		// The maps left go to the lamps that cast shadows on High only; those that find none shine unshadowed, as on Medium.
		const uint32_t mapsLeft = GPU::MaxPointShadows - static_cast<uint32_t>(points.Shadowed.size());
		for (size_t index : AssignShadowSlots(highCandidates, frustum, camera.Position, mapsLeft).Shadowed)
		{
			Lights[index].CosInner = 1.0f;
			points.Shadowed.push_back(index);
		}
		LeftOutLamps = 0;
		ShadowMaps = static_cast<uint32_t>(spots.Shadowed.size() + points.Shadowed.size());

		// The maps live in a cache between frames: a lamp keeps its slot while it keeps a map, and its map is drawn again
		// only when the lamp moved or a shadow caster in its reach changed (ShadowSlots.h).
		if (ShadowCacheScene != &scene || ShadowCacheAssets != AssetGeneration)
		{
			PointShadowCache.assign(GPU::MaxPointShadows, {});
			SpotShadowCache.assign(GPU::MaxSpotShadows, {});
			ShadowCacheScene = &scene;
			ShadowCacheAssets = AssetGeneration;
		}
		DrawBounds.clear();
		if (!spots.Shadowed.empty() || !points.Shadowed.empty())
		{
			DrawBounds.reserve(Draws.size());
			for (const DrawItem& draw : Draws)
				DrawBounds.push_back(WorldBounds(draw));
		}
		// Gives the lamps their slots and returns those whose map must be drawn this frame.
		auto useCache = [&](const ShadowSlotAssignment& assignment, std::vector<ShadowCacheSlot>& cache) {
			std::vector<uint64_t> lamps;
			for (size_t index : assignment.Shadowed)
				lamps.push_back(LightIds[index]);
			const std::vector<uint32_t> slots = AssignCacheSlots(lamps, cache, FrameIndex);
			struct Redraw
			{
				size_t Index; // the light
				uint32_t Slot;
				ShadowRefresh Refresh;
			};
			std::vector<Redraw> redraw;
			uint32_t refreshes = 0;
			for (size_t i = 0; i < assignment.Shadowed.size(); i++)
			{
				GPU::Light& light = Lights[assignment.Shadowed[i]];
				ShadowCacheSlot& slot = cache[slots[i]];
				light.ShadowIndex = static_cast<int32_t>(slots[i]);
				uint64_t pose = 1469598103934665603ull;
				HashBytes(pose, &light.Position, sizeof(light.Position));
				HashBytes(pose, &light.Direction, sizeof(light.Direction));
				HashBytes(pose, &light.Range, sizeof(light.Range));
				HashBytes(pose, &light.CosOuter, sizeof(light.CosOuter));
				const auto [still, moving] = ShadowCasters(light.Position, light.Range);
				// A lamp that moved is drawn whatever the budget; a change among the still casters waits for a frame or
				// two when MaxShadowRefreshes are spent (nearest lamps first); movers only need the copy.
				const bool sameLamp = slot.Pose == pose && slot.Pose != 0;
				const ShadowRefresh refresh = UpdateShadowSlot(slot, { pose, still, moving }, refreshes < MaxShadowRefreshes);
				if (refresh == ShadowRefresh::None)
					continue;
				if (refresh == ShadowRefresh::Full && sameLamp)
					refreshes++;
				redraw.push_back({ assignment.Shadowed[i], slots[i], refresh });
			}
			return redraw;
		};

		for (size_t index : spots.Shadowed)
		{
			GPU::Light& light = Lights[index];
			const glm::vec3 up = std::abs(light.Direction.y) > 0.99f ? glm::vec3(0, 0, 1) : glm::vec3(0, 1, 0);
			const float fov = std::min(2.0f * std::acos(std::clamp(light.CosOuter, -1.0f, 1.0f)) + glm::radians(4.0f), glm::radians(170.0f));
			light.ShadowViewProj = glm::perspectiveRH_ZO(fov, 1.0f, ShadowNearPlane, std::max(light.Range, ShadowNearPlane * 2.0f)) *
								   glm::lookAtRH(light.Position, light.Position + light.Direction, up);
		}
		for (const auto& [index, slot, refresh] : useCache(spots, SpotShadowCache))
			shadowViews.push_back({ Lights[index].ShadowViewProj, SpotFramebuffers[slot], SpotShadows, slot, settings.SpotShadowResolution,
				SpotStillFramebuffers[slot], SpotStillShadows, refresh, &SpotMovers[slot] });

		for (size_t index : points.Shadowed)
		{
			GPU::Light& light = Lights[index];
			light.ShadowNear = ShadowNearPlane;
			light.ShadowFar = std::max(light.Range, ShadowNearPlane * 2.0f);
		}
		for (const auto& [index, slot, refresh] : useCache(points, PointShadowCache))
		{
			const GPU::Light& light = Lights[index];
			for (uint32_t face = 0; face < 6; face++)
			{
				const uint32_t layer = slot * 6 + face;
				shadowViews.push_back({ CubeFaceViewProj(light.Position, face, light.ShadowNear, light.ShadowFar), PointFramebuffers[layer],
					PointShadows, layer, settings.PointShadowResolution, PointStillFramebuffers[layer], PointStillShadows, refresh,
					&PointMovers[layer] });
			}
		}

		// Drop the left-out lamps (the shadowed ones keep their slots; ShadowIndex travels with the light). A lamp in a
		// room stays when it reaches the view: its room keeps its light from going through the walls.
		std::vector<bool> leftOut(Lights.size(), false);
		auto leaveOut = [&](const ShadowSlotAssignment& assignment, const std::vector<ShadowCandidate>& candidates) {
			std::vector<bool> reaches(Lights.size(), false);
			for (const ShadowCandidate& candidate : candidates)
				reaches[candidate.LightIndex] = frustum.IntersectsSphere(candidate.Position, candidate.Range);
			for (size_t index : assignment.LeftOut)
			{
				if (inRoom[index] && reaches[index])
					continue;
				leftOut[index] = true;
				LeftOutLamps += reaches[index] ? 1 : 0;
			}
		};
		leaveOut(spots, spotCandidates);
		leaveOut(points, pointCandidates);
		size_t kept = 0;
		for (size_t i = 0; i < Lights.size(); i++)
		{
			if (!leftOut[i])
			{
				LightIds[kept] = LightIds[i];
				LightRooms[kept] = LightRooms[i];
				Lights[kept++] = Lights[i];
			}
		}
		Lights.resize(kept);
		LightIds.resize(kept);
		LightRooms.resize(kept);
	}

	void SceneRenderer::Impl::DrawFullscreen(nvrhi::IGraphicsPipeline* pipeline, nvrhi::IFramebuffer* framebuffer, nvrhi::IBindingSet* set,
		const GPU::PostConstants& constants, uint32_t width, uint32_t height)
	{
		nvrhi::GraphicsState state;
		state.pipeline = pipeline;
		state.framebuffer = framebuffer;
		state.viewport = FullViewport(width, height);
		state.bindings = { set };
		CommandList->setGraphicsState(state);
		CommandList->setPushConstants(&constants, sizeof(constants));
		CommandList->draw(nvrhi::DrawArguments().setVertexCount(3));
	}

	// ------------------------------------------------------------------------------------------
	// SceneRenderer
	// ------------------------------------------------------------------------------------------

	SceneRenderer::SceneRenderer(RenderDevice& device, const SceneRendererSettings& settings)
		: m_Impl(CreateScope<Impl>()), m_Settings(settings)
	{
		Impl& impl = *m_Impl;
		impl.Device = device.GetDevice();
		impl.Cache = CreateScope<GpuResourceCache>(impl.Device);
		impl.CommandList = impl.Device->createCommandList();

		impl.CommandList->open();
		impl.Cache->CreateDefaults(impl.CommandList);
		impl.CommandList->close();
		impl.Device->executeCommandList(impl.CommandList);

		impl.CreateShadersAndLayouts();
		impl.CreatePipelines();
		impl.CreateShadowMaps(m_Settings);
		impl.CreateBRDFLut();
		impl.CreateFogVolumes(m_Settings);
		SetViewportSize(1280, 720);
	}

	void SceneRenderer::SetQuality(RenderQuality quality)
	{
		if (quality == m_Settings.Quality)
			return;
		ApplyRenderQuality(quality, m_Settings);
		Impl& impl = *m_Impl;
		impl.Device->waitForIdle();
		impl.CreateShadowMaps(m_Settings);
		impl.CreateFogVolumes(m_Settings);
		impl.ShadowCacheScene = nullptr; // every lamp's map is drawn again
		impl.FogHistoryValid = false;
		impl.HistoryValid = false;
		impl.PostSets.clear();
		impl.ViewSetDirty = true;
		PN_CORE_INFO("Picture quality: {}", RenderQualityName(quality));
	}

	SceneRenderer::~SceneRenderer()
	{
		if (m_Impl && m_Impl->Device)
			m_Impl->Device->waitForIdle();
	}

	void SceneRenderer::SetViewportSize(uint32_t width, uint32_t height)
	{
		width = std::max(width, 1u);
		height = std::max(height, 1u);
		if (width == m_Width && height == m_Height)
			return;
		m_Width = width;
		m_Height = height;
		CreateTargets();
	}

	glm::uvec2 SceneRenderer::DesiredRenderSize() const
	{
		return ScaledRenderSize(m_Width, m_Height, m_Settings.TemporalAA ? m_Settings.SceneScale : 1.0f);
	}

	void SceneRenderer::CreateTargets()
	{
		const glm::uvec2 size = DesiredRenderSize();
		m_Impl->Device->waitForIdle();
		m_RenderWidth = size.x;
		m_RenderHeight = size.y;
		m_Impl->CreateTargets(m_Width, m_Height, size.x, size.y, m_Output);
	}

	void SceneRenderer::Render(Scene& scene, const RenderCamera& camera)
	{
		Impl& impl = *m_Impl;
		nvrhi::ICommandList* commandList = impl.CommandList;
		m_Statistics = {};

		// The scene's size follows the settings (a quality level, a debug switch): its targets are made again.
		if (const glm::uvec2 size = DesiredRenderSize(); size != GetRenderSize())
			CreateTargets();

		// Assets reloaded on disk: drop GPU copies whose CPU source is gone.
		if (impl.AssetGeneration != AssetManager::GetGeneration())
		{
			impl.AssetGeneration = AssetManager::GetGeneration();
			impl.Device->waitForIdle();
			impl.MaterialSets.clear();
			impl.PostSets.clear(); // HUD pictures are bound through them
			impl.SkinInstances.clear();
			impl.MeshLevels.clear();
			impl.CutoutSets.clear();
			impl.Cache->CollectGarbage();
		}

		impl.CollectGpuTimers();
		commandList->open();
		Impl::GpuTimer* gpuTimer = impl.NextGpuTimer();
		if (gpuTimer)
			commandList->beginTimerQuery(gpuTimer->Whole);
		// Times the passes one after another: each begins where the last one ended.
		std::optional<GpuPass> timedPass;
		auto beginPass = [&](GpuPass pass) {
			if (!gpuTimer)
				return;
			if (timedPass)
				commandList->endTimerQuery(gpuTimer->Passes[static_cast<size_t>(*timedPass)]);
			commandList->beginTimerQuery(gpuTimer->Passes[static_cast<size_t>(pass)]);
			timedPass = pass;
		};

		Entity environmentEntity = scene.GetEnvironmentEntity();
		const EnvironmentComponent defaults;
		// With the look of the place the camera is in (LookUtils.h).
		const EnvironmentComponent environment =
			LookFrom(scene, camera.Position, environmentEntity ? environmentEntity.GetComponent<EnvironmentComponent>() : defaults);
		impl.UpdateEnvironment(environmentEntity ? &environment : nullptr);

		impl.FrameIndex++;
		impl.StillLayers = m_Settings.ShadowStillLayers;
		impl.Instancing = m_Settings.Instancing;
		impl.Lods = m_Settings.LevelsOfDetail ? std::optional<LodThresholds>(m_Settings.Lods) : std::nullopt;
		impl.Cache->SetCompression(m_Settings.TextureCompression);
		impl.CollectDraws(scene, camera, m_Statistics);
		impl.RunSkinning();
		std::vector<ShadowView> shadowViews;
		impl.CollectLights(scene, camera, m_Settings, shadowViews);
		m_Statistics.Lights = static_cast<uint32_t>(impl.Lights.size());
		m_Statistics.ShadowViews = static_cast<uint32_t>(
			std::count_if(shadowViews.begin(), shadowViews.end(), [](const ShadowView& shadow) { return shadow.Refresh == ShadowRefresh::Full; }));
		m_Statistics.LeftOutLamps = impl.LeftOutLamps;
		m_Statistics.ShadowMaps = impl.ShadowMaps;

		// View constants
		GPU::ViewConstants& view = impl.View;
		// Temporal anti-aliasing: the history carries over while the scene, the picture's size and the camera's place
		// do (a cut drops it); with it, the camera moves by this frame's sub-pixel jitter. Without it the frame is drawn
		// unjittered and stands alone.
		const bool temporal = m_Settings.TemporalAA;
		const bool cameraCut = glm::distance(camera.Position, impl.PrevCameraPosition) > TemporalCutDistance;
		const bool temporalHistory = temporal && impl.HistoryValid && impl.HistoryScene == &scene && !cameraCut;
		const bool upscale = m_RenderWidth != m_Width || m_RenderHeight != m_Height; // only with the temporal anti-aliasing
		const glm::vec2 jitterPixels = temporalHistory
			? TemporalJitter(impl.JitterIndex++, TemporalJitterPhaseCount(upscale ? m_Settings.SceneScale : 1.0f))
			: glm::vec2(0.0f);
		const glm::mat4 projection = JitterProjection(camera.Projection, jitterPixels, m_RenderWidth, m_RenderHeight);
		view.View = camera.View;
		view.Proj = projection;
		view.ViewProj = projection * camera.View;
		view.InvProj = glm::inverse(projection);
		view.InvViewProj = glm::inverse(view.ViewProj);
		view.Jitter = jitterPixels * glm::vec2(2.0f / static_cast<float>(m_RenderWidth), -2.0f / static_cast<float>(m_RenderHeight));
		view.ViewProjNoJitter = camera.Projection * camera.View;
		view.PrevViewProjNoJitter = temporalHistory ? impl.PrevViewProjNoJitter : view.ViewProjNoJitter;
		impl.PrevViewProjNoJitter = view.ViewProjNoJitter;
		impl.PrevCameraPosition = camera.Position;
		view.CameraPosition = camera.Position;
		view.Time = scene.GetTime();
		view.ViewportSize = glm::vec2(static_cast<float>(m_RenderWidth), static_cast<float>(m_RenderHeight));
		view.InvViewportSize = 1.0f / view.ViewportSize;
		view.OutputSize = glm::vec2(static_cast<float>(m_Width), static_cast<float>(m_Height));
		view.InvOutputSize = 1.0f / view.OutputSize;
		view.TextureDetail = view.ViewportSize.y * view.InvOutputSize.y;
		view.AmbientColor = environment.AmbientColor;
		view.EnvironmentIntensity = environment.EnvironmentIntensity;
		// Fog (Scene/FogUtils.h): volumetric when the environment asks for it and there is fog to light.
		const FogMedium fogMedium = FogMedium::FromScene(scene);
		const bool volumetricFog = environment.VolumetricFog && (fogMedium.Density > 0.0f || !fogMedium.Boxes.empty());
		const float fogDeltaTime = scene.GetTime() - impl.FogTime;
		const bool fogHistory = volumetricFog && impl.FogHistoryValid && impl.FogScene == &scene && fogDeltaTime >= 0.0f && fogDeltaTime <= 0.05f;
		view.FogColor = environment.FogColor;
		view.FogDensity = fogMedium.Density;
		view.FogHeight = fogMedium.Height;
		view.FogHeightFalloff = fogMedium.HeightFalloff;
		view.FogScattering = std::max(environment.FogScattering, 0.0f);
		view.FogAnisotropy = std::clamp(environment.FogAnisotropy, -0.95f, 0.95f);
		view.VolumetricFog = volumetricFog ? 1.0f : 0.0f;
		view.FogDistance = std::max(m_Settings.FogDistance, 1.0f);
		view.FogVolumeCount = static_cast<uint32_t>(std::min<size_t>(fogMedium.Boxes.size() + fogMedium.Clears.size(), GPU::MaxFogVolumes));
		// Without last frame's samples, sample every slice's middle (no noise to average away).
		view.FogJitter = fogHistory ? std::fmod(static_cast<float>(impl.FrameIndex) * 0.6180339f, 1.0f) : 0.5f;
		view.PrevViewProj = fogHistory ? impl.PrevViewProj : view.ViewProj;
		view.LightCount = static_cast<uint32_t>(impl.Lights.size());
		// Light culling: directional lights lead the list (CollectLights); the clusters list the others.
		uint32_t directional = 0;
		while (directional < impl.Lights.size() && impl.Lights[directional].Type == GPU::LightDirectional)
			directional++;
		view.DirectionalLightCount = directional;
		impl.ClusterGrid = m_Settings.LightCulling ? MakeLightClusterGrid(m_RenderWidth, m_RenderHeight, camera.Projection) : LightClusterGrid{};
		BuildLightClusters(impl.ClusterGrid, camera.View, camera.Projection, impl.Lights, impl.LightRooms, directional, impl.Rooms, impl.Clusters);
		view.RoomCount = static_cast<uint32_t>(impl.Rooms.size());
		view.DecalCount = static_cast<uint32_t>(impl.Decals.size());
		view.ClusterCountX = impl.ClusterGrid.CountX;
		view.ClusterCountY = impl.ClusterGrid.CountY;
		view.ClusterCountZ = impl.ClusterGrid.CountZ;
		view.ClusterTileSize = impl.ClusterGrid.TileSize;
		view.ClusterNear = impl.ClusterGrid.Near;
		view.ClusterScale = impl.ClusterGrid.Scale;
		m_Statistics.MostClusterLights = impl.ClusterGrid.CountX > 0 ? impl.Clusters.MostLights : view.LightCount - directional;
		view.HasEnvironment = impl.HasEnvironment ? 1u : 0u;
		view.SkyboxIntensity = environment.SkyboxIntensity;
		view.Exposure = environment.Exposure;
		view.PrefilteredMipCount = static_cast<float>(PrefilteredMips);
		view.SSAOEnabled = environment.SSAOEnabled ? 1.0f : 0.0f;
		view.SSAORadius = environment.SSAORadius;
		view.SSAOIntensity = environment.SSAOIntensity;
		view.SSAODirect = environment.SSAOEnabled ? std::clamp(environment.SSAODirect, 0.0f, 1.0f) : 0.0f;
		view.Wetness = std::clamp(Math::Finite(environment.Wetness, 0.0f), 0.0f, 1.0f);
		view.PuddleLevel = std::clamp(Math::Finite(environment.PuddleLevel, 0.0f), 0.0f, 1.0f);
		view.ContactShadowLength = std::clamp(Math::Finite(environment.ContactShadowLength, 0.0f), 0.0f, 2.0f);
		view.ContactShadowDistance = std::max(Math::Finite(environment.ContactShadowDistance, 0.0f), 0.0f);
		if (view.ContactShadowDistance <= 0.0f)
			view.ContactShadowLength = 0.0f;
		view.BloomIntensity = environment.BloomIntensity;
		if (view.DirectionalShadowIndex < 0.0f)
			view.CascadeCount = 1.0f;
		commandList->writeBuffer(impl.ViewBuffer, &view, sizeof(view));
		impl.UploadClusters(commandList);
		if (!impl.Lights.empty())
		{
			commandList->writeBuffer(impl.LightBuffer, impl.Lights.data(), impl.Lights.size() * sizeof(GPU::Light));
			commandList->writeBuffer(impl.LightRoomBuffer, impl.LightRooms.data(), impl.LightRooms.size() * sizeof(GPU::LightRoom));
		}

		// --- Shadows -----------------------------------------------------------------------
		beginPass(GpuPass::Shadows);
		// Which casters a pass draws: all of them, only the still ones (a lamp's still layer) or only the moving ones.
		enum class Casters
		{
			All,
			Still,
			Moving
		};
		// Every shadow view's casters are batched first, so their instances go up in one write before any is drawn.
		struct ShadowDraws
		{
			size_t First = 0; // into shadowBatches
			size_t Count = 0;
		};
		std::vector<MeshBatch> shadowBatches;
		std::vector<const DrawItem*> casterList;
		impl.ShadowInstances.clear();
		auto batchCasters = [&](const ShadowView& shadow, bool eyeMap, Casters casters) {
			const Frustum frustum(shadow.ViewProj);
			casterList.clear();
			for (const DrawItem& draw : impl.Draws)
			{
				if (!(eyeMap ? draw.SightBlocker : draw.CastShadows) || draw.Translucent)
					continue;
				if ((casters == Casters::Still && draw.Moving) || (casters == Casters::Moving && !draw.Moving))
					continue;
				if (frustum.IntersectsBox(draw.Bounds, draw.World))
					casterList.push_back(&draw);
			}
			const std::vector<MeshBatch> batches = impl.BatchShadowCasters(casterList);
			const ShadowDraws range{ shadowBatches.size(), batches.size() };
			shadowBatches.insert(shadowBatches.end(), batches.begin(), batches.end());
			return range;
		};
		struct ShadowJob
		{
			ShadowView View;
			ShadowDraws All, Still, Moving;
		};
		std::vector<ShadowJob> shadowJobs;
		auto planDepthView = [&](const ShadowView& shadow, bool eyeMap) {
			ShadowJob job{ shadow, {}, {}, {} };
			if (!shadow.StillTexture)
				job.All = batchCasters(shadow, eyeMap, Casters::All);
			else
			{
				if (shadow.Refresh == ShadowRefresh::Full)
					job.Still = batchCasters(shadow, eyeMap, Casters::Still);
				job.Moving = batchCasters(shadow, eyeMap, Casters::Moving);
			}
			shadowJobs.push_back(job);
		};
		for (const ShadowView& shadow : shadowViews)
			planDepthView(shadow, false);

		// Fog of war: the depth of the first wall in every direction from the player's eye.
		const FogOfWarSystem* fog = scene.IsRunning() ? scene.GetFogOfWarSystem() : nullptr;
		const std::optional<FogOfWarView> fogView = fog ? fog->GetView() : std::nullopt;
		const float eyeNear = ShadowNearPlane;
		const float eyeFar = fogView ? std::max(fogView->ViewDistance, 1.0f) : 1.0f;
		if (fogView)
		{
			for (uint32_t face = 0; face < 6; face++)
				planDepthView({ CubeFaceViewProj(fogView->Eye, face, eyeNear, eyeFar), impl.EyeFramebuffers[face], impl.EyeDepth, face,
								  m_Settings.EyeMapResolution },
					true);
		}

		impl.ReserveInstances(0, impl.ShadowInstances.size());
		if (!impl.ShadowInstances.empty())
			commandList->writeBuffer(impl.ShadowInstanceBuffer, impl.ShadowInstances.data(), impl.ShadowInstances.size() * sizeof(GPU::ShadowInstance));
		auto drawCasters = [&](const ShadowView& shadow, nvrhi::IFramebuffer* framebuffer, ShadowDraws draws) {
			GPU::ShadowConstants constants{};
			constants.ViewProj = shadow.ViewProj;
			for (size_t i = draws.First; i < draws.First + draws.Count; i++)
			{
				const MeshBatch& batch = shadowBatches[i];
				nvrhi::GraphicsState state;
				state.pipeline = batch.Draw->Cutout ? impl.ShadowCutoutPipeline : impl.ShadowPipeline;
				state.framebuffer = framebuffer;
				state.viewport = FullViewport(shadow.Resolution, shadow.Resolution);
				state.bindings = { impl.ShadowSet };
				if (batch.Draw->Cutout)
					state.bindings.push_back(impl.GetCutoutSet(batch.Draw->Albedo));
				state.vertexBuffers = { nvrhi::VertexBufferBinding().setBuffer(batch.Draw->VertexBuffer).setSlot(0).setOffset(0) };
				state.indexBuffer = nvrhi::IndexBufferBinding().setBuffer(batch.Draw->Mesh->IndexBuffer).setFormat(nvrhi::Format::R32_UINT).setOffset(0);
				commandList->setGraphicsState(state);
				constants.InstanceBase = batch.Base;
				commandList->setPushConstants(&constants, sizeof(constants));
				commandList->drawIndexed(nvrhi::DrawArguments()
						.setVertexCount(batch.IndexCount)
						.setInstanceCount(batch.Count)
						.setStartIndexLocation(batch.Draw->IndexOffset));
				m_Statistics.DrawCalls++;
			}
		};
		for (const ShadowJob& job : shadowJobs)
		{
			const ShadowView& shadow = job.View;
			const nvrhi::TextureSubresourceSet slice(0, 1, shadow.Slice, 1);
			if (!shadow.StillTexture)
			{
				commandList->clearDepthStencilTexture(shadow.Texture, slice, true, 1.0f, false, 0);
				drawCasters(shadow, shadow.Framebuffer, job.All);
				continue;
			}
			// A lamp's cached map: the still layer (drawn anew only when it changed), copied, the movers drawn over it.
			if (shadow.Refresh == ShadowRefresh::Full)
			{
				commandList->clearDepthStencilTexture(shadow.StillTexture, slice, true, 1.0f, false, 0);
				drawCasters(shadow, shadow.StillFramebuffer, job.Still);
			}
			// A face of the map nobody moves in, now or when it was last drawn, already shows its still layer.
			else if (job.Moving.Count == 0 && !*shadow.HasMovers)
				continue;
			else
				m_Statistics.ShadowCopies++;
			*shadow.HasMovers = job.Moving.Count > 0 ? 1 : 0;
			const nvrhi::TextureSlice layer = nvrhi::TextureSlice().setArraySlice(shadow.Slice);
			commandList->copyTexture(shadow.Texture, layer, shadow.StillTexture, layer);
			drawCasters(shadow, shadow.Framebuffer, job.Moving);
		}

		nvrhi::IBindingSet* viewSet = impl.GetViewSet();

		// --- Volumetric fog: light the froxels, then sum them along every view ray ---------------
		beginPass(GpuPass::Fog);
		if (volumetricFog)
		{
			std::vector<GPU::FogVolume> boxes;
			auto upload = [&boxes](const FogBox& box, bool clear) {
				if (boxes.size() >= GPU::MaxFogVolumes)
					return;
				const glm::mat3 toLocal = glm::mat3_cast(glm::inverse(box.Rotation));
				GPU::FogVolume gpu;
				gpu.CenterDensity = glm::vec4(box.Center, clear ? -1.0f : box.Density); // negative: a Clear volume
				gpu.HalfExtentsFade = glm::vec4(box.HalfExtents, box.EdgeFade);
				gpu.Row0 = glm::vec4(toLocal[0][0], toLocal[1][0], toLocal[2][0], box.Sphere ? 1.0f : 0.0f);
				gpu.Row1 = glm::vec4(toLocal[0][1], toLocal[1][1], toLocal[2][1], 0.0f);
				gpu.Row2 = glm::vec4(toLocal[0][2], toLocal[1][2], toLocal[2][2], 0.0f);
				gpu.ColorGlow = glm::vec4(box.Color, box.Glow);
				boxes.push_back(gpu);
			};
			for (const FogBox& box : fogMedium.Boxes)
				upload(box, false);
			for (const FogBox& box : fogMedium.Clears)
				upload(box, true);
			if (!boxes.empty())
				commandList->writeBuffer(impl.FogVolumeBuffer, boxes.data(), boxes.size() * sizeof(GPU::FogVolume));

			const uint32_t current = impl.FogCurrent;
			GPU::PostConstants scatter;
			scatter.Params0 = glm::vec4(fogHistory ? 0.85f : 0.0f, std::clamp(m_Settings.FogUnshadowedLight, 0.0f, 1.0f), 0.0f, 0.0f);
			commandList->setComputeState(
				nvrhi::ComputeState().setPipeline(impl.FogScatterPipeline).addBindingSet(viewSet).addBindingSet(impl.FogScatterSets[current]));
			commandList->setPushConstants(&scatter, sizeof(scatter));
			commandList->dispatch((m_Settings.FogGridWidth + 3) / 4, (m_Settings.FogGridHeight + 3) / 4, (m_Settings.FogGridDepth + 3) / 4);

			GPU::PostConstants integrate;
			integrate.Params0 = glm::vec4(view.FogDistance, 1.0f / camera.Projection[0][0], 1.0f / camera.Projection[1][1], 0.0f);
			commandList->setComputeState(nvrhi::ComputeState().setPipeline(impl.FogIntegratePipeline).addBindingSet(impl.FogIntegrateSets[current]));
			commandList->setPushConstants(&integrate, sizeof(integrate));
			commandList->dispatch((m_Settings.FogGridWidth + 7) / 8, (m_Settings.FogGridHeight + 7) / 8, 1);

			impl.FogCurrent = 1 - current;
			impl.FogHistoryValid = true;
			impl.FogScene = &scene;
			impl.FogTime = scene.GetTime();
			impl.PrevViewProj = view.ViewProj;
		}
		else
		{
			impl.FogHistoryValid = false;
		}

		// --- Camera-visible geometry -----------------------------------------------------------
		const Frustum cameraFrustum(view.ViewProj);
		std::vector<const DrawItem*> opaque, translucent;
		for (const DrawItem& draw : impl.Draws)
		{
			if (!cameraFrustum.IntersectsBox(draw.Bounds, draw.World))
			{
				m_Statistics.CulledObjects++;
				continue;
			}
			(draw.Translucent ? translucent : opaque).push_back(&draw);
		}
		std::sort(opaque.begin(), opaque.end(), [](const DrawItem* a, const DrawItem* b) { return a->CameraDistance < b->CameraDistance; });
		std::sort(translucent.begin(), translucent.end(), [](const DrawItem* a, const DrawItem* b) { return a->CameraDistance > b->CameraDistance; });

		// Copies of one mesh part with one set of textures are drawn together (instancing); each copy's world matrix and
		// material values come from the instance buffer. Translucent meshes stay one by one, back to front.
		impl.Instances.clear();
		const std::vector<MeshBatch> opaqueBatches = impl.BatchMeshes(opaque, true);
		const std::vector<MeshBatch> translucentBatches = impl.BatchMeshes(translucent, false);
		if (impl.Instances.size() > impl.InstanceCapacity)
		{
			impl.ReserveInstances(impl.Instances.size(), 0);
			viewSet = impl.GetViewSet(); // the view set holds the instance buffer
		}
		if (!impl.Instances.empty())
			commandList->writeBuffer(impl.InstanceBuffer, impl.Instances.data(), impl.Instances.size() * sizeof(GPU::DrawConstants));

		auto drawMeshes = [&](const std::vector<MeshBatch>& batches, nvrhi::IGraphicsPipeline* pipeline, nvrhi::IFramebuffer* framebuffer,
							  nvrhi::IGraphicsPipeline* cutoutPipeline = nullptr, nvrhi::IGraphicsPipeline* twoSidedPipeline = nullptr,
							  nvrhi::IBindingSet* bindings = nullptr) {
			for (const MeshBatch& batch : batches)
			{
				const DrawItem* draw = batch.Draw;
				nvrhi::GraphicsState state;
				state.pipeline = pipeline;
				if (draw->Cutout && cutoutPipeline)
					state.pipeline = cutoutPipeline;
				else if (draw->TwoSided && twoSidedPipeline)
					state.pipeline = twoSidedPipeline;
				state.framebuffer = framebuffer;
				state.viewport = FullViewport(m_RenderWidth, m_RenderHeight);
				state.bindings = { bindings ? bindings : viewSet, draw->MaterialSet };
				state.vertexBuffers = { nvrhi::VertexBufferBinding().setBuffer(draw->VertexBuffer).setSlot(0).setOffset(0) };
				state.indexBuffer = nvrhi::IndexBufferBinding().setBuffer(draw->Mesh->IndexBuffer).setFormat(nvrhi::Format::R32_UINT).setOffset(0);
				commandList->setGraphicsState(state);
				const GPU::InstanceConstants constants{ batch.Base };
				commandList->setPushConstants(&constants, sizeof(constants));
				commandList->drawIndexed(nvrhi::DrawArguments()
						.setVertexCount(draw->IndexCount)
						.setInstanceCount(batch.Count)
						.setStartIndexLocation(draw->IndexOffset));
				m_Statistics.DrawCalls++;
				m_Statistics.Triangles += draw->IndexCount / 3 * batch.Count;
			}
		};

		// Prepass: depth + view-space normals.
		beginPass(GpuPass::Prepass);
		commandList->clearDepthStencilTexture(impl.Depth, nvrhi::AllSubresources, true, 1.0f, false, 0);
		commandList->clearTextureFloat(impl.Normals, nvrhi::AllSubresources, nvrhi::Color(0.5f, 0.5f, 1.0f, 0.0f));
		commandList->clearTextureFloat(impl.MotionVectors, nvrhi::AllSubresources, nvrhi::Color(NoMotion));
		drawMeshes(opaqueBatches, impl.PrepassPipeline, impl.PrepassFramebuffer, impl.PrepassCutoutPipeline, impl.PrepassTwoSidedPipeline,
			impl.GetViewSet(Impl::ViewSetKind::Prepass));

		// SSAO
		beginPass(GpuPass::SSAO);
		if (environment.SSAOEnabled)
		{
			GPU::PostConstants constants;
			constants.Params0 = glm::vec4(std::max(environment.SSAORadius, 0.01f), std::max(environment.SSAOIntensity, 0.0f), 0.02f,
				std::clamp(environment.SSAOFineRadius, 0.0f, environment.SSAORadius));
			impl.DrawFullscreen(impl.SSAOPipeline, impl.AOFramebuffer, impl.GetPostSet({ impl.Depth }, { impl.Normals }), constants, m_RenderWidth, m_RenderHeight);
			GPU::PostConstants blur;
			blur.Params0 = glm::vec4(1.0f / static_cast<float>(m_RenderWidth), 0.0f, 0.0f, 0.0f);
			impl.DrawFullscreen(impl.SSAOBlurPipeline, impl.AOTempFramebuffer, impl.GetPostSet({ impl.Depth }, { impl.Normals }, { impl.AO }), blur, m_RenderWidth, m_RenderHeight);
			blur.Params0 = glm::vec4(0.0f, 1.0f / static_cast<float>(m_RenderHeight), 0.0f, 0.0f);
			impl.DrawFullscreen(impl.SSAOBlurPipeline, impl.AOFramebuffer, impl.GetPostSet({ impl.Depth }, { impl.Normals }, { impl.AOTemp }), blur, m_RenderWidth, m_RenderHeight);
		}
		else
		{
			commandList->clearTextureFloat(impl.AO, nvrhi::AllSubresources, nvrhi::Color(1.0f));
		}
		// Contact shadows (ContactShadow.hlsl), timed with the ambient occlusion: each pixel's strongest lamp, marched.
		if (impl.View.ContactShadowLength > 0.0f)
		{
			nvrhi::GraphicsState state;
			state.pipeline = impl.ContactShadowPipeline;
			state.framebuffer = impl.ContactShadowFramebuffer;
			state.viewport = FullViewport(std::max(m_RenderWidth / 2, 1u), std::max(m_RenderHeight / 2, 1u)); // half resolution
			state.bindings = { impl.GetViewSet(Impl::ViewSetKind::Contact) };
			commandList->setGraphicsState(state);
			commandList->draw(nvrhi::DrawArguments().setVertexCount(3));
		}

		// Lighting
		beginPass(GpuPass::Lighting);
		commandList->clearTextureFloat(impl.HDR, nvrhi::AllSubresources, nvrhi::Color(0.0f));
		drawMeshes(opaqueBatches, impl.ForwardPipeline, impl.ForwardFramebuffer, impl.ForwardCutoutPipeline, impl.ForwardTwoSidedPipeline);

		nvrhi::ITexture* skyCube = impl.HasEnvironment ? impl.EnvironmentCube.Get() : impl.Cache->GetBlackCubeTexture();
		impl.DrawFullscreen(impl.SkyPipeline, impl.ForwardFramebuffer,
			impl.GetPostSet({ skyCube }, { impl.FogIntegrated, -1, nvrhi::TextureDimension::Texture3D }), {}, m_RenderWidth, m_RenderHeight);

		drawMeshes(translucentBatches, impl.TranslucentPipeline, impl.ForwardFramebuffer);

		// Fire: additive layered billboards, depth-tested against the opaque scene. With the temporal anti-aliasing they are
		// drawn over its result instead (below): a flame changes every frame, and blended with the frames before it would
		// burn dimmer and smear.
		auto drawFlames = [&](nvrhi::IFramebuffer* framebuffer, uint32_t width, uint32_t height) {
			for (auto [handle, flame] : scene.GetRegistry().view<FlameComponent>().each())
			{
				if (!flame.Enabled || flame.Height <= 0.0f || flame.Intensity <= 0.0f)
					continue;
				Entity entity(handle, &scene);
				const glm::vec3 base = scene.GetWorldPosition(entity);
				const glm::vec3 scale(glm::length(glm::vec3(scene.GetWorldTransform(entity)[0])), glm::length(glm::vec3(scene.GetWorldTransform(entity)[1])), 1.0f);
				if (!cameraFrustum.IntersectsSphere(base + glm::vec3(0.0f, flame.Height * 0.5f, 0.0f), flame.Height + flame.Radius))
					continue;
				// Each flame gets its own phase so neighbouring torches never burn in sync.
				const float seed = static_cast<float>(static_cast<uint64_t>(entity.GetUUID()) % 997) * 0.731f;
				GPU::PostConstants constants;
				constants.Params0 = glm::vec4(base, flame.Height * scale.y);
				constants.Params1 = glm::vec4(flame.Radius * scale.x, flame.Intensity, (scene.IsRunning() ? scene.GetTime() : impl.Clock.Elapsed()) * flame.Speed + seed, seed);
				constants.Params2 = glm::vec4(flame.Color, 0.0f);
				nvrhi::GraphicsState state;
				state.pipeline = impl.FlamePipeline;
				state.framebuffer = framebuffer;
				state.viewport = FullViewport(width, height);
				state.bindings = { impl.GetPostSet() };
				commandList->setGraphicsState(state);
				commandList->setPushConstants(&constants, sizeof(constants));
				commandList->draw(nvrhi::DrawArguments().setVertexCount(6).setInstanceCount(3));
				m_Statistics.DrawCalls++;
			}
		};
		if (!temporal)
			drawFlames(impl.ForwardFramebuffer, m_RenderWidth, m_RenderHeight);

		// Smoke volumes (same extinction model as the perception system).
		for (auto [handle, smoke] : scene.GetRegistry().view<SmokeVolumeComponent>().each())
		{
			const glm::vec3 center = scene.GetWorldPosition(Entity(handle, &scene));
			// Temporary smoke billows in over half a second and thins out over the last third of its life.
			const float fade = scene.IsRunning() ? FogLifetimeFade(smoke.RuntimeAge, smoke.Lifetime) : 1.0f;
			GPU::PostConstants constants;
			constants.Params0 = glm::vec4(center, smoke.Radius);
			constants.Params1 = glm::vec4(smoke.Density, fade, 0.0f, 0.0f);
			impl.DrawFullscreen(impl.SmokePipeline, impl.HDRFramebuffer, impl.GetPostSet({ impl.Depth }), constants, m_RenderWidth, m_RenderHeight);
		}

		// --- Temporal anti-aliasing: this frame blended into the ones before (shaders/TemporalAA.hlsl) ------------------
		beginPass(GpuPass::Post);
		nvrhi::ITexture* picture = impl.HDR; // the lit scene the bloom and the tone curve read
		if (temporal)
		{
			const uint32_t next = impl.HistoryIndex ^ 1u;
			GPU::PostConstants constants;
			constants.Params0 = glm::vec4(temporalHistory ? 1.0f : 0.0f, TemporalNewFrameShare, 0.0f, 0.0f);
			// Written twice: into the history, and into the picture the fire is drawn over (kept out of the history).
			impl.DrawFullscreen(impl.TemporalResolvePipeline, impl.HistoryFramebuffers[next],
				impl.GetPostSet({ impl.HDR }, { impl.History[impl.HistoryIndex] }, { impl.MotionVectors }), constants, m_Width, m_Height);
			impl.HistoryIndex = next;
			impl.HistoryValid = true;
			impl.HistoryScene = &scene;
			if (upscale)
				impl.DrawFullscreen(impl.UpscaleDepthPipeline, impl.OutputDepthOnlyFramebuffer, impl.GetPostSet({ impl.Depth }), {}, m_Width, m_Height);
			drawFlames(impl.ResolvedFramebuffer, m_Width, m_Height);
			picture = impl.Resolved;
		}
		else
		{
			impl.HistoryValid = false;
		}

		// --- Fog of war mask: what the player's eye sees, softened at its edges ----------------
		if (fogView)
		{
			GPU::PostConstants constants;
			constants.Params0 = glm::vec4(fogView->Eye, fogView->HalfAngle);
			constants.Params1 = glm::vec4(fogView->Forward.x, fogView->Forward.z, fogView->EdgeSoftness, fogView->ViewDistance);
			constants.Params2 = glm::vec4(fogView->AwarenessRadius, eyeNear, eyeFar, 0.0f);
			constants.Params3 = glm::vec4(fogView->ConeOrigin.value_or(fogView->Eye), fogView->SeeOverHeight);
			impl.DrawFullscreen(impl.FogMaskPipeline, impl.FogMaskFramebuffer,
				impl.GetPostSet({ impl.Depth }, { impl.EyeDepth, -1, nvrhi::TextureDimension::TextureCube }, { impl.HDR },
					{ impl.FogIntegrated, -1, nvrhi::TextureDimension::Texture3D }),
				constants, m_RenderWidth, m_RenderHeight);
			// Depth-aware blur (the SSAO one), with wide steps: the edge of sight is a soft gradient.
			const float step = std::max(1.0f, static_cast<float>(m_RenderHeight) / 540.0f) * 2.0f;
			GPU::PostConstants blur;
			blur.Params0 = glm::vec4(step / static_cast<float>(m_RenderWidth), 0.0f, 0.0f, 0.0f);
			impl.DrawFullscreen(impl.SSAOBlurPipeline, impl.FogMaskTempFramebuffer, impl.GetPostSet({ impl.Depth }, { impl.Normals }, { impl.FogMask }), blur,
				m_RenderWidth, m_RenderHeight);
			blur.Params0 = glm::vec4(0.0f, step / static_cast<float>(m_RenderHeight), 0.0f, 0.0f);
			impl.DrawFullscreen(impl.SSAOBlurPipeline, impl.FogMaskFramebuffer, impl.GetPostSet({ impl.Depth }, { impl.Normals }, { impl.FogMaskTemp }), blur,
				m_RenderWidth, m_RenderHeight);
		}

		// --- Bloom ---------------------------------------------------------------------------
		{
			const uint32_t bloomWidth = std::max(m_Width / 2, 1u), bloomHeight = std::max(m_Height / 2, 1u);
			GPU::PostConstants constants;
			constants.Params0 = glm::vec4(1.0f / static_cast<float>(m_Width), 1.0f / static_cast<float>(m_Height), 0.0f, 0.0f);
			impl.DrawFullscreen(impl.BloomDownPipeline, impl.BloomFramebuffers[0], impl.GetPostSet({ picture }), constants, bloomWidth, bloomHeight);
			for (uint32_t mip = 1; mip < impl.BloomMips; mip++)
			{
				const uint32_t sourceWidth = std::max(bloomWidth >> (mip - 1), 1u), sourceHeight = std::max(bloomHeight >> (mip - 1), 1u);
				constants.Params0 = glm::vec4(1.0f / static_cast<float>(sourceWidth), 1.0f / static_cast<float>(sourceHeight), 0.0f, 0.0f);
				impl.DrawFullscreen(impl.BloomDownPipeline, impl.BloomFramebuffers[mip],
					impl.GetPostSet({ impl.Bloom, static_cast<int>(mip - 1) }), constants, std::max(bloomWidth >> mip, 1u), std::max(bloomHeight >> mip, 1u));
			}
			for (uint32_t mip = impl.BloomMips - 1; mip > 0; mip--)
			{
				const uint32_t sourceWidth = std::max(bloomWidth >> mip, 1u), sourceHeight = std::max(bloomHeight >> mip, 1u);
				constants.Params0 = glm::vec4(1.0f / static_cast<float>(sourceWidth), 1.0f / static_cast<float>(sourceHeight), 0.0f, 0.0f);
				impl.DrawFullscreen(impl.BloomUpPipeline, impl.BloomFramebuffers[mip - 1], impl.GetPostSet({ impl.Bloom, static_cast<int>(mip) }),
					constants, std::max(bloomWidth >> (mip - 1), 1u), std::max(bloomHeight >> (mip - 1), 1u));
			}
		}

		// --- Tonemap -------------------------------------------------------------------------
		{
			GPU::PostConstants constants;
			if (fogView)
				constants.Params0 = glm::vec4(1.0f, fogView->Brightness, fogView->Saturation, 0.0f);
			// Colour grading (EnvironmentComponent).
			// A value that is not a number (a script's 0/0) is the neutral one, not a black or broken picture.
			constants.Params1 = glm::vec4(glm::max(Math::Finite(environment.ShadowTint, glm::vec3(1.0f)), glm::vec3(0.0f)),
				std::max(Math::Finite(environment.Saturation, 1.0f), 0.0f));
			constants.Params2 = glm::vec4(glm::max(Math::Finite(environment.HighlightTint, glm::vec3(1.0f)), glm::vec3(0.0f)),
				std::clamp(Math::Finite(environment.Contrast, 1.0f), 0.25f, 4.0f));
			constants.Params3 = glm::vec4(std::clamp(Math::Finite(environment.Vignette, 0.0f), 0.0f, 1.0f),
				std::clamp(Math::Finite(environment.Grain, 0.0f), 0.0f, 1.0f), std::max(Math::Finite(environment.BlackFloor, 0.0f), 0.0f), 0.0f);
			// The temporal anti-aliasing smooths the edges already.
			const bool smooth = m_Settings.EdgeSmoothing && !temporal;
			impl.DrawFullscreen(impl.TonemapPipeline, smooth ? impl.GradedFramebuffer : impl.OutputFramebuffer,
				impl.GetPostSet({ picture }, { impl.Bloom, 0 }, { impl.FogMask }), constants, m_Width, m_Height);
			if (smooth)
				impl.DrawFullscreen(impl.EdgeSmoothPipeline, impl.OutputFramebuffer, impl.GetPostSet({ impl.Graded }), {}, m_Width, m_Height);
		}

		// --- Debug lines and HUD -------------------------------------------------------------------
		std::vector<GPU::OverlayVertex> hud, world;
		// The pixel HUD in draws: consecutive quads sharing a picture (or none: flat rectangles and text) go together.
		struct HudBatch
		{
			size_t First = 0, Count = 0;
			nvrhi::ITexture* Image = nullptr;
		};
		std::vector<HudBatch> hudBatches;
		auto hudQuad = [&](const glm::vec2& min, const glm::vec2& max, const glm::vec4& color, const glm::vec2& uvMin, const glm::vec2& uvMax,
						   nvrhi::ITexture* image) {
			if (hudBatches.empty() || hudBatches.back().Image != image)
				hudBatches.push_back({ hud.size(), 0, image });
			const GPU::OverlayVertex a{ glm::vec3(min, 0.0f), color, uvMin };
			const GPU::OverlayVertex b{ glm::vec3(max.x, min.y, 0.0f), color, { uvMax.x, uvMin.y } };
			const GPU::OverlayVertex c{ glm::vec3(max, 0.0f), color, uvMax };
			const GPU::OverlayVertex d{ glm::vec3(min.x, max.y, 0.0f), color, { uvMin.x, uvMax.y } };
			for (const GPU::OverlayVertex& v : { a, b, c, a, c, d })
				hud.push_back(v);
			hudBatches.back().Count += 6;
		};
		if (m_Settings.DrawOverlay)
		{
			const OverlayList& overlay = scene.GetOverlay();
			// World-space HUD: quads facing the camera (its right and up axes), in metres.
			const glm::mat4 inverseView = glm::inverse(camera.View);
			const glm::vec3 right = glm::normalize(glm::vec3(inverseView[0]));
			const glm::vec3 up = glm::normalize(glm::vec3(inverseView[1]));
			auto worldQuad = [&](const glm::vec3& center, const glm::vec2& min, const glm::vec2& max, const glm::vec4& color) {
				// min/max in metres along right and down (text runs left to right, top to bottom).
				const glm::vec3 a = center + right * min.x - up * min.y, b = center + right * max.x - up * min.y;
				const glm::vec3 c = center + right * max.x - up * max.y, d = center + right * min.x - up * max.y;
				for (const glm::vec3& p : { a, b, c, a, c, d })
					world.push_back({ p, color });
			};
			const HudFont& font = HudFont::Get();
			// A letter facing the camera: min/max in metres along right and down, its corners in the font's atlas.
			auto worldLetter = [&](const glm::vec3& center, const glm::vec2& min, const glm::vec2& max, const HudFont::Quad& quad,
								   const glm::vec4& color) {
				const glm::vec3 a = center + right * min.x - up * min.y, b = center + right * max.x - up * min.y;
				const glm::vec3 c = center + right * max.x - up * max.y, d = center + right * min.x - up * max.y;
				const glm::vec2 ua = quad.UvMin, ub(quad.UvMax.x, quad.UvMin.y), uc = quad.UvMax, ud(quad.UvMin.x, quad.UvMax.y);
				world.push_back({ a, color, ua });
				world.push_back({ b, color, ub });
				world.push_back({ c, color, uc });
				world.push_back({ a, color, ua });
				world.push_back({ c, color, uc });
				world.push_back({ d, color, ud });
			};
			for (const OverlayWorldRect& rect : overlay.GetWorldRects())
				worldQuad(rect.Center, -rect.Size * 0.5f, rect.Size * 0.5f, rect.Color);
			// The pixel HUD is authored in logical pixels (OverlayScaleFor): larger on tall screens.
			const float uiScale = scene.GetUIScale();
			// Rectangles and pictures in the script's order; a flat rectangle's texture coordinates are negative (PSOverlay).
			for (const OverlayQuad& quad : overlay.GetQuads())
			{
				if (!quad.IsImage)
				{
					const OverlayRect& rect = overlay.GetRects()[quad.Index];
					hudQuad(rect.Position * uiScale, (rect.Position + rect.Size) * uiScale, rect.Color, glm::vec2(-1.0f), glm::vec2(-1.0f), nullptr);
					continue;
				}
				const OverlayImage& image = overlay.GetImages()[quad.Index];
				// Pictures are stored as authored (sRGB) and the output is display-encoded: uploaded as plain UNORM.
				if (nvrhi::ITexture* texture = impl.Cache->GetTexture(image.Texture, TextureUsage::Raw, commandList))
					hudQuad(image.Position * uiScale, (image.Position + image.Size) * uiScale, image.Color, image.UvMin, image.UvMax, texture);
			}
			for (const OverlayWorldText& text : overlay.GetWorldTexts())
			{
				// A capital is HudFont::CapHeight units tall: scaled to the requested height, centred on the point.
				const float scale = text.Height / HudFont::CapHeight;
				const glm::vec2 shift(font.Width(text.Text) * 0.5f, HudFont::CapHeight * 0.5f);
				for (const HudFont::Quad& quad : font.Layout(text.Text))
					worldLetter(text.Center, (quad.Min - shift) * scale, (quad.Max - shift) * scale, quad, text.Color);
			}
			for (const OverlayText& text : overlay.GetTexts())
			{
				for (const HudFont::Quad& quad : font.Layout(text.Text))
					hudQuad((text.Position + quad.Min * text.Scale) * uiScale, (text.Position + quad.Max * text.Scale) * uiScale, text.Color, quad.UvMin,
						quad.UvMax, nullptr);
			}
		}
		const std::vector<GPU::OverlayVertex>& lines = m_DebugDraw.GetVertices();
		const size_t overlayCount = hud.size() + world.size() + lines.size();
		if (overlayCount > 0)
		{
			if (overlayCount > impl.OverlayCapacity)
			{
				impl.OverlayCapacity = std::max<size_t>(overlayCount * 2, 4096);
				impl.OverlayBuffer = impl.Device->createBuffer(nvrhi::BufferDesc()
						.setByteSize(impl.OverlayCapacity * sizeof(GPU::OverlayVertex))
						.setIsVertexBuffer(true)
						.setInitialState(nvrhi::ResourceStates::VertexBuffer)
						.setKeepInitialState(true)
						.setDebugName("Overlay"));
			}
			if (!lines.empty())
				commandList->writeBuffer(impl.OverlayBuffer, lines.data(), lines.size() * sizeof(GPU::OverlayVertex), 0);
			if (!world.empty())
				commandList->writeBuffer(impl.OverlayBuffer, world.data(), world.size() * sizeof(GPU::OverlayVertex), lines.size() * sizeof(GPU::OverlayVertex));
			if (!hud.empty())
				commandList->writeBuffer(impl.OverlayBuffer, hud.data(), hud.size() * sizeof(GPU::OverlayVertex),
					(lines.size() + world.size()) * sizeof(GPU::OverlayVertex));

			// t0: the HUD font's distance field, t1: a picture (Effects.hlsl, PSOverlay; Params0.x = 1 draws the picture).
			nvrhi::ITexture* fontAtlas = impl.Cache->GetTexture(HudFont::Get().GetAtlas(), TextureUsage::Raw, commandList);
			auto drawOverlay = [&](nvrhi::IGraphicsPipeline* pipeline, nvrhi::IFramebuffer* framebuffer, size_t first, size_t count,
								   nvrhi::ITexture* image) {
				nvrhi::GraphicsState state;
				state.pipeline = pipeline;
				state.framebuffer = framebuffer;
				state.viewport = FullViewport(m_Width, m_Height);
				state.bindings = { impl.GetPostSet({ fontAtlas }, { image }) };
				state.vertexBuffers = { nvrhi::VertexBufferBinding().setBuffer(impl.OverlayBuffer).setSlot(0).setOffset(0) };
				commandList->setGraphicsState(state);
				GPU::PostConstants constants;
				constants.Params0.x = image ? 1.0f : 0.0f;
				commandList->setPushConstants(&constants, sizeof(constants));
				commandList->draw(nvrhi::DrawArguments().setVertexCount(static_cast<uint32_t>(count)).setStartVertexLocation(static_cast<uint32_t>(first)));
			};
			if (!lines.empty())
				drawOverlay(impl.Overlay3DPipeline, impl.OutputDepthFramebuffer, 0, lines.size(), nullptr);
			if (!world.empty())
				drawOverlay(impl.OverlayWorldPipeline, impl.OutputDepthFramebuffer, lines.size(), world.size(), nullptr);
			for (const HudBatch& batch : hudBatches)
				drawOverlay(impl.Overlay2DPipeline, impl.OutputFramebuffer, lines.size() + world.size() + batch.First, batch.Count, batch.Image);
		}
		m_DebugDraw.Clear();

		if (gpuTimer)
		{
			commandList->endTimerQuery(gpuTimer->Passes[static_cast<size_t>(GpuPass::Post)]);
			commandList->endTimerQuery(gpuTimer->Whole);
		}
		commandList->close();
		impl.Device->executeCommandList(commandList);
	}

	std::optional<float> SceneRenderer::GetGpuTimeMs() const { return m_Impl->GpuTimeMs; }

	std::optional<GpuPassTimes> SceneRenderer::GetGpuPassTimesMs() const { return m_Impl->GpuPassMs; }

	const char* GetGpuPassName(GpuPass pass)
	{
		switch (pass)
		{
			case GpuPass::Shadows: return "shadows";
			case GpuPass::Fog: return "fog";
			case GpuPass::Prepass: return "prepass";
			case GpuPass::SSAO: return "ssao";
			case GpuPass::Lighting: return "lighting";
			case GpuPass::Post: return "post";
			case GpuPass::Count: break;
		}
		return "?";
	}

	void SceneRenderer::Present(nvrhi::IFramebuffer* target)
	{
		if (!target)
			return;
		Impl& impl = *m_Impl;
		const nvrhi::FramebufferInfoEx& info = target->getFramebufferInfo();
		if (info.colorFormats.empty())
			return;
		const nvrhi::Format format = info.colorFormats[0];
		auto it = impl.BlitPipelines.find(format);
		if (it == impl.BlitPipelines.end())
		{
			nvrhi::GraphicsPipelineDesc desc;
			desc.VS = impl.FullscreenVS;
			desc.PS = impl.BlitPS;
			desc.renderState = MakeRenderState(false, false, nvrhi::ComparisonFunc::Always, nvrhi::RasterCullMode::None);
			desc.bindingLayouts = { impl.PostLayout };
			it = impl.BlitPipelines.emplace(format, impl.Device->createGraphicsPipeline(desc, nvrhi::FramebufferInfo().addColorFormat(format))).first;
		}

		impl.CommandList->open();
		// The view buffer is volatile: it must be written in every command list that reads it.
		impl.CommandList->writeBuffer(impl.ViewBuffer, &impl.View, sizeof(impl.View));
		impl.DrawFullscreen(it->second, target, impl.GetPostSet({ m_Output }), {}, info.width, info.height);
		impl.CommandList->close();
		impl.Device->executeCommandList(impl.CommandList);
	}

	bool SceneRenderer::ReadOutputPixels(std::vector<uint8_t>& pixels, uint32_t& width, uint32_t& height)
	{
		Impl& impl = *m_Impl;
		nvrhi::TextureDesc desc = m_Output->getDesc();
		desc.isRenderTarget = false;
		desc.initialState = nvrhi::ResourceStates::CopyDest;
		desc.keepInitialState = true;
		nvrhi::StagingTextureHandle staging = impl.Device->createStagingTexture(desc, nvrhi::CpuAccessMode::Read);
		if (!staging)
			return false;

		impl.CommandList->open();
		impl.CommandList->copyTexture(staging, nvrhi::TextureSlice(), m_Output, nvrhi::TextureSlice());
		impl.CommandList->close();
		impl.Device->executeCommandList(impl.CommandList);
		impl.Device->waitForIdle();

		size_t rowPitch = 0;
		const uint8_t* data = static_cast<const uint8_t*>(impl.Device->mapStagingTexture(staging, nvrhi::TextureSlice(), nvrhi::CpuAccessMode::Read, &rowPitch));
		if (!data)
			return false;
		width = desc.width;
		height = desc.height;
		pixels.resize(static_cast<size_t>(width) * height * 4);
		for (uint32_t y = 0; y < height; y++)
			std::memcpy(pixels.data() + static_cast<size_t>(y) * width * 4, data + y * rowPitch, static_cast<size_t>(width) * 4);
		impl.Device->unmapStagingTexture(staging);
		return true;
	}

	bool SceneRenderer::ReadFogVolume(std::vector<glm::vec4>& texels, glm::uvec3& size)
	{
		Impl& impl = *m_Impl;
		if (!impl.FogIntegrated)
			return false;
		nvrhi::TextureDesc desc = impl.FogIntegrated->getDesc();
		desc.isUAV = false;
		desc.initialState = nvrhi::ResourceStates::CopyDest;
		desc.keepInitialState = true;
		nvrhi::StagingTextureHandle staging = impl.Device->createStagingTexture(desc, nvrhi::CpuAccessMode::Read);
		if (!staging)
			return false;

		// One copy of the whole volume: the staging side takes it as one subresource (depth 1 in the slice
		// description, as NVRHI wants for a staging destination), slices laid one after another.
		nvrhi::TextureSlice destination;
		destination.depth = 1;
		impl.CommandList->open();
		impl.CommandList->copyTexture(staging, destination, impl.FogIntegrated, nvrhi::TextureSlice());
		impl.CommandList->close();
		impl.Device->executeCommandList(impl.CommandList);
		impl.Device->waitForIdle();

		size_t rowPitch = 0;
		const uint8_t* data = static_cast<const uint8_t*>(impl.Device->mapStagingTexture(staging, nvrhi::TextureSlice(), nvrhi::CpuAccessMode::Read, &rowPitch));
		if (!data)
			return false;
		size = glm::uvec3(desc.width, desc.height, desc.depth);
		texels.resize(static_cast<size_t>(size.x) * size.y * size.z);
		for (uint32_t z = 0; z < size.z; z++)
		{
			for (uint32_t y = 0; y < size.y; y++)
			{
				const uint16_t* row = reinterpret_cast<const uint16_t*>(data + (static_cast<size_t>(z) * size.y + y) * rowPitch);
				for (uint32_t x = 0; x < size.x; x++)
				{
					glm::vec4& texel = texels[(static_cast<size_t>(z) * size.y + y) * size.x + x];
					for (int c = 0; c < 4; c++)
						texel[c] = glm::unpackHalf1x16(row[x * 4 + c]);
				}
			}
		}
		impl.Device->unmapStagingTexture(staging);
		return true;
	}

	bool SceneRenderer::SaveScreenshot(const std::filesystem::path& path)
	{
		std::vector<uint8_t> pixels;
		uint32_t width = 0, height = 0;
		if (!ReadOutputPixels(pixels, width, height))
			return false;
		return TextureImporter::WritePNG(path, width, height, pixels.data(), width * 4);
	}

}
