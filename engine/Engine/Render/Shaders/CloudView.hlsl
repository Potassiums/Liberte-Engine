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

// Another number for each pixel beside others, spread evenly over small groups of them (Jimenez 2014).
float Chance(uint2 at)
{
	return frac(52.9829189 * frac(dot(float2(at), float2(0.06711056, 0.00583715))));
}

[numthreads(8, 8, 1)] void SeeMain(uint3 at : SV_DispatchThreadID)
{
	uint2 size;
	g_Out.GetDimensions(size.x, size.y);
	if (any(at.xy >= size))
		return;
	const uint wide = g_Push.PixelsWide;
	const float3 direction = DirectionThrough(g_Frame, (at.xy + 0.5) * wide * g_Frame.PixelSize);
	float farthest = 0;
	for (uint i = 0; i < wide * wide; i++)
		farthest = max(farthest, g_Distances.Load(int3(at.xy * wide + uint2(i % wide, i / wide), 0)));
	float distance;
	const float4 seen = AllCloudsAlong(g_Frame.CameraPosition, direction,
		farthest / max(dot(direction, g_Frame.CameraForward), 1e-3), Chance(at.xy),
		2 * wide * g_Frame.ViewScale.y * g_Frame.PixelSize.y, 220, distance);
	g_ReachOut[at.xy] = float2(farthest, distance);
	const float3 light = seen.a < 1 ? Soften(seen.rgb / (1 - seen.a), g_Moment.Brightest) * (1 - seen.a) : 0;
	g_Out[at.xy] = float4(light * g_Frame.SkyLight, seen.a);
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
	uint2 size;
	g_Seen.GetDimensions(size.x, size.y);
	const float2 at = input.Position.xy / g_Push.PixelsWide;
	const int2 middle = int2(floor(at));
	const float2 off = at - middle - 0.5;
	const float2 shares[3] = {0.5 * (0.5 - off) * (0.5 - off), 0.75 - off * off, 0.5 * (0.5 + off) * (0.5 + off)};
	float4 sum = 0, near = 0;
	float all = 0, closest = 1e30;
	for (int i = 0; i < 9; i++) // Of the nine around it, weighed by a B-spline, those whose rays went about as far.
	{
		const int2 texel = clamp(middle + int2(i % 3, i / 3) - 1, 0, int2(size) - 1);
		const float apart = abs(g_Reaches.Load(int3(texel, 0)).x - distance) / distance;
		const float4 seen = g_Seen.Load(int3(texel, 0));
		const float weight = shares[i % 3].x * shares[i / 3].y * saturate(1 - (apart - 0.05) * 10);
		sum += seen * weight;
		all += weight;
		if (apart < closest)
		{
			closest = apart;
			near = seen;
		}
	}
	const float4 seen = all > 1e-3 ? sum / all : near;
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
	const float4 seen = AllCloudsAlong(0, direction, 1e9, Chance(at.xy + at.z * 37), 1.6 / size.x, 64);
	if (seen.a < 1)
		g_Sides[at] = float4(min(g_Sides[at].rgb * seen.a + seen.rgb * g_Moment.SkyOnThings, 60000), 1);
}
