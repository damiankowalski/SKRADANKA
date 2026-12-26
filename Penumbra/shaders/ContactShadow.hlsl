// Contact shadows (EnvironmentComponent::ContactShadowLength): for each pixel the prepass drew, its strongest lamp and a
// short march from the surface towards that lamp through the prepass's depth. A surface in front of the ray, closer than
// it by less than a hand's thickness, shades the point: the small sharp shadows under tankards, feet and crates that no
// shadow map resolves. A pass of its own before the lit pass (which looks the result up for that one lamp,
// Lighting.hlsli ContactShadowAt), so the heavy lit shader carries no march. Screen-space only: perception does not
// see it. At half the screen's resolution (each texel for a 2x2 block of pixels: the top-left one's surface).

#include "ViewBindings.hlsli"
#include "Lighting.hlsli"

static const float NoLight = 65504.0; // the half float's largest: matches no lamp

float ContactMarch(float3 P, float3 N, float3 L, float lightDistance, float viewDepth, float noise)
{
	float reach = min(g_View.ContactShadowLength, lightDistance * 0.9);
	float3 start = P + N * (0.02 + viewDepth * 0.002);
	// The ray's ends in clip space: a straight line there too, so each step is a lerp, not a matrix.
	float4 clipStart = mul(g_View.ViewProj, float4(start, 1.0));
	float4 clipEnd = mul(g_View.ViewProj, float4(start + L * reach, 1.0));
	if (clipStart.w <= 0.0 || clipEnd.w <= 0.0)
		return 1.0;
	// A step per two pixels the ray crosses, at most 8 (jittered per pixel): a far ray a few pixels long costs one.
	float2 pixels = (clipEnd.xy / clipEnd.w - clipStart.xy / clipStart.w) * 0.5 * g_View.ViewportSize;
	uint steps = (uint)min(length(pixels) * 0.5, 8.0);
	float thickness = 0.06 + reach * 0.5;
	[loop] for (uint i = 0; i < steps; i++)
	{
		float4 clip = lerp(clipStart, clipEnd, (i + noise) / steps);
		float2 uv = float2(clip.x / clip.w * 0.5 + 0.5, 0.5 - clip.y / clip.w * 0.5);
		if (any(uv <= 0.0) || any(uv >= 1.0))
			break;
		float sceneDepth = abs(g_PrepassNormalDepth.SampleLevel(g_PointClamp, uv, 0).a);
		// The ray behind a surface, but not so far that the surface stands well in front of it (a wall beyond).
		float delta = clip.w - sceneDepth;
		float bias = 0.004 + clip.w * 0.0015; // the depth's half-float precision
		if (sceneDepth > 0.0 && delta > bias && delta < thickness)
		{
			// Faded out towards the distance (the last fifth of it), where a pixel is wider than the shadow.
			return 1.0 - saturate((g_View.ContactShadowDistance - viewDepth) / (g_View.ContactShadowDistance * 0.2));
		}
	}
	return 1.0;
}

float2 PSContactShadow(float4 position : SV_Position, float2 texCoord : TEXCOORD0) : SV_Target0
{
	int2 pixel = int2(position.xy) * 2; // the full-resolution pixel this texel stands for
	float4 normalDepth = g_PrepassNormalDepth.Load(int3(pixel, 0));
	float viewDepth = normalDepth.a; // negative: a character, which takes no contact shadow
	if (viewDepth <= 0.0 || viewDepth >= g_View.ContactShadowDistance)
		return float2(1.0, NoLight);
	// The point from its view depth along the pixel's view ray.
	float2 uv = (pixel + 0.5) * g_View.InvViewportSize;
	float2 ndc = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
	float4 nearPoint = mul(g_View.InvViewProj, float4(ndc, 0.0, 1.0));
	float4 farPoint = mul(g_View.InvViewProj, float4(ndc, 1.0, 1.0));
	float3 ray = normalize(farPoint.xyz / farPoint.w - nearPoint.xyz / nearPoint.w);
	float3 forward = -g_View.View[2].xyz;
	float3 P = g_View.CameraPosition + ray * (viewDepth / max(dot(ray, forward), 1e-4));
	float3 N = normalize(mul(normalDepth.xyz * 2.0 - 1.0, (float3x3)g_View.View));

	// The strongest of the pixel's point and spot lamps (as EvaluateLights weighs them, before shadows).
	uint first, count;
	bool listed;
	LightList(pixel + 0.5, viewDepth, first, count, listed);
	float best = 0.15; // fainter than this a contact shadow would not show
	uint bestLight = 0xFFFFFFFF;
	float3 bestL = 0.0;
	float bestDistance = 0.0;
	for (uint j = 0; j < count; j++)
	{
		uint i = ListedLight(first, j, listed);
		GPULight light = g_Lights[i];
		float3 toLight = light.Position - P;
		float distance = length(toLight);
		if (distance >= light.Range || !InsideRoom(i, P))
			continue;
		float3 L = toLight / max(distance, 1e-4);
		float attenuation = DistanceAttenuation(distance, light.Range, SourceRadius(light));
		if (light.Type == LightSpot)
			attenuation *= SpotAttenuation(-L, light.Direction, light.CosOuter, light.CosInner);
		float weight = attenuation * saturate(dot(N, L)) * dot(light.Color, float3(0.2126, 0.7152, 0.0722));
		if (weight > best)
		{
			best = weight;
			bestLight = i;
			bestL = L;
			bestDistance = distance;
		}
	}
	if (bestLight == 0xFFFFFFFF)
		return float2(1.0, NoLight);
	// Faded where the lamp grazes the surface: there smooth normals on a faceted curve (a jug's belly) would shade it.
	float graze = saturate((dot(N, bestL) - 0.1) * 4.0);
	float lit = ContactMarch(P, N, bestL, bestDistance, viewDepth, InterleavedGradientNoise(position.xy));
	return float2(lerp(1.0, lit, graze), (float)bestLight);
}
