#ifndef PENUMBRA_COMMON_HLSLI
#define PENUMBRA_COMMON_HLSLI

// Push constants: root constants on D3D12, a push-constant block on Vulkan (SPIR-V).
#ifdef __spirv__
	#define PN_PUSH_CONSTANT [[vk::push_constant]]
#else
	#define PN_PUSH_CONSTANT
#endif

// Storage image formats: Vulkan needs the format of a written image declared; DXIL warns on the attribute.
#ifdef __spirv__
	#define PN_IMAGE_FORMAT_RGBA16F [[vk::image_format("rgba16f")]]
#else
	#define PN_IMAGE_FORMAT_RGBA16F
#endif

// Must match Penumbra/src/Penumbra/Renderer/RendererTypes.h exactly.

static const float PI = 3.14159265359;
static const uint MaxCascades = 4;

static const uint LightDirectional = 0;
static const uint LightPoint = 1;
static const uint LightSpot = 2;

struct ViewConstants
{
	float4x4 ViewProj;
	float4x4 View;
	float4x4 Proj;
	float4x4 InvProj;
	float4x4 InvViewProj;
	float4x4 CascadeViewProj[MaxCascades];
	float4 CascadeSplits;     // view-space distance where each cascade ends
	float3 CameraPosition;
	float Time;
	float2 ViewportSize;
	float2 InvViewportSize;
	float3 AmbientColor;
	float EnvironmentIntensity;
	float3 FogColor;
	float FogDensity;
	uint LightCount;
	uint HasEnvironment;
	float SkyboxIntensity;
	float Exposure;
	float ShadowSoftness;     // light size scale for PCSS
	float CascadeCount;
	float PrefilteredMipCount;
	float SSAOEnabled;
	float SSAORadius;
	float SSAOIntensity;
	float BloomIntensity;
	float DirectionalShadowIndex; // -1 when no directional shadow
	// Volumetric fog (Fog.hlsl)
	float FogHeight;
	float FogHeightFalloff;
	float FogScattering;
	float FogAnisotropy;
	float VolumetricFog;      // 1 when the froxel volume is valid this frame
	float FogDistance;        // the grid's far end (view depth, metres)
	uint FogVolumeCount;
	float FogJitter;
	float4x4 PrevViewProj;
	// Light culling (Renderer/LightClusters.h): the cluster grid (0 columns: no grid, every light everywhere) and how
	// many directional lights lead g_Lights (every pixel takes them; the clusters list the others).
	uint ClusterCountX;
	uint ClusterCountY;
	uint ClusterCountZ;
	uint DirectionalLightCount;
	float ClusterTileSize;
	float ClusterNear;
	float ClusterScale;
	uint RoomCount;           // rooms dimming the sky's light (g_Rooms)
	float SSAODirect;         // how much ambient occlusion also dims the lamps' light (0-1)
	uint DecalCount;          // g_Decals
	float Wetness;            // EnvironmentComponent::Wetness (Scene/WetnessUtils.h)
	float PuddleLevel;        // EnvironmentComponent::PuddleLevel
	float ContactShadowLength;   // EnvironmentComponent::ContactShadowLength (0: off)
	float ContactShadowDistance; // EnvironmentComponent::ContactShadowDistance
	float2 Jitter;            // temporal anti-aliasing: this frame's sub-pixel offset, clip space (0, 0 without it)
	float4x4 ViewProjNoJitter;     // the camera without that offset, now
	float4x4 PrevViewProjNoJitter; // and last frame (motion vectors)
	float2 OutputSize;        // the picture's size on screen; ViewportSize is the size the scene is drawn at (upscaling)
	float2 InvOutputSize;
	float TextureDetail;      // scales the texture gradients (Mesh.hlsl): mips for the output's pixels, not the drawn ones
	float3 UpscalePad;
};

struct GPULight
{
	float3 Position;
	float Range;
	float3 Color;            // colour * intensity
	uint Type;
	float3 Direction;
	float CosOuter;          // point lights: SourceRadius (Scene/LightUtils.h)
	float CosInner;          // point lights: 1 when the shadow map comes from HighShadows (the fog leaves it alone)
	int ShadowIndex;         // slice (spot) or cube index (point), -1 = no shadow
	float ShadowNear;
	float ShadowFar;
	float4x4 ShadowViewProj; // spot lights
};

