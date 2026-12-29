// Thick clouds in a picture: followed along a ray for each group of 2 x 2 or 4 x 4 pixels, and laid over what is there.
#include "SharedTypes.hlsli"

ConstantBuffer<FrameConstants> g_Frame : register(b0, space0);
ConstantBuffer<SkyMoment> g_Moment : register(b1, space0);
ConstantBuffer<CloudSky> g_CloudSky : register(b2, space0);
Texture2DArray<float4> g_CloudMaps : register(t0, space0);
Texture3D<float4> g_CloudShapes : register(t1, space0);
Texture3D<float4> g_CloudLight : register(t2, space0);
Texture2D<float4> g_Through : register(t3, space0);
Texture2D<float4> g_Around : register(t4, space0);
Texture2D<float> g_Distances : register(t5, space0);
StructuredBuffer<ExposureState> g_Exposure : register(t6, space0);
Texture2D<float4> g_Seen : register(t7, space0);
SamplerState g_Wrap : register(s0, space0);
SamplerState g_WrapAcross : register(s1, space0);
SamplerState g_Clamp : register(s2, space0);
SamplerState g_Turning : register(s3, space0);
Texture2D<float2> g_Reaches : register(t8, space0);
Texture2DArray<float> g_CloudShadows : register(t9, space0);
[[vk::image_format("rgba16f")]] RWTexture2D<float4> g_Out : register(u0, space0);
// How far each ray may go along the view, and how far away on it the clouds are.
[[vk::image_format("rg32f")]] RWTexture2D<float2> g_ReachOut : register(u1, space0);
[[vk::image_format("rgba16f")]] RWTexture2DArray<float4> g_Sides : register(u2, space0); // Of a cube.
[[vk::push_constant]] ConstantBuffer<CloudViewPush> g_Push;
#include "CloudMarch.hlsli"
#include "CubeSides.hlsli"
#include "Fog.hlsli"
#include "SeenClouds.hlsli"

// Another number for each of 8 x 8 pixels, from 1/128 to 127/128 (Bayer 1973). Those side by side are far apart, so that little is
// left of it when CloudsSeenAt has blended a few.
float Chance(uint2 at)
{
	uint number = 0;
	for (uint bit = 0; bit < 3; bit++)
	{
		const uint2 odd = (at >> bit) & 1;
		number = number * 4 + 2 * (odd.x ^ odd.y) + odd.y;
	}
	return (number + 0.5) / 64;
}

void See(uint2 at, bool areApart)
{
	uint2 size;
	g_Out.GetDimensions(size.x, size.y);
	if (any(at >= size))
		return;
	const uint wide = g_Push.PixelsWide;
	const float3 direction = DirectionThrough(g_Frame, (at + 0.5) * wide * g_Frame.PixelSize);
	float farthest = 0;
	for (uint i = 0; i < wide * wide; i++)
		farthest = max(farthest, g_Distances.Load(int3(at * wide + uint2(i % wide, i / wide), 0)));
	float distance;
	const float4 seen = AllCloudsAlong(g_Frame.CameraPosition, direction,
		farthest / max(dot(direction, g_Frame.CameraForward), 1e-3), Chance(at),
		2 * wide * g_Frame.ViewScale.y * g_Frame.PixelSize.y, 512, areApart, g_Push.Nearest, distance);
	g_ReachOut[at] = float2(farthest, distance);
	float3 light = 0;
	if (seen.a < 1)
	{
		light = Soften(seen.rgb / (1 - seen.a), g_Moment.Brightest) * g_Frame.SkyLight;
		// They belong to the sky, so as much of the fog is before them as before that.
		const float hidden = FogBefore(g_Frame.CameraPosition, direction, distance, g_Frame.FogStart) * g_Frame.FogOnSky;
		light = lerp(light, g_Frame.FogLight, hidden) * (1 - seen.a);
	}
	g_Out[at] = float4(light, seen.a);
}

[numthreads(8, 8, 1)] void SeeMain(uint3 at : SV_DispatchThreadID)
{
	See(at.xy, false);
}

[numthreads(8, 8, 1)] void SeeApartMain(uint3 at : SV_DispatchThreadID)
{
	See(at.xy, true);
}

float4 LayPixel(ScreenVertex input) : SV_Target
{
	const float3 direction = DirectionThrough(g_Frame, input.Uv);
	const float distance = g_Distances.Load(int3(input.Position.xy, 0));
	bool isBehind = true; // Most of what is solid stands below all clouds.
	for (uint layer = 0; layer < CloudLayers; layer++)
	{
		ChooseClouds(layer);
		const float2 part = g_Clouds.Cover > 0 ? WayThroughLayer(g_Frame.CameraPosition.y, direction.y) : -1;
		isBehind = isBehind && (part.x < 0 || part.x * dot(direction, g_Frame.CameraForward) >= distance);
	}
	if (isBehind)
		return float4(0, 0, 0, 1);
	const float4 seen = CloudsSeenAt(g_Seen, g_Reaches, g_Push.PixelsWide, input.Position.xy, distance, 1e30);
	return float4(seen.rgb * g_Exposure[0].Used, seen.a);
}

// Over the sky as light on things.
[numthreads(8, 8, 6)] void CubeMain(uint3 at : SV_DispatchThreadID)
{
	uint3 size;
	g_Sides.GetDimensions(size.x, size.y, size.z);
	const float3 direction = DirectionOf(at, size.x);
	if (direction.y <= 0)
		return;
	const float4 seen = AllCloudsAlong(0, direction, 1e9, Chance(at.xy + at.z * 37), 1.6 / size.x, 128);
	if (seen.a < 1)
		g_Sides[at] = float4(min(g_Sides[at].rgb * seen.a + seen.rgb * g_Moment.SkyOnThings, 60000), 1);
}
