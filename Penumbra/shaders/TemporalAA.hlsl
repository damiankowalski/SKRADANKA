#include "PostCommon.hlsli"

// =============================================================================================
// Temporal anti-aliasing (SceneRendererSettings::TemporalAA, docs/Rendering.md): every frame the camera is moved by a
// fraction of a pixel (ViewConstants::Jitter), so over a few frames each pixel sees several points of what it
// covers. This pass blends the frame into the picture of the frames before it (the history), followed to where each
// point was by the motion vectors, and keeps the history only as far as the frame's own neighbourhood allows: what
// came into view or changed takes the new colour at once instead of leaving a trail.
// Upscaling: with SceneRendererSettings::SceneScale below 1 the frame has fewer pixels than the history and the picture
// (ViewportSize against OutputSize). Each output pixel then takes the drawn pixels around it by their distance, and
// counts the frame by how near the nearest one lies: over the jitter's frames every output pixel gets its own samples.
//   t0 this frame (HDR, jittered), t1 the history (HDR, resolved), t2 the motion vectors (Mesh.hlsl, PSPrepass).
//   Params0: x 1 when the history is usable, y the share of the new frame (the rest is the history's).
// =============================================================================================

Texture2D<float4> g_Current : register(t0);
Texture2D<float4> g_History : register(t1);
Texture2D<float2> g_Motion : register(t2);

// Where nothing was drawn (the sky) the prepass leaves this: the motion is the camera's alone.
static const float NoMotion = -16.0;

// The colours are compared and clipped in YCoCg (brightness apart from colour) and weighed by their brightness, so a
// bright flame does not outweigh the dark wall beside it (the average of tone-mapped colours, not of raw light).
float3 ToYCoCg(float3 c)
{
	return float3(dot(c, float3(0.25, 0.5, 0.25)), dot(c, float3(0.5, 0.0, -0.5)), dot(c, float3(-0.25, 0.5, -0.25)));
}

float3 FromYCoCg(float3 c)
{
	return float3(c.x + c.y - c.z, c.x + c.z, c.x - c.y - c.z);
}

float Weight(float3 c)
{
	return 1.0 / (1.0 + dot(c, float3(0.299, 0.587, 0.114)));
}

// The history between texels: a Catmull-Rom filter (sharper than bilinear, which would blur the picture a little more
// every frame), from five bilinear samples.
float3 SampleHistory(float2 uv)
{
	float2 size = g_View.OutputSize;
	float2 position = uv * size;
	float2 centre = floor(position - 0.5) + 0.5;
	float2 f = position - centre;
	float2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f));
	float2 w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
	float2 w2 = f * (0.5 + f * (2.0 - 1.5 * f));
	float2 w3 = f * f * (-0.5 + 0.5 * f);
	float2 w12 = w1 + w2;
	float2 texel = g_View.InvOutputSize;
	float2 p0 = (centre - 1.0) * texel;
	float2 p3 = (centre + 2.0) * texel;
	float2 p12 = (centre + w2 / w12) * texel;
	float3 sum = g_History.SampleLevel(g_LinearClamp, float2(p12.x, p0.y), 0).rgb * (w12.x * w0.y);
	sum += g_History.SampleLevel(g_LinearClamp, float2(p0.x, p12.y), 0).rgb * (w0.x * w12.y);
	sum += g_History.SampleLevel(g_LinearClamp, p12, 0).rgb * (w12.x * w12.y);
	sum += g_History.SampleLevel(g_LinearClamp, float2(p3.x, p12.y), 0).rgb * (w3.x * w12.y);
	sum += g_History.SampleLevel(g_LinearClamp, float2(p12.x, p3.y), 0).rgb * (w12.x * w3.y);
	float total = w12.x * w0.y + w0.x * w12.y + w12.x * w12.y + w3.x * w12.y + w12.x * w3.y;
	return max(sum / total, 0.0);
}

// The same colour twice: the history kept for the next frame, and this frame's picture (the fire is drawn over it).
struct ResolveOutput
{
	float4 History : SV_Target0;
	float4 Picture : SV_Target1;
};

ResolveOutput Output(float3 color)
{
	ResolveOutput output;
	output.History = float4(color, 1.0);
	output.Picture = output.History;
	return output;
}

