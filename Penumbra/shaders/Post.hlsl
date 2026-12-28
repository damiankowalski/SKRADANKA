#include "PostCommon.hlsli"
#include "Fog.hlsli"

// =============================================================================================
// Sky: environment cube map (or ambient colour) behind all geometry. Drawn at depth 1.
// =============================================================================================

TextureCube<float4> g_SkyCube : register(t0);
Texture3D<float4> g_SkyFog : register(t1); // the integrated volumetric fog (Fog.hlsli)

FullscreenOutput VSSky(uint vertexId : SV_VertexID)
{
	FullscreenOutput output = VSFullscreen(vertexId);
	output.Position.z = 1.0;
	return output;
}

float4 PSSky(FullscreenOutput input) : SV_Target0
{
	float4 clip = float4(input.TexCoord.x * 2.0 - 1.0, 1.0 - input.TexCoord.y * 2.0, 1.0, 1.0);
	float4 world = mul(g_View.InvViewProj, clip);
	float3 direction = normalize(world.xyz / world.w - g_View.CameraPosition);
	float3 color = g_View.HasEnvironment != 0 ? g_SkyCube.SampleLevel(g_LinearClamp, direction, 0).rgb : g_View.AmbientColor;
	color *= g_View.SkyboxIntensity;
	// The fog veils the sky as it would a wall 200 m away.
	float3 farPoint = g_View.CameraPosition + direction * 200.0;
	float viewDepth = -mul(g_View.View, float4(farPoint, 1.0)).z;
	return float4(ApplyFog(color, farPoint, input.TexCoord, viewDepth, g_SkyFog, g_LinearClamp), 1.0);
}

// =============================================================================================
// SSAO: normal-oriented hemisphere sampling on the prepass depth/normals, in two scales: the room's (corners, the space
// under a table) and the contacts' (a jug on a table, a beam on a wall), multiplied.
// Params0: x radius (m), y intensity, z bias, w the fine radius (m; 0 = one scale)
// =============================================================================================

Texture2D<float> g_Depth : register(t0);
Texture2D<float4> g_Normals : register(t1);

static const uint SSAOSamples = 12;

float3 HemisphereSample(uint index, float rotation)
{
	// Fibonacci spiral over the hemisphere, scaled so more samples sit near the centre.
	float i = (float)index + 0.5;
	float cosTheta = 1.0 - i / SSAOSamples;
	float sinTheta = sqrt(saturate(1.0 - cosTheta * cosTheta));
	float phi = i * 2.39996323 + rotation * 2.0 * PI;
	float scale = lerp(0.1, 1.0, (i / SSAOSamples) * (i / SSAOSamples));
	return float3(cos(phi) * sinTheta, sin(phi) * sinTheta, cosTheta) * scale;
}

// The share of the hemisphere of `radius` metres over the point that is open (1 = nothing near).
float Openness(float3 position, float3 normal, float3 tangent, float3 bitangent, float radius, float bias, float rotation)
{
	float occlusion = 0.0;
	[unroll] for (uint i = 0; i < SSAOSamples; i++)
	{
		float3 h = HemisphereSample(i, rotation);
		float3 samplePosition = position + (tangent * h.x + bitangent * h.y + normal * h.z) * radius;
		float4 clip = mul(g_View.Proj, float4(samplePosition, 1.0));
		float2 uv = float2(clip.x / clip.w * 0.5 + 0.5, 0.5 - clip.y / clip.w * 0.5);
		if (any(uv < 0.0) || any(uv > 1.0))
			continue;
		float sceneDepth = g_Depth.SampleLevel(g_PointClamp, uv, 0);
		float3 scenePosition = ReconstructViewPosition(uv, sceneDepth, g_View.InvProj);
		// View space looks down -Z: a larger z is closer to the camera.
		float occluded = scenePosition.z >= samplePosition.z + bias ? 1.0 : 0.0;
		float rangeCheck = smoothstep(0.0, 1.0, radius / max(abs(position.z - scenePosition.z), 1e-4));
		occlusion += occluded * rangeCheck;
	}
	return 1.0 - occlusion / SSAOSamples;
}

