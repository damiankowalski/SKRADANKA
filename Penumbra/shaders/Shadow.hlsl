// Depth-only rendering into shadow maps (directional cascades, spot and point lights).

struct ShadowConstants
{
	float4x4 ViewProj;
	uint InstanceBase; // where the draw's instances start in g_ShadowInstances
	uint3 Padding;
};

// An instance's affine world matrix, as rows.
struct ShadowInstance
{
	float4 WorldRow0;
	float4 WorldRow1;
	float4 WorldRow2;
};

// Push constants: root constants on D3D12, a push-constant block on Vulkan (SPIR-V).
#ifdef __spirv__
	#define PN_PUSH_CONSTANT [[vk::push_constant]]
#else
	#define PN_PUSH_CONSTANT
#endif
PN_PUSH_CONSTANT ConstantBuffer<ShadowConstants> g_Shadow : register(b0, space0);
StructuredBuffer<ShadowInstance> g_ShadowInstances : register(t0, space0);

float4 VSMain(float3 position : POSITION, uint instanceId : SV_InstanceID) : SV_Position
{
	ShadowInstance instance = g_ShadowInstances[g_Shadow.InstanceBase + instanceId];
	float4x4 world = float4x4(instance.WorldRow0, instance.WorldRow1, instance.WorldRow2, float4(0, 0, 0, 1));
	return mul(g_Shadow.ViewProj, mul(world, float4(position, 1.0)));
}
