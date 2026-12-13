// Depth-only rendering into shadow maps (directional cascades, spot and point lights) and the fog of war's eye map.
// With ALPHA_TEST, the casters of alpha-tested materials (leaves, grates): their albedo's alpha cuts holes in the shadow.

struct ShadowConstants
{
	float4x4 ViewProj;
	uint InstanceBase; // where the draw's instances start in g_ShadowInstances
	uint3 Padding;
};

// An instance's affine world matrix, as rows, and for an alpha-tested caster where its albedo is read and cut.
struct ShadowInstance
{
	float4 WorldRow0;
	float4 WorldRow1;
	float4 WorldRow2;
	float4 UVScaleOffset; // texture coordinates = mesh UV * xy + zw
	float4 Cutout;        // x: BaseColor's alpha, y: the cutoff, z: 1 when there is an albedo texture
};

// Push constants: root constants on D3D12, a push-constant block on Vulkan (SPIR-V).
#ifdef __spirv__
	#define PN_PUSH_CONSTANT [[vk::push_constant]]
#else
	#define PN_PUSH_CONSTANT
#endif
PN_PUSH_CONSTANT ConstantBuffer<ShadowConstants> g_Shadow : register(b0, space0);
StructuredBuffer<ShadowInstance> g_ShadowInstances : register(t0, space0);

#ifdef ALPHA_TEST
// Space 1: the caster's albedo (SceneRenderer's cutout set, one per texture).
Texture2D<float4> g_CutoutAlbedo : register(t0, space1);
SamplerState g_CutoutSampler : register(s0, space1);

struct CutoutOutput
{
	float4 Position : SV_Position;
	float2 TexCoord : TEXCOORD0;
	nointerpolation float3 Cutout : CUTOUT; // the alpha factor, the cutoff, whether there is a texture
};

CutoutOutput VSMain(float3 position : POSITION, float2 texCoord : TEXCOORD0, uint instanceId : SV_InstanceID)
{
	ShadowInstance instance = g_ShadowInstances[g_Shadow.InstanceBase + instanceId];
	float4x4 world = float4x4(instance.WorldRow0, instance.WorldRow1, instance.WorldRow2, float4(0, 0, 0, 1));
	CutoutOutput output;
	output.Position = mul(g_Shadow.ViewProj, mul(world, float4(position, 1.0)));
	output.TexCoord = texCoord * instance.UVScaleOffset.xy + instance.UVScaleOffset.zw;
	output.Cutout = instance.Cutout.xyz;
	return output;
}

void PSCutout(CutoutOutput input)
{
	float alpha = input.Cutout.x;
	if (input.Cutout.z > 0.5)
		alpha *= g_CutoutAlbedo.Sample(g_CutoutSampler, input.TexCoord).a;
	clip(alpha - input.Cutout.y);
}
#else
float4 VSMain(float3 position : POSITION, uint instanceId : SV_InstanceID) : SV_Position
{
	ShadowInstance instance = g_ShadowInstances[g_Shadow.InstanceBase + instanceId];
	float4x4 world = float4x4(instance.WorldRow0, instance.WorldRow1, instance.WorldRow2, float4(0, 0, 0, 1));
	return mul(g_Shadow.ViewProj, mul(world, float4(position, 1.0)));
}
#endif