float PSSSAO(FullscreenOutput input) : SV_Target0
{
	float depth = g_Depth.SampleLevel(g_PointClamp, input.TexCoord, 0);
	if (depth >= 1.0)
		return 1.0;

	float3 position = ReconstructViewPosition(input.TexCoord, depth, g_View.InvProj);
	float3 normal = normalize(g_Normals.SampleLevel(g_PointClamp, input.TexCoord, 0).xyz * 2.0 - 1.0);
	float radius = g_Post.Params0.x;
	float bias = g_Post.Params0.z;
	float fineRadius = g_Post.Params0.w;

	float3 tangent = normalize(cross(normal, abs(normal.y) < 0.99 ? float3(0, 1, 0) : float3(1, 0, 0)));
	float3 bitangent = cross(normal, tangent);
	float rotation = InterleavedGradientNoise(input.Position.xy);

	float ao = Openness(position, normal, tangent, bitangent, radius, bias, rotation);
	if (fineRadius > 0.0)
		ao *= Openness(position, normal, tangent, bitangent, fineRadius, bias * fineRadius / radius, frac(rotation + 0.5));
	return saturate(pow(ao, g_Post.Params0.y));
}

// Depth-aware separable blur. Params0.xy = texel step direction.
Texture2D<float> g_AOInput : register(t2);

float PSSSAOBlur(FullscreenOutput input) : SV_Target0
{
	float centerDepth = g_Depth.SampleLevel(g_PointClamp, input.TexCoord, 0);
	float3 centerPosition = ReconstructViewPosition(input.TexCoord, centerDepth, g_View.InvProj);
	float total = 0.0;
	float weights = 0.0;
	[unroll] for (int i = -4; i <= 4; i++)
	{
		float2 uv = input.TexCoord + g_Post.Params0.xy * i;
		float sampleDepth = g_Depth.SampleLevel(g_PointClamp, uv, 0);
		float3 samplePosition = ReconstructViewPosition(uv, sampleDepth, g_View.InvProj);
		float depthWeight = exp(-abs(samplePosition.z - centerPosition.z) * 4.0);
		float spatialWeight = exp(-(i * i) / 8.0);
		float weight = depthWeight * spatialWeight;
		total += g_AOInput.SampleLevel(g_PointClamp, uv, 0) * weight;
		weights += weight;
	}
	return total / max(weights, 1e-4);
}

// =============================================================================================
// Bloom: 13-tap downsample chain and tent upsample (Jimenez 2014).
// Params0.xy = source texel size, Params0.z = source mip
// =============================================================================================

Texture2D<float4> g_BloomSource : register(t0);

float4 PSBloomDownsample(FullscreenOutput input) : SV_Target0
{
	float2 t = g_Post.Params0.xy;
	float mip = g_Post.Params0.z;
	float2 uv = input.TexCoord;
	float3 a = g_BloomSource.SampleLevel(g_LinearClamp, uv + t * float2(-2, -2), mip).rgb;
	float3 b = g_BloomSource.SampleLevel(g_LinearClamp, uv + t * float2(0, -2), mip).rgb;
	float3 c = g_BloomSource.SampleLevel(g_LinearClamp, uv + t * float2(2, -2), mip).rgb;
	float3 d = g_BloomSource.SampleLevel(g_LinearClamp, uv + t * float2(-2, 0), mip).rgb;
	float3 e = g_BloomSource.SampleLevel(g_LinearClamp, uv, mip).rgb;
	float3 f = g_BloomSource.SampleLevel(g_LinearClamp, uv + t * float2(2, 0), mip).rgb;
	float3 g = g_BloomSource.SampleLevel(g_LinearClamp, uv + t * float2(-2, 2), mip).rgb;
	float3 h = g_BloomSource.SampleLevel(g_LinearClamp, uv + t * float2(0, 2), mip).rgb;
	float3 i = g_BloomSource.SampleLevel(g_LinearClamp, uv + t * float2(2, 2), mip).rgb;
	float3 j = g_BloomSource.SampleLevel(g_LinearClamp, uv + t * float2(-1, -1), mip).rgb;
	float3 k = g_BloomSource.SampleLevel(g_LinearClamp, uv + t * float2(1, -1), mip).rgb;
	float3 l = g_BloomSource.SampleLevel(g_LinearClamp, uv + t * float2(-1, 1), mip).rgb;
	float3 m = g_BloomSource.SampleLevel(g_LinearClamp, uv + t * float2(1, 1), mip).rgb;
	float3 color = e * 0.125 + (a + c + g + i) * 0.03125 + (b + d + f + h) * 0.0625 + (j + k + l + m) * 0.125;
	// Guard against NaN/Inf fireflies propagating through the chain.
	return float4(min(color, 65000.0), 1.0);
}

