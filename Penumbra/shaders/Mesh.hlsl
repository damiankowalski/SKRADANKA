#include "Lighting.hlsli"

// Space 1: per-draw material data (SceneRenderer::m_MaterialLayout): the textures, and where the instances start.
PN_PUSH_CONSTANT ConstantBuffer<InstanceConstants> g_Draw : register(b0, space1);
Texture2D<float4> g_AlbedoTexture : register(t0, space1);
Texture2D<float4> g_NormalTexture : register(t1, space1);
Texture2D<float4> g_MetallicRoughnessTexture : register(t2, space1);
Texture2D<float4> g_EmissiveTexture : register(t3, space1);

struct VertexInput
{
	float3 Position : POSITION;
	float3 Normal : NORMAL;
	float4 Tangent : TANGENT;
	float2 TexCoord : TEXCOORD0;
};

struct VertexOutput
{
	float4 Position : SV_Position;
	float3 WorldPosition : WORLD_POSITION;
	float3 Normal : NORMAL;
	float4 Tangent : TANGENT;
	float2 TexCoord : TEXCOORD0;
	nointerpolation uint Instance : INSTANCE; // index into g_Instances
	// Where the point is on screen now and was last frame, without the jitter (the prepass's motion vectors).
	float4 CurrentClip : CURRENT_CLIP;
	float4 PreviousClip : PREVIOUS_CLIP;
};

// The prepass and the lighting pass share this vertex shader so depths match exactly.
VertexOutput VSMain(VertexInput input, uint instanceId : SV_InstanceID)
{
	uint instance = g_Draw.InstanceBase + instanceId;
	float4x4 world = WorldMatrix(g_Instances[instance]);
	float3x3 normalMatrix = NormalMatrix(world);

	VertexOutput output;
	float4 worldPosition = mul(world, float4(input.Position, 1.0));
	output.Position = mul(g_View.ViewProj, worldPosition);
	output.WorldPosition = worldPosition.xyz;
	output.Normal = mul(normalMatrix, input.Normal);
	output.Tangent = float4(mul((float3x3)world, input.Tangent.xyz), input.Tangent.w);
	output.TexCoord = input.TexCoord;
	output.Instance = instance;
	output.CurrentClip = mul(g_View.ViewProjNoJitter, worldPosition);
	output.PreviousClip = mul(g_View.PrevViewProjNoJitter, mul(PrevWorldMatrix(g_Instances[instance]), float4(input.Position, 1.0)));
	return output;
}

struct SurfaceData
{
	float3 Albedo;
	float Alpha;
	float3 Normal;
	float Metallic;
	float Roughness;
	float3 Emissive;
	float3 GeometricNormal;
	float Height; // the relief: 0 a hollow, 1 its top (1 without relief)
};

// Parallax occlusion mapping (MaterialComponent::Parallax): walks the view ray down into the height field (the
// metallic-roughness texture's red channel, 1 the top) and returns where it meets it. V points to the eye, in the
// surface's tangent frame (x along T, y along B, z out). The gradients are the flat surface's, for the mips.
float2 ParallaxUV(float2 uv, float3 viewTangent, float depth, float2 dx, float2 dy, float distance)
{
	// Fades out with distance (no relief to see, and the steps cost), and at grazing angles walks more steps.
	float fade = saturate((9.0 - distance) / 3.0);
	if (fade <= 0.0 || viewTangent.z <= 0.0)
		return uv;
	float steps = lerp(16.0, 6.0, saturate(viewTangent.z)) * fade + 1.0;
	float layer = 1.0 / steps;
	// Down the ray: in texture space the image's v grows against the bitangent (glTF: v down the image, B up it).
	float2 step = float2(-viewTangent.x, viewTangent.y) / max(viewTangent.z, 0.15) * (depth * fade) * layer;
	float2 p = uv;
	float rayDepth = 0.0;
	float surfaceDepth = 1.0 - g_MetallicRoughnessTexture.SampleGrad(g_LinearWrap, p, dx, dy).r;
	float previousRay = 0.0, previousSurface = surfaceDepth;
	[loop] for (int i = 0; i < 32 && rayDepth < surfaceDepth; i++)
	{
		previousRay = rayDepth;
		previousSurface = surfaceDepth;
		p += step;
		rayDepth += layer;
		surfaceDepth = 1.0 - g_MetallicRoughnessTexture.SampleGrad(g_LinearWrap, p, dx, dy).r;
	}
	// Between the last step above the surface and the first below it.
	float before = previousSurface - previousRay, after = rayDepth - surfaceDepth;
	float t = after / max(after + before, 1e-5);
	return p - step * t;
}

