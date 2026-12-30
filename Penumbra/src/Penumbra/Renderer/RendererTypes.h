#pragma once

#include <glm/glm.hpp>

#include <cstdint>

// C++ mirrors of the structures in Penumbra/shaders/Common.hlsli. Layouts are verified by the
// static_asserts below; change both sides together.

namespace Penumbra::GPU {

	constexpr uint32_t MaxCascades = 4;
	constexpr uint32_t MaxLights = 256;
	constexpr uint32_t MaxSpotShadows = 8;
	constexpr uint32_t MaxPointShadows = 32; // cube maps; the lamps reaching the view get them, nearest first, kept between frames
	constexpr uint32_t MaxFogVolumes = 32;

	constexpr uint32_t LightDirectional = 0;
	constexpr uint32_t LightPoint = 1;
	constexpr uint32_t LightSpot = 2;

	struct ViewConstants
	{
		glm::mat4 ViewProj;
		glm::mat4 View;
		glm::mat4 Proj;
		glm::mat4 InvProj;
		glm::mat4 InvViewProj;
		glm::mat4 CascadeViewProj[MaxCascades];
		glm::vec4 CascadeSplits;
		glm::vec3 CameraPosition;
		float Time;
		glm::vec2 ViewportSize;
		glm::vec2 InvViewportSize;
		glm::vec3 AmbientColor;
		float EnvironmentIntensity;
		glm::vec3 FogColor;
		float FogDensity;
		uint32_t LightCount;
		uint32_t HasEnvironment;
		float SkyboxIntensity;
		float Exposure;
		float ShadowSoftness;
		float CascadeCount;
		float PrefilteredMipCount;
		float SSAOEnabled;
		float SSAORadius;
		float SSAOIntensity;
		float BloomIntensity;
		float DirectionalShadowIndex;
		// Volumetric fog (shaders/Fog.hlsl): the environment's height fog and how the fog scatters light,
		// the froxel grid's reach and this frame's depth jitter, last frame's camera for reprojection.
		float FogHeight;
		float FogHeightFalloff;
		float FogScattering;
		float FogAnisotropy;
		float VolumetricFog;  // 1 when the froxel volume is valid this frame
		float FogDistance;    // the grid's far end (view depth, metres)
		uint32_t FogVolumeCount;
		float FogJitter;      // 0..1, the slice offset of this frame's samples
		glm::mat4 PrevViewProj;
		// Light culling (Renderer/LightClusters.h): the cluster grid (0 columns: no grid, every light everywhere) and
		// how many directional lights lead the light buffer (every pixel takes them; the clusters list the others).
		uint32_t ClusterCountX;
		uint32_t ClusterCountY;
		uint32_t ClusterCountZ;
		uint32_t DirectionalLightCount;
		float ClusterTileSize;
		float ClusterNear;
		float ClusterScale;
		uint32_t RoomCount; // rooms dimming the sky's light (g_Rooms)
		float SSAODirect;   // how much ambient occlusion also dims the lamps' light (EnvironmentComponent::SSAODirect)
		uint32_t DecalCount = 0; // g_Decals
		float Wetness = 0.0f;     // EnvironmentComponent::Wetness (Scene/WetnessUtils.h)
		float PuddleLevel = 0.0f; // EnvironmentComponent::PuddleLevel
		float ContactShadowLength = 0.0f;   // EnvironmentComponent::ContactShadowLength (0: off)
		float ContactShadowDistance = 0.0f; // EnvironmentComponent::ContactShadowDistance
		// Temporal anti-aliasing (shaders/TemporalAA.hlsl): this frame's sub-pixel offset of the projection, in clip
		// space (0, 0 without it), and the camera without that offset, now and last frame, for the motion vectors.
		glm::vec2 Jitter{ 0.0f };
		glm::mat4 ViewProjNoJitter{ 1.0f };
		glm::mat4 PrevViewProjNoJitter{ 1.0f };
		// Upscaling (docs/Rendering.md): the picture's size on screen. ViewportSize is the size the scene is drawn at,
		// smaller by SceneRendererSettings::SceneScale while the temporal anti-aliasing brings it up; else the same.
		glm::vec2 OutputSize{ 1.0f };
		glm::vec2 InvOutputSize{ 1.0f };
		float TextureDetail = 1.0f; // scales the texture gradients: mips picked for the output's pixels, not the drawn ones
		float UpscalePad[3] = {};
	};
	static_assert(sizeof(ViewConstants) == 1024, "ViewConstants must match Common.hlsli");

