// Thick clouds in a picture: followed along a ray for each group of 2 x 2 pixels, and laid over what is there.
#include "SharedTypes.hlsli"

ConstantBuffer<FrameConstants> g_Frame : register(b0, space0);
ConstantBuffer<SkyMoment> g_Moment : register(b1, space0);
ConstantBuffer<CloudLayer> g_Clouds : register(b2, space0);
Texture2D<float4> g_CloudMap : register(t0, space0);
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
Texture2D<float> g_Reaches : register(t8, space0);
[[vk::image_format("rgba16f")]] RWTexture2D<float4> g_Out : register(u0, space0);
[[vk::image_format("r32f")]] RWTexture2D<float> g_ReachOut : register(u1, space0); // How far each ray may go.
[[vk::image_format("rgba16f")]] RWTexture2DArray<float4> g_Sides : register(u2, space0); // Of a cube.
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
	const float2 clip = (at.xy + 0.5) / size * float2(2, -2) + float2(-1, 1);
	const float4 there = mul(g_Frame.WorldFromClip, float4(clip, 1, 1));
	const float3 direction = normalize(there.xyz / there.w - g_Frame.CameraPosition);
	const uint2 first = at.xy * 2;
	float farthest = 0;
	for (uint i = 0; i < 4; i++)
		farthest = max(farthest, g_Distances.Load(int3(first + uint2(i & 1, i >> 1), 0)));
	g_ReachOut[at.xy] = farthest;
	farthest /= max(dot(direction, g_Frame.CameraForward), 1e-3);
	const CloudsSeen seen = CloudsAlong(
		g_Frame.CameraPosition, direction, farthest, Chance(at.xy), 4 * g_Frame.ViewScale.y * g_Frame.PixelSize.y, 220);
	const float3 light = seen.Left < 1 ? Soften(SeenThroughAir(g_Frame.CameraPosition, direction, seen) /
													(1 - seen.Left), g_Moment.Brightest) * (1 - seen.Left) : 0;
	g_Out[at.xy] = float4(light * g_Frame.SkyLight, seen.Left);
}

float4 LayPixel(ScreenVertex input) : SV_Target
{
	const float4 there = mul(g_Frame.WorldFromClip, float4(input.Uv * float2(2, -2) + float2(-1, 1), 1, 1));
	const float3 direction = normalize(there.xyz / there.w - g_Frame.CameraPosition);
	const float distance = g_Distances.Load(int3(input.Position.xy, 0));
	const float2 layer = WayThroughLayer(g_Frame.CameraPosition.y, direction.y);
	// Most of what is solid stands below all clouds.
	if (layer.x < 0 || layer.x * dot(direction, g_Frame.CameraForward) >= distance)
		return float4(0, 0, 0, 1);
	uint2 size;
	g_Seen.GetDimensions(size.x, size.y);
	const float2 at = input.Position.xy * 0.5;
	const int2 middle = int2(floor(at));
	const float2 off = at - middle - 0.5;
	const float2 shares[3] = {0.5 * (0.5 - off) * (0.5 - off), 0.75 - off * off, 0.5 * (0.5 + off) * (0.5 + off)};
	float4 sum = 0, near = 0;
	float all = 0, closest = 1e30;
	for (int i = 0; i < 9; i++) // Of the nine around it, weighed by a B-spline, those whose rays went about as far.
	{
		const int2 texel = clamp(middle + int2(i % 3, i / 3) - 1, 0, int2(size) - 1);
		const float apart = abs(g_Reaches.Load(int3(texel, 0)) - distance) / distance;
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
	const CloudsSeen seen = CloudsAlong(0, direction, 1e9, Chance(at.xy + at.z * 37), 1.6 / size.x, 64);
	if (seen.Left >= 1)
		return;
	const float3 light = SeenThroughAir(0, direction, seen) * g_Moment.SkyOnThings;
	g_Sides[at] = float4(min(g_Sides[at].rgb * seen.Left + light, 60000), 1);
}