// The room a light lights (Scene/RoomUtils.h), at the light's index in g_LightRooms.
struct GPULightRoom
{
	float4 Row0;        // world to room axes, the centre folded into w
	float4 Row1;
	float4 Row2;
	float4 HalfExtents; // xyz with RoomMargin added; w 0: no room
};

// A room dimming the sky's ambient light (RendererTypes.h GPU::Room); g_Rooms is sorted smallest first.
struct GPURoom
{
	float4 Row0;        // world to room axes, the centre folded into w
	float4 Row1;
	float4 Row2;
	float4 HalfExtents; // xyz half extents, w SkyLight
	float4 Grime;       // x Grime (0..1), y GrimeReach (m)
	float4 Fill;        // rgb the bounce light's irradiance
	float4 ProbeCount;  // xyz its probes in g_BounceProbes along each axis, w 1 (0: Fill everywhere)
	float4 ProbeOffset; // xyz where they start (texels)
};

// A decal (Scene/DecalUtils.h, RendererTypes.h GPU::Decal).
struct GPUDecal
{
	float4 Row0;        // world to decal axes, the centre folded into w
	float4 Row1;
	float4 Row2;
	float4 HalfExtents; // xyz half extents, w Softness
	float4 Color;       // rgb colour, w Strength
	float4 Params;      // x Breakup, y NoiseScale, z Wetness, w Puddles
};

// Per-instance data (ViewBindings' g_Instances): affine world matrix + material. Copies of one mesh with one set of
// textures are drawn together, each reading its own entry: InstanceConstants.InstanceBase + SV_InstanceID.
struct DrawConstants
{
	float4 WorldRow0;
	float4 WorldRow1;
	float4 WorldRow2;
	float4 BaseColor;
	float3 Emissive;
	float Metallic;
	float Roughness;
	uint TextureFlags;       // bit 0 albedo, 1 normal, 2 metallic-roughness, 3 emissive, 4 every decal (DecalMask full), 5 rain wets it
	float2 UVScale;          // texture coordinates = mesh UV * UVScale + UVOffset (MaterialComponent)
	float2 UVOffset;
	float AlphaCutoff;       // above 0: pixels whose alpha is below it are cut out (alpha-tested: leaves, grates)
	float Parallax;          // relief depth in texture repeats (MaterialComponent::Parallax; 0 flat)
	uint2 DecalMask;         // the decals meeting the draw (bit i: g_Decals[i]), unless TextureFlags bit 4 (all of them)
	float2 Variation;        // this copy's x Shade, y Warmth (MeshComponent::Variation, Scene/VariationUtils.h)
	float4 PrevWorldRow0;    // the world matrix last frame (motion vectors, TemporalAA.hlsl)
	float4 PrevWorldRow1;
	float4 PrevWorldRow2;
	float4 RimGlow;          // rgb a glow along the shape's edges (MeshComponent::RimGlow)
};

// Per-draw push constants: where the draw's instances start in g_Instances.
struct InstanceConstants
{
	uint InstanceBase;
	uint3 Padding;
};

float4x4 WorldMatrix(DrawConstants draw)
{
	return float4x4(draw.WorldRow0, draw.WorldRow1, draw.WorldRow2, float4(0, 0, 0, 1));
}

float4x4 PrevWorldMatrix(DrawConstants draw)
{
	return float4x4(draw.PrevWorldRow0, draw.PrevWorldRow1, draw.PrevWorldRow2, float4(0, 0, 0, 1));
}

// Cofactor matrix: transforms normals correctly under non-uniform scale (up to length).
float3x3 NormalMatrix(float4x4 world)
{
	float3 r0 = world[0].xyz;
	float3 r1 = world[1].xyz;
	float3 r2 = world[2].xyz;
	return float3x3(cross(r1, r2), cross(r2, r0), cross(r0, r1));
}

float3 ReconstructViewPosition(float2 uv, float depth, float4x4 invProj)
{
	float4 clip = float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, depth, 1.0);
	float4 view = mul(invProj, clip);
	return view.xyz / view.w;
}

float InterleavedGradientNoise(float2 pixel)
{
	return frac(52.9829189 * frac(dot(pixel, float2(0.06711056, 0.00583715))));
}

float Luminance(float3 color)
{
	return dot(color, float3(0.2126, 0.7152, 0.0722));
}

#endif