	// A local fog box or sphere (FogVolumeComponent) for shaders/Fog.hlsl: world to box space as rows of a rotation.
	struct FogVolume
	{
		glm::vec4 CenterDensity;     // xyz centre, w density (negative: a Clear volume, FogVolumeMode::Clear)
		glm::vec4 HalfExtentsFade;   // xyz half extents, w edge fade
		glm::vec4 Row0;              // w: 1 for a sphere (FogVolumeShape::Sphere)
		glm::vec4 Row1;
		glm::vec4 Row2;
		glm::vec4 ColorGlow;         // rgb colour, w glow
	};
	static_assert(sizeof(FogVolume) == 96, "FogVolume must match Fog.hlsl");

	struct Light
	{
		glm::vec3 Position;
		float Range;
		glm::vec3 Color;
		uint32_t Type;
		glm::vec3 Direction;
		float CosOuter; // point lights: SourceRadius (LightUtils.h)
		float CosInner; // point lights: 1 when the shadow map comes from HighShadows (the fog leaves it alone)
		int32_t ShadowIndex;
		float ShadowNear;
		float ShadowFar;
		glm::mat4 ShadowViewProj;
	};
	static_assert(sizeof(Light) == 128, "GPULight must match Common.hlsli");

	// The room a light lights (Scene/RoomUtils.h), beside it in a buffer of its own (read only by the pixels in the
	// light's range): world to the room's axes as rows (xyz), its centre folded into w, and its half extents plus
	// RoomMargin; HalfExtents.w 0: no room, the light lights wherever it reaches.
	struct LightRoom
	{
		glm::vec4 Row0{ 0.0f };
		glm::vec4 Row1{ 0.0f };
		glm::vec4 Row2{ 0.0f };
		glm::vec4 HalfExtents{ 0.0f };
	};
	static_assert(sizeof(LightRoom) == 64, "LightRoom must match Common.hlsli");

	// A room (Scene/RoomUtils.h) dimming the sky's ambient light inside it: world to its axes as rows (xyz), its centre
	// folded into w, its half extents (xyz) and SkyLight (w). The renderer's list is sorted smallest first.
	struct Room
	{
		glm::vec4 Row0{ 0.0f };
		glm::vec4 Row1{ 0.0f };
		glm::vec4 Row2{ 0.0f };
		glm::vec4 HalfExtents{ 0.0f };
		glm::vec4 Grime{ 0.0f }; // x RoomComponent::Grime, y GrimeReach
		glm::vec4 Fill{ 0.0f };  // rgb the bounce light's irradiance (RoomBox::Fill)
		// Its probes in g_BounceProbes (RoomBox::Probes): their count along each axis (w 1; 0: Fill everywhere) and
		// where they start (texels). The six ways a surface can face lie one after another along Y.
		glm::vec4 ProbeCount{ 0.0f };
		glm::vec4 ProbeOffset{ 0.0f };
	};
	static_assert(sizeof(Room) == 128, "Room must match Common.hlsli");

	// A decal (Scene/DecalUtils.h): world to its axes as rows, its centre folded into w.
	struct Decal
	{
		glm::vec4 Row0{ 0.0f };
		glm::vec4 Row1{ 0.0f };
		glm::vec4 Row2{ 0.0f };
		glm::vec4 HalfExtents{ 0.0f }; // xyz half extents, w Softness
		glm::vec4 Color{ 0.0f };       // rgb colour, w Strength
		glm::vec4 Params{ 0.0f };      // x Breakup, y NoiseScale, z Wetness, w Puddles
	};
	static_assert(sizeof(Decal) == 96, "Decal must match Common.hlsli");