ResolveOutput PSTemporalResolve(FullscreenOutput input)
{
	// Drawn at the output's size, a pixel's colour is its own texel (its jitter is the anti-aliasing). Drawn smaller,
	// `at` is where this output pixel lies in the frame, moved by the frame's jitter.
	const bool upscale = g_View.ViewportSize.x < g_View.OutputSize.x || g_View.ViewportSize.y < g_View.OutputSize.y;
	const float2 at = upscale ? input.TexCoord * g_View.ViewportSize + g_View.Jitter * float2(0.5, -0.5) * g_View.ViewportSize : input.Position.xy;
	const int2 pixel = clamp(int2(floor(at)), int2(0, 0), int2(g_View.ViewportSize) - 1);
	// The frame alone, for where there is no history.
	float3 current = upscale ? g_Current.SampleLevel(g_LinearClamp, at * g_View.InvViewportSize, 0).rgb : g_Current.Load(int3(pixel, 0)).rgb;
	if (g_Post.Params0.x < 0.5)
		return Output(current);

	// The neighbourhood: its mean and spread (in YCoCg), and the motion of its fastest point, so an edge moving over
	// the background takes the edge's motion (otherwise its outline would trail).
	float3 mean = 0.0, square = 0.0;
	float2 motion = 0.0;
	float fastest = -1.0;
	const float2 toOutput = g_View.OutputSize * g_View.InvViewportSize;
	float3 gathered = 0.0;
	float gatheredWeight = 0.0, nearest = 0.0;
	[unroll] for (int y = -1; y <= 1; y++)
	{
		[unroll] for (int x = -1; x <= 1; x++)
		{
			const int2 texel = clamp(pixel + int2(x, y), int2(0, 0), int2(g_View.ViewportSize) - 1);
			const float3 colour = g_Current.Load(int3(texel, 0)).rgb;
			// A bell about one output pixel wide: near 0 a pixel and a half away.
			const float2 away = (float2(texel) + 0.5 - at) * toOutput;
			const float near = exp(-2.29 * dot(away, away));
			gathered += colour * near * Weight(colour);
			gatheredWeight += near * Weight(colour);
			nearest = max(nearest, near);
			float3 c = ToYCoCg(colour);
			mean += c;
			square += c * c;
			float2 m = g_Motion.Load(int3(texel, 0));
			if (m.x > NoMotion * 0.5)
			{
				float speed = dot(m, m);
				if (speed > fastest)
				{
					fastest = speed;
					motion = m;
				}
			}
		}
	}
	mean /= 9.0;
	float3 spread = sqrt(max(square / 9.0 - mean * mean, 0.0));

	// Nothing drawn around it (the sky): the camera's turn alone moves it.
	if (fastest < 0.0)
	{
		float2 ndc = input.TexCoord * float2(2.0, -2.0) + float2(-1.0, 1.0);
		float4 far = mul(g_View.InvViewProj, float4(ndc, 0.9999, 1.0));
		float3 world = far.xyz / far.w;
		float4 now = mul(g_View.ViewProjNoJitter, float4(world, 1.0));
		float4 then = mul(g_View.PrevViewProjNoJitter, float4(world, 1.0));
		motion = (now.xy / now.w - then.xy / max(then.w, 1e-5)) * float2(0.5, -0.5);
	}

	const float2 previousUV = input.TexCoord - motion;
	if (any(previousUV < 0.0) || any(previousUV > 1.0))
		return Output(current); // it was off screen: nothing to keep

	// The history clipped to the neighbourhood's colours (a box of 1.25 spreads around their mean, clipped along the
	// line to it rather than clamped per channel, which would shift its hue).
	float3 history = ToYCoCg(SampleHistory(previousUV));
	float3 extent = spread * 1.25 + 1e-4;
	float3 offset = history - mean;
	float3 units = abs(offset / extent);
	float most = max(units.x, max(units.y, units.z));
	if (most > 1.0)
		history = mean + offset / most;
	history = FromYCoCg(history);

	if (upscale)
		current = gathered / max(gatheredWeight, 1e-6);

	// The new frame's share: more of it where things move fast (less blur on moving edges).
	float speedPixels = length(motion * g_View.OutputSize);
	float share = lerp(g_Post.Params0.y * (upscale ? nearest : 1.0), 0.5, saturate(speedPixels / 32.0));
	float wc = Weight(current) * share;
	float wh = Weight(history) * (1.0 - share);
	float3 result = (current * wc + history * wh) / max(wc + wh, 1e-5);
	return Output(max(result, 0.0));
}

// =============================================================================================
// The depth brought up to the picture's size (upscaling only), for what is drawn over the resolved picture and hidden
// behind the scene: the fire, the world-space HUD, the debug lines. t0: the depth as drawn. Nearest texel: a blend of a
// near and a far depth would be a surface that is not there.
// =============================================================================================

float PSUpscaleDepth(FullscreenOutput input) : SV_Depth
{
	return g_Current.SampleLevel(g_PointClamp, input.TexCoord + g_View.Jitter * float2(0.5, -0.5), 0).x;
}
