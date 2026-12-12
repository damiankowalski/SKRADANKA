#ifndef PENUMBRA_VIEW_BINDINGS_HLSLI
#define PENUMBRA_VIEW_BINDINGS_HLSLI

#include "Common.hlsli"

// Space 0: per-view resources (SceneRenderer::m_ViewLayout).
ConstantBuffer<ViewConstants> g_View : register(b0, space0);
StructuredBuffer<GPULight> g_Lights : register(t0, space0);
Texture2DArray<float> g_CascadeShadows : register(t1, space0);
Texture2DArray<float> g_SpotShadows : register(t2, space0);
TextureCubeArray<float> g_PointShadows : register(t3, space0);
TextureCube<float4> g_Irradiance : register(t4, space0);
TextureCube<float4> g_Prefiltered : register(t5, space0);
Texture2D<float2> g_BRDFLut : register(t6, space0);
Texture2D<float> g_AmbientOcclusion : register(t7, space0);
Texture3D<float4> g_FogVolume : register(t8, space0); // integrated fog: rgb light scattered in, a transmittance
StructuredBuffer<DrawConstants> g_Instances : register(t9, space0); // this frame's mesh instances (Mesh.hlsl)
StructuredBuffer<GPULightRoom> g_LightRooms : register(t10, space0); // each light's room, at its index in g_Lights
SamplerState g_LinearWrap : register(s0, space0);
SamplerComparisonState g_ShadowSampler : register(s1, space0);
SamplerState g_LinearClamp : register(s2, space0);
SamplerState g_PointClamp : register(s3, space0);

// Whether light `index` reaches a point by its room: everywhere for a light in no room, else only inside the room's
// box. Keep in step with InsideRoom in Scene/RoomUtils.cpp.
bool InsideRoom(uint index, float3 position)
{
	GPULightRoom room = g_LightRooms[index];
	if (room.HalfExtents.w == 0.0)
		return true;
	float4 p = float4(position, 1.0);
	float3 local = abs(float3(dot(room.Row0, p), dot(room.Row1, p), dot(room.Row2, p)));
	return all(local <= room.HalfExtents.xyz);
}

#endif