	struct DrawConstants
	{
		glm::vec4 WorldRow0;
		glm::vec4 WorldRow1;
		glm::vec4 WorldRow2;
		glm::vec4 BaseColor;
		glm::vec3 Emissive;
		float Metallic;
		float Roughness;
		uint32_t TextureFlags;
		glm::vec2 UVScale{ 1.0f };  // MaterialComponent::UVScale (1 for glTF materials)
		glm::vec2 UVOffset{ 0.0f };
		float AlphaCutoff = 0.0f; // above 0: pixels whose alpha is below it are cut out (MaterialData::AlphaCutoff)
		float Parallax = 0.0f;    // MaterialComponent::Parallax (0 for glTF materials)
		// The decals whose box meets the draw's (bit i: g_Decals[i]); with AllDecals, every one (more than 64).
		glm::uvec2 DecalMask{ 0u };
		// This copy's variation (MeshComponent::Variation, Scene/VariationUtils.h): x Shade, y Warmth; 0, 0 none.
		glm::vec2 Variation{ 0.0f };
		// The world matrix last frame (rows, like WorldRow*): the motion vectors of a moving copy (TemporalAA.hlsl).
		glm::vec4 PrevWorldRow0;
		glm::vec4 PrevWorldRow1;
		glm::vec4 PrevWorldRow2;
		glm::vec4 Blackness{ 0.0f }; // x MeshComponent::Blackness
	};
	static_assert(sizeof(DrawConstants) == 192, "DrawConstants must match Common.hlsli");

	// A mesh draw's push constants: where its instances (DrawConstants) start in the frame's instance buffer.
	struct InstanceConstants
	{
		uint32_t InstanceBase = 0;
		uint32_t Padding[3] = {};
	};
	static_assert(sizeof(InstanceConstants) == 16, "InstanceConstants must match Common.hlsli");

	struct ShadowConstants
	{
		glm::mat4 ViewProj;
		uint32_t InstanceBase = 0; // where the draw's instances (ShadowInstance) start
		uint32_t Padding[3] = {};
	};
	static_assert(sizeof(ShadowConstants) == 80, "ShadowConstants must match Shadow.hlsl");

	// A shadow caster's affine world matrix, as rows, and for an alpha-tested one where its albedo is read and cut.
	struct ShadowInstance
	{
		glm::vec4 WorldRow0;
		glm::vec4 WorldRow1;
		glm::vec4 WorldRow2;
		glm::vec4 UVScaleOffset{ 1.0f, 1.0f, 0.0f, 0.0f }; // DrawConstants::UVScale, UVOffset
		glm::vec4 Cutout{ 1.0f, 0.0f, 0.0f, 0.0f };        // BaseColor's alpha, AlphaCutoff, 1 when it has an albedo texture
	};
	static_assert(sizeof(ShadowInstance) == 80, "ShadowInstance must match Shadow.hlsl");

	struct SkinningConstants
	{
		uint32_t VertexCount;
		uint32_t JointCount;
		uint32_t Padding[2];
	};
	static_assert(sizeof(SkinningConstants) == 16, "SkinningConstants must match Skinning.hlsl");

	struct PostConstants
	{
		glm::vec4 Params0{ 0.0f };
		glm::vec4 Params1{ 0.0f };
		glm::vec4 Params2{ 0.0f };
		glm::vec4 Params3{ 0.0f };
	};
	static_assert(sizeof(PostConstants) == 64, "PostConstants must match PostCommon.hlsli");

	struct IBLConstants
	{
		uint32_t FaceSize;
		float Roughness;
		float SourceMip;
		uint32_t SampleCount;
	};
	static_assert(sizeof(IBLConstants) == 16, "IBLConstants must match IBL.hlsl");

	// Debug lines, HUD rectangles and text. TexCoord: where a letter is in the HUD font's atlas (UI/HudFont.h); a
	// negative one draws the plain colour.
	struct OverlayVertex
	{
		glm::vec3 Position;
		glm::vec4 Color;
		glm::vec2 TexCoord{ -1.0f, -1.0f };
	};

	enum TextureFlag : uint32_t
	{
		HasAlbedo = 1u << 0,
		HasNormal = 1u << 1,
		HasMetallicRoughness = 1u << 2,
		HasEmissive = 1u << 3,
		AllDecals = 1u << 4, // more decals than DecalMask holds: every pixel looks at all of them
		Weathered = 1u << 5  // static: rain wets it (EnvironmentComponent::Wetness); characters are not
	};

	// Rows of the affine part of a glm (column-major) matrix, as consumed by WorldMatrix() in HLSL.
	inline void PackWorldRows(const glm::mat4& m, glm::vec4& row0, glm::vec4& row1, glm::vec4& row2)
	{
		row0 = glm::vec4(m[0][0], m[1][0], m[2][0], m[3][0]);
		row1 = glm::vec4(m[0][1], m[1][1], m[2][1], m[3][1]);
		row2 = glm::vec4(m[0][2], m[1][2], m[2][2], m[3][2]);
	}

}