// The ground after rain (EnvironmentComponent::Wetness): static surfaces darken as their pores fill (keep the
// darkening in step with WetAlbedo in Scene/WetnessUtils.h: the guards see the same wall) and glisten, most where they
// face up; puddles stand in the hollows of upward faces (their relief below PuddleLevel), mirror-smooth and flat.
static const float WetAlbedoFloor = 0.6;

// Water up to `level` in the relief of an upward face.
void StandWater(float level, float3 geometricNormal, float height, inout SurfaceData surface)
{
	const float puddle = saturate((level - height) / 0.08) * smoothstep(0.85, 0.97, saturate(geometricNormal.y));
	surface.Roughness = lerp(surface.Roughness, 0.1, puddle); // not a perfect mirror: a lamp (a point) keeps a glint
	surface.Normal = normalize(lerp(surface.Normal, geometricNormal, puddle));
}

void ApplyWetness(uint flags, float3 geometricNormal, float height, inout SurfaceData surface)
{
	if (!(flags & 32) || g_View.Wetness <= 0.0)
		return;
	const float wetness = saturate(g_View.Wetness);
	surface.Albedo *= 1.0 - (1.0 - WetAlbedoFloor) * wetness;
	const float up = saturate(geometricNormal.y);
	const float sheen = wetness * lerp(0.45, 1.0, up);
	surface.Roughness = lerp(surface.Roughness, min(surface.Roughness, 0.22), sheen);
	StandWater(g_View.PuddleLevel * wetness, geometricNormal, height, surface);
}

SurfaceData GetSurface(VertexOutput input, bool frontFace)
{
	SurfaceData surface;
	DrawConstants draw = g_Instances[input.Instance];
	// The material's tiling (MaterialComponent::UVScale, UVOffset) applies to every texture alike.
	float2 uv = input.TexCoord * draw.UVScale + draw.UVOffset;
	// Drawn small and brought up (upscaling), the textures keep the detail of the full-size picture.
	float2 dx = ddx(uv) * g_View.TextureDetail, dy = ddy(uv) * g_View.TextureDetail;

	float3 N = normalize(input.Normal);
	if (!frontFace)
		N = -N;
	const float3 geometricNormal = N;
	float3 T = normalize(input.Tangent.xyz - N * dot(input.Tangent.xyz, N));
	float3 B = cross(N, T) * input.Tangent.w;
	if (draw.Parallax > 0.0 && (draw.TextureFlags & 4))
	{
		float3 toEye = g_View.CameraPosition - input.WorldPosition;
		float distance = length(toEye);
		toEye /= max(distance, 1e-4);
		uv = ParallaxUV(uv, float3(dot(toEye, T), dot(toEye, B), dot(toEye, N)), draw.Parallax, dx, dy, distance);
	}

	float4 baseColor = draw.BaseColor;
	if (draw.TextureFlags & 1)
		baseColor *= g_AlbedoTexture.SampleGrad(g_LinearWrap, uv, dx, dy);
	surface.Albedo = baseColor.rgb;
	surface.Alpha = baseColor.a;

	if (draw.TextureFlags & 2)
	{
		// x and y only (BC5 keeps two channels): z is rebuilt, which also renormalizes a filtered or 8-bit normal.
		const float2 tangentXY = g_NormalTexture.SampleGrad(g_LinearWrap, uv, dx, dy).xy * 2.0 - 1.0;
		float3 tangentNormal = float3(tangentXY, sqrt(saturate(1.0 - dot(tangentXY, tangentXY))));
		N = normalize(tangentNormal.x * T + tangentNormal.y * B + tangentNormal.z * N);
	}
	surface.Normal = N;

	surface.Metallic = draw.Metallic;
	surface.Roughness = draw.Roughness;
	float height = 1.0; // no relief: no hollow for a puddle
	if (draw.TextureFlags & 4)
	{
		float4 mr = g_MetallicRoughnessTexture.SampleGrad(g_LinearWrap, uv, dx, dy);
		surface.Roughness *= mr.g;
		surface.Metallic *= mr.b;
		height = mr.r;
	}
	// This copy's shade and warmth (Scene/VariationUtils.h, VariationTint: change both or neither); a darker copy is a
	// grimier one, a little rougher too (the picture only: perception lights surfaces as matte).
	surface.Albedo *= (1.0 + draw.Variation.x) * float3(1.0 + draw.Variation.y, 1.0, 1.0 - draw.Variation.y);
	surface.Roughness -= draw.Variation.x * 0.5;
	surface.Roughness = clamp(surface.Roughness, 0.04, 1.0);
	ApplyWetness(draw.TextureFlags, geometricNormal, height, surface);
	surface.GeometricNormal = geometricNormal;
	surface.Height = height;

	surface.Emissive = draw.Emissive;
	if (draw.TextureFlags & 8)
		surface.Emissive *= g_EmissiveTexture.SampleGrad(g_LinearWrap, uv, dx, dy).rgb;
	return surface;
}

