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
StructuredBuffer<uint4> g_ClusterCells : register(t11, space0);    // per light cluster: its lights' list (xy: first, count), its rooms' (zw)
StructuredBuffer<uint> g_ClusterLights : register(t12, space0);    // the clusters' lists of light and room indices
StructuredBuffer<GPURoom> g_Rooms : register(t13, space0);         // the rooms dimming the sky's light, smallest first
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

// The light cluster of a pixel at a view depth. Keep in step with LightClusterIndex in Renderer/LightClusters.cpp.
uint LightClusterIndex(float2 pixel, float viewDepth)
{
	uint x = min((uint)max(pixel.x / g_View.ClusterTileSize, 0.0), g_View.ClusterCountX - 1);
	uint y = min((uint)max(pixel.y / g_View.ClusterTileSize, 0.0), g_View.ClusterCountY - 1);
	uint slice = 0;
	if (viewDepth > g_View.ClusterNear)
		slice = min((uint)max(floor(log(viewDepth / g_View.ClusterNear) * g_View.ClusterScale) + 1.0, 0.0), g_View.ClusterCountZ - 1);
	return (slice * g_View.ClusterCountY + y) * g_View.ClusterCountX + x;
}

// The point and spot lights a point may take: its cluster's list (listed), or all of them when there is no grid.
void LightList(float2 pixel, float viewDepth, out uint first, out uint count, out bool listed)
{
	listed = g_View.ClusterCountX > 0;
	if (listed)
	{
		uint4 cell = g_ClusterCells[LightClusterIndex(pixel, viewDepth)];
		first = cell.x;
		count = cell.y;
	}
	else
	{
		first = g_View.DirectionalLightCount;
		count = g_View.LightCount - g_View.DirectionalLightCount;
	}
}

// The share of the sky's ambient light reaching a point: the smallest room holding it says (SkyLight), 1 outside every
// room. Keep in step with SkyLightAt in Scene/RoomUtils.cpp.
float SkyLightAt(float2 pixel, float viewDepth, float3 position)
{
	uint first = 0;
	uint count = g_View.RoomCount;
	bool listed = g_View.ClusterCountX > 0;
	if (listed)
	{
		uint4 cell = g_ClusterCells[LightClusterIndex(pixel, viewDepth)];
		first = cell.z;
		count = cell.w;
	}
	float4 p = float4(position, 1.0);
	for (uint j = 0; j < count; j++)
	{
		uint index = first + j;
		if (listed)
			index = g_ClusterLights[first + j];
		GPURoom room = g_Rooms[index];
		float3 local = abs(float3(dot(room.Row0, p), dot(room.Row1, p), dot(room.Row2, p)));
		if (all(local <= room.HalfExtents.xyz))
			return room.HalfExtents.w;
	}
	return 1.0;
}

// How much of a surface's colour the room's grime leaves (1 clean): the smallest room holding the point, within
// RoomMargin, darkens it where two of its sides are near. Keep in step with GrimeAt in Scene/RoomUtils.cpp.
float GrimeAt(float3 position)
{
	float4 p = float4(position, 1.0);
	for (uint index = 0; index < g_View.RoomCount; index++)
	{
		GPURoom room = g_Rooms[index]; // smallest first: the first holding the point decides
		float3 local = abs(float3(dot(room.Row0, p), dot(room.Row1, p), dot(room.Row2, p)));
		if (any(local > room.HalfExtents.xyz + 0.1)) // RoomMargin
			continue;
		if (room.Grime.x <= 0.0)
			return 1.0;
		float3 d = max(room.HalfExtents.xyz - local, 0.0);
		float lo = min(d.x, min(d.y, d.z));
		float hi = max(d.x, max(d.y, d.z));
		float mid = d.x + d.y + d.z - lo - hi;
		float near1 = 1.0 - smoothstep(0.0, room.Grime.y, lo);
		float near2 = 1.0 - smoothstep(0.0, room.Grime.y, mid);
		return 1.0 - room.Grime.x * near1 * near2;
	}
	return 1.0;
}

// The bounce light reaching a point: the Fill of the smallest room holding it, within RoomMargin (0 outside every room).
// Keep in step with FillAt in Scene/RoomUtils.cpp.
float3 FillAt(float3 position)
{
	float4 p = float4(position, 1.0);
	for (uint index = 0; index < g_View.RoomCount; index++)
	{
		GPURoom room = g_Rooms[index]; // smallest first
		float3 local = abs(float3(dot(room.Row0, p), dot(room.Row1, p), dot(room.Row2, p)));
		if (all(local <= room.HalfExtents.xyz + 0.1)) // RoomMargin
			return room.Fill.rgb;
	}
	return 0.0;
}

uint ListedLight(uint first, uint j, bool listed)
{
	// if/else, not ?: (which would read the list either way)
	if (listed)
		return g_ClusterLights[first + j];
	return first + j;
}

#endif