float4 PSBloomUpsample(FullscreenOutput input) : SV_Target0
{
	float2 t = g_Post.Params0.xy;
	float mip = g_Post.Params0.z;
	float2 uv = input.TexCoord;
	float3 color = g_BloomSource.SampleLevel(g_LinearClamp, uv + t * float2(-1, -1), mip).rgb;
	color += g_BloomSource.SampleLevel(g_LinearClamp, uv + t * float2(0, -1), mip).rgb * 2.0;
	color += g_BloomSource.SampleLevel(g_LinearClamp, uv + t * float2(1, -1), mip).rgb;
	color += g_BloomSource.SampleLevel(g_LinearClamp, uv + t * float2(-1, 0), mip).rgb * 2.0;
	color += g_BloomSource.SampleLevel(g_LinearClamp, uv, mip).rgb * 4.0;
	color += g_BloomSource.SampleLevel(g_LinearClamp, uv + t * float2(1, 0), mip).rgb * 2.0;
	color += g_BloomSource.SampleLevel(g_LinearClamp, uv + t * float2(-1, 1), mip).rgb;
	color += g_BloomSource.SampleLevel(g_LinearClamp, uv + t * float2(0, 1), mip).rgb * 2.0;
	color += g_BloomSource.SampleLevel(g_LinearClamp, uv + t * float2(1, 1), mip).rgb;
	return float4(color / 16.0, 1.0);
}

// =============================================================================================
// Tonemapping: exposure, bloom composite, fog of war, ACES fitted curve, sRGB encoding.
// Params0: x fog of war on (1), y brightness and z saturation left where the player does not see.
// Colour grading (EnvironmentComponent): Params1 rgb the shadows' tint, w saturation; Params2 rgb the highlights' tint,
// w contrast; Params3 x vignette, y grain, z the black floor. Neutral values (1, 1, 1, 0, 0, 0) leave the picture exactly as it was.
// =============================================================================================

Texture2D<float4> g_HDR : register(t0);
Texture2D<float4> g_Bloom : register(t1);
Texture2D<float> g_FogMask : register(t2);

float3 ACESFitted(float3 color)
{
	// Stephen Hill's fit of the ACES RRT + ODT.
	static const float3x3 InputMatrix = { 0.59719, 0.35458, 0.04823, 0.07600, 0.90834, 0.01566, 0.02840, 0.13383, 0.83777 };
	static const float3x3 OutputMatrix = { 1.60475, -0.53108, -0.07367, -0.10208, 1.10813, -0.00605, -0.00327, -0.07276, 1.07602 };
	color = mul(InputMatrix, color);
	float3 a = color * (color + 0.0245786) - 0.000090537;
	float3 b = color * (0.983729 * color + 0.4329510) + 0.238081;
	color = mul(OutputMatrix, a / b);
	return saturate(color);
}

// Colour grading on the tone-mapped (display linear) colour: split toning, saturation, contrast about mid grey, a
// vignette and film grain.
float3 Grade(float3 color, float2 uv, float2 pixel)
{
	float lum = Luminance(color);
	color *= lerp(g_Post.Params1.rgb, g_Post.Params2.rgb, smoothstep(0.0, 0.5, lum));
	color = max(lerp(Luminance(color).xxx, color, g_Post.Params1.w), 0.0);
	float contrast = g_Post.Params2.w;
	if (contrast != 1.0)
		color = 0.18 * pow(color / 0.18, contrast);
	float vignette = g_Post.Params3.x;
	if (vignette > 0.0)
	{
		float2 offset = (uv - 0.5) * float2(g_View.ViewportSize.x * g_View.InvViewportSize.y, 1.0);
		float reach = length(offset) / length(float2(g_View.ViewportSize.x * g_View.InvViewportSize.y, 1.0) * 0.5);
		color *= 1.0 - vignette * smoothstep(0.35, 1.0, reach);
	}
	float grain = g_Post.Params3.y;
	if (grain > 0.0)
	{
		float2 shift = float2(frac(g_View.Time * 7.31), frac(g_View.Time * 3.17)) * float2(173.0, 311.0);
		float noise = InterleavedGradientNoise(pixel + shift) - 0.5;
		color *= 1.0 + noise * grain * 0.5;
	}
	return saturate(color);
}

float3 LinearToSRGB(float3 color)
{
	return select(color <= 0.0031308, color * 12.92, 1.055 * pow(color, 1.0 / 2.4) - 0.055);
}