// Alpha-tested materials (ALPHA_TEST: leaves, grates): the pixels whose alpha is below the cutoff are cut out, in the
// prepass and the lighting pass alike, so the depth and the colour agree.
void ClipCutout(VertexOutput input)
{
#ifdef ALPHA_TEST
	DrawConstants draw = g_Instances[input.Instance];
	float alpha = draw.BaseColor.a;
	if (draw.TextureFlags & 1)
	{
		const float2 uv = input.TexCoord * draw.UVScale + draw.UVOffset;
		alpha *= g_AlbedoTexture.SampleGrad(g_LinearWrap, uv, ddx(uv) * g_View.TextureDetail, ddy(uv) * g_View.TextureDetail).a;
	}
	clip(alpha - draw.AlphaCutoff);
#endif
}

struct PrepassOutput
{
	float4 NormalDepth : SV_Target0;
	float2 Motion : SV_Target1; // how far the point moved on screen since last frame, in texture coordinates (now - then)
};

// Depth + view-space normal prepass (feeds SSAO), and the motion vectors (TemporalAA.hlsl).
PrepassOutput PSPrepass(VertexOutput input, bool frontFace : SV_IsFrontFace)
{
	ClipCutout(input);
	float3 N = normalize(input.Normal);
	if (!frontFace)
		N = -N;
	float3 viewNormal = normalize(mul((float3x3)g_View.View, N));
	// Alpha: the view depth (metres; 0 where nothing was drawn) for contact shadows (ContactShadow.hlsl), negative on
	// characters (no Weathered flag): they cast contact shadows but take none (their smooth low-poly curves would shade
	// themselves in speckles).
	float viewDepth = -mul(g_View.View, float4(input.WorldPosition, 1.0)).z;
	bool character = !(g_Instances[input.Instance].TextureFlags & 32);
	PrepassOutput output;
	output.NormalDepth = float4(viewNormal * 0.5 + 0.5, character ? -viewDepth : viewDepth);
	float2 now = input.CurrentClip.xy / input.CurrentClip.w;
	float2 then = input.PreviousClip.xy / max(input.PreviousClip.w, 1e-5);
	output.Motion = (now - then) * float2(0.5, -0.5);
	return output;
}

float4 PSForward(VertexOutput input, bool frontFace : SV_IsFrontFace) : SV_Target0
{
	ClipCutout(input);
	SurfaceData surface = GetSurface(input, frontFace);
	float3 V = g_View.CameraPosition - input.WorldPosition;
	float distance = length(V);
	V /= max(distance, 1e-4);
	float viewDepth = -mul(g_View.View, float4(input.WorldPosition, 1.0)).z;
	float noise = InterleavedGradientNoise(input.Position.xy);

	float ao = 1.0;
	if (g_View.SSAOEnabled > 0.5)
		ao = g_AmbientOcclusion.SampleLevel(g_PointClamp, input.Position.xy * g_View.InvViewportSize, 0);
	surface.Roughness = SpecularAntiAliasedRoughness(surface.Normal, surface.Roughness);
	surface.Albedo *= GrimeAt(input.WorldPosition);
	float water = 0.0;
	ApplyDecals(g_Instances[input.Instance], input.WorldPosition, surface.Albedo, surface.Roughness, water);
	if (water > 0.0)
		StandWater(water, surface.GeometricNormal, surface.Height, surface);

	// Lamps light creases less too (EnvironmentComponent::SSAODirect): a corner a torch reaches would otherwise be as
	// bright as the open wall beside it.
	float directOcclusion = lerp(1.0, ao, saturate(g_View.SSAODirect));
	float3 color = EvaluateLights(input.WorldPosition, surface.Normal, V, surface.Albedo, surface.Metallic, surface.Roughness, input.Position.xy, viewDepth, noise)
		* directOcclusion;
	float skyLight = SkyLightAt(input.Position.xy, viewDepth, input.WorldPosition);
	color += EvaluateAmbient(surface.Normal, V, surface.Albedo, surface.Metallic, surface.Roughness, ao, skyLight);
	// The room's bounce light (RoomComponent::Bounce): diffuse, darkened in creases as bounce light is.
	color += (1.0 - surface.Metallic) * surface.Albedo * FillAt(input.WorldPosition, surface.Normal) * (ao / PI);
	color += surface.Emissive;
	// Somebody whom the dark takes (MeshComponent::Blackness): all of him alike; only the fog in front of him is not his.
	color *= 1.0 - g_Instances[input.Instance].Blackness.x;
	color = ApplyFog(color, input.WorldPosition, input.Position.xy * g_View.InvViewportSize, viewDepth, g_FogVolume, g_LinearClamp);
	return float4(color, surface.Alpha);
}