float4 PSTonemap(FullscreenOutput input) : SV_Target0
{
	float3 hdr = g_HDR.SampleLevel(g_PointClamp, input.TexCoord, 0).rgb;
	float3 bloom = g_Bloom.SampleLevel(g_LinearClamp, input.TexCoord, 0).rgb;
	float3 color = lerp(hdr, bloom, saturate(g_View.BloomIntensity)) * g_View.Exposure;
	if (g_Post.Params0.x > 0.5)
	{
		// What the player does not see is remembered: darker and drained of colour.
		float seen = g_FogMask.SampleLevel(g_LinearClamp, input.TexCoord, 0);
		float saturation = lerp(g_Post.Params0.z, 1.0, seen);
		color = lerp(Luminance(color).xxx, color, saturation) * lerp(g_Post.Params0.y, 1.0, seen);
	}
	color = ACESFitted(color);
	color = Grade(color, input.TexCoord, input.Position.xy);
	// Tiny dither breaks up banding in dark gradients (a stealth game lives in them).
	float dither = (InterleavedGradientNoise(input.Position.xy) - 0.5) / 255.0;
	float3 encoded = LinearToSRGB(color) + dither;
	// True black: judged by the scene alone, so that nothing added on top of it (bloom, grain, dither) tells what is there.
	float blackFloor = g_Post.Params3.z;
	if (blackFloor > 0.0)
		encoded *= smoothstep(blackFloor, blackFloor * 2.0, Luminance(hdr) * g_View.Exposure);
	return float4(encoded, 1.0);
}

// =============================================================================================
// Edge smoothing (SceneRendererSettings::EdgeSmoothing): the tone-mapped picture (g_HDR) blurred a little along each
// edge its brightness shows, so a stair-stepped edge reads as a line. No history: nothing smears when things move.
// =============================================================================================

float EdgeLuma(float2 uv)
{
	return dot(g_HDR.SampleLevel(g_PointClamp, uv, 0).rgb, float3(0.299, 0.587, 0.114));
}

float4 PSEdgeSmooth(FullscreenOutput input) : SV_Target0
{
	float2 texel = g_View.InvViewportSize;
	float2 uv = input.TexCoord;
	float3 centre = g_HDR.SampleLevel(g_PointClamp, uv, 0).rgb;
	float c = dot(centre, float3(0.299, 0.587, 0.114));
	float n = EdgeLuma(uv + float2(0, -texel.y)), s = EdgeLuma(uv + float2(0, texel.y));
	float w = EdgeLuma(uv + float2(-texel.x, 0)), e = EdgeLuma(uv + float2(texel.x, 0));
	float nw = EdgeLuma(uv - texel), se = EdgeLuma(uv + texel);
	float ne = EdgeLuma(uv + float2(texel.x, -texel.y)), sw = EdgeLuma(uv + float2(-texel.x, texel.y));
	float lo = min(c, min(min(n, s), min(w, e))), hi = max(c, max(max(n, s), max(w, e)));
	float contrast = hi - lo;
	// Flat areas and faint texture stay as they are.
	if (contrast < max(0.04, hi * 0.15))
		return float4(centre, 1.0);
	// The brightness's slope (a Sobel kernel): the edge runs across it.
	float gx = (ne + 2.0 * e + se) - (nw + 2.0 * w + sw);
	float gy = (sw + 2.0 * s + se) - (nw + 2.0 * n + ne);
	float2 along = float2(-gy, gx);
	float length2 = dot(along, along);
	if (length2 < 1e-8)
		return float4(centre, 1.0);
	along *= rsqrt(length2);
	// Samples along the edge, near and farther, filtered between texels.
	float2 step = along * texel;
	float3 nearPair = g_HDR.SampleLevel(g_LinearClamp, uv + step * 0.5, 0).rgb + g_HDR.SampleLevel(g_LinearClamp, uv - step * 0.5, 0).rgb;
	float3 farPair = g_HDR.SampleLevel(g_LinearClamp, uv + step * 1.75, 0).rgb + g_HDR.SampleLevel(g_LinearClamp, uv - step * 1.75, 0).rgb;
	float3 blurred = (nearPair * 0.6 + farPair * 0.4) * 0.5;
	// A lone bright or dark pixel (a thin rail, a spark) is softened less than a long edge, so it does not vanish.
	float average = (n + s + w + e) * 0.25;
	float lone = saturate(abs(average - c) / contrast);
	float amount = saturate(contrast * 4.0) * lerp(1.0, 0.5, lone);
	return float4(lerp(centre, blurred, amount), 1.0);
}

// =============================================================================================
// Blit: copies an LDR image (already tonemapped and sRGB encoded) to another target.
// =============================================================================================

float4 PSBlit(FullscreenOutput input) : SV_Target0
{
	return float4(g_HDR.SampleLevel(g_LinearClamp, input.TexCoord, 0).rgb, 1.0);
}
