// Thick clouds in a picture, those of the sky and those that somebody has put somewhere: followed along a ray for each group of
// 2 x 2 or 4 x 4 pixels, and laid over what is there.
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
Texture2D<float4> g_Reaches : register(t8, space0);
Texture2DArray<float> g_CloudShadows : register(t9, space0);
StructuredBuffer<PlacedCloud> g_PlacedClouds : register(t10, space0);
Texture3D<float> g_PlacedShapes : register(t11, space0);
Texture3D<float4> g_PlacedLight : register(t12, space0);
Texture3D<float> g_PlacedOthers : register(t13, space0);
StructuredBuffer<uint4> g_PlacedTiles : register(t14, space0); // Which of them are seen in a part of the picture.
TextureCube<float4> g_SkyDiffuse : register(t15, space0); // Only counts without an atmosphere.
[[vk::image_format("rgba16f")]] RWTexture2D<float4> g_Out : register(u0, space0);
// For each ray, from where to where along the view something solid could stand, and it would see as much of the clouds, as X and
// Z. Between them how far away on the ray the clouds are, and as W where along the view they begin: 0 if there are none.
[[vk::image_format("rgba32f")]] RWTexture2D<float4> g_ReachOut : register(u1, space0);
[[vk::image_format("rgba16f")]] RWTexture2DArray<float4> g_Sides : register(u2, space0); // Of a cube.
[[vk::push_constant]] ConstantBuffer<CloudViewPush> g_Push;
#include "CloudMarch.hlsli"
#include "CubeSides.hlsli"
#include "Fog.hlsli"
#include "PlacedMarch.hlsli"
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

// How far away along the view the farthest of a ray's pixels is.
float FarthestAt(uint2 at)
{
	const uint wide = g_Push.PixelsWide;
	float farthest = 0;
	for (uint i = 0; i < wide * wide; i++)
		farthest = max(farthest, g_Distances.Load(int3(at * wide + uint2(i % wide, i / wide), 0)));
	return farthest;
}

// With the exposure: in a sun of real strength what a cloud sends is more than the numbers of the picture can hold.
float4 Exposed(float3 light, float left)
{
	return float4(min(light * g_Exposure[0].Used, 60000), left);
}

void See(uint2 at, bool areApart)
{
	uint2 size;
	g_Out.GetDimensions(size.x, size.y);
	if (any(at >= size))
		return;
	const uint wide = g_Push.PixelsWide;
	const float3 direction = DirectionThrough(g_Frame, (at + 0.5) * wide * g_Frame.PixelSize);
	const float farthest = FarthestAt(at), along = max(dot(direction, g_Frame.CameraForward), 1e-3);
	float distance, first, end;
	const float4 seen = AllCloudsAlong(g_Frame.CameraPosition, direction, farthest / along, Chance(at),
		2 * wide * g_Frame.ViewScale.y * g_Frame.PixelSize.y, 512, areApart, g_Push.Nearest, distance, first, end);
	g_ReachOut[at] = float4(seen.a > 0 ? farthest : end * along, distance, seen.a > 0 ? farthest : 1e30, first * along);
	float3 light = 0;
	if (seen.a < 1)
	{
		light = Soften(seen.rgb / (1 - seen.a), g_Moment.Brightest) * g_Frame.SkyLight;
		// They belong to the sky, so as much of the fog is before them as before that.
		const float hidden = FogBefore(g_Frame.CameraPosition, direction, distance, g_Frame.FogStart) * g_Frame.FogOnSky;
		light = lerp(light, g_Frame.FogLight, hidden) * (1 - seen.a);
	}
	g_Out[at] = Exposed(light, seen.a);
}

[numthreads(8, 8, 1)] void SeeMain(uint3 at : SV_DispatchThreadID)
{
	See(at.xy, false);
}

[numthreads(8, 8, 1)] void SeeApartMain(uint3 at : SV_DispatchThreadID)
{
	See(at.xy, true);
}

uint4 PlacedAt(float2 uv)
{
	const uint2 tile = min(uint2(uv * float2(PlacedTilesAcross, PlacedTilesDown)), uint2(PlacedTilesAcross, PlacedTilesDown) - 1);
	return g_PlacedTiles[tile.y * PlacedTilesAcross + tile.x];
}

// With those that somebody has put somewhere.
void SeeAmong(uint2 at, bool hasSky)
{
	uint2 size;
	g_Out.GetDimensions(size.x, size.y);
	if (any(at >= size))
		return;
	const uint wide = g_Push.PixelsWide;
	const float2 uv = (at + 0.5) * wide * g_Frame.PixelSize;
	const float3 direction = DirectionThrough(g_Frame, uv);
	const float farthest = FarthestAt(at);
	float3 from = g_Frame.CameraPosition;
	float along = max(dot(direction, g_Frame.CameraForward), 1e-3), finest = 2 * wide * g_Frame.ViewScale.y * g_Frame.PixelSize.y;
	if (g_Frame.IsOrthographic)
	{
		const float2 across = (uv * float2(2, -2) + float2(-1, 1)) * g_Frame.ViewScale;
		from += g_Frame.ViewFromWorld[0].xyz * across.x + g_Frame.ViewFromWorld[1].xyz * across.y;
		finest = 0; // The same at every distance, so the shortest step has to do.
	}
	const SeenOfClouds seen = CloudsAlong(PlacedAt(uv), hasSky, g_Clamp, from, direction, farthest / along, Chance(at), finest,
		hasSky ? 512 : 384, g_Push.HasAir);
	const float distance = lerp(min(seen.PlacedWay, 1e9), min(seen.SkyWay, 1e9), seen.SkyShare);
	g_ReachOut[at] = float4(seen.Open.x * along, distance, seen.Open.y * along, seen.First * along);
	float3 light = 0;
	if (seen.Left < 1)
	{
		light = seen.Light / (1 - seen.Left);
		if (g_Push.HasAir)
			light = Soften(light, g_Moment.Brightest) * g_Frame.SkyLight;
		const float beforePlaced = FogBefore(from, direction, seen.PlacedWay, g_Frame.FogStart),
					beforeSky = FogBefore(from, direction, seen.SkyWay, g_Frame.FogStart) * g_Frame.FogOnSky;
		light = lerp(light, g_Frame.FogLight, lerp(beforePlaced, beforeSky, seen.SkyShare)) * (1 - seen.Left);
	}
	g_Out[at] = Exposed(light, seen.Left);
}

[numthreads(8, 8, 1)] void SeeAmongMain(uint3 at : SV_DispatchThreadID)
{
	SeeAmong(at.xy, true);
}

[numthreads(8, 8, 1)] void SeePlacedMain(uint3 at : SV_DispatchThreadID)
{
	SeeAmong(at.xy, false);
}

// Where there may be those as well.
float4 LayAmongPixel(ScreenVertex input) : SV_Target
{
	const float distance = g_Distances.Load(int3(input.Position.xy, 0));
	return CloudsSeenAt(g_Seen, g_Reaches, g_Push.PixelsWide, input.Position.xy, distance, 1e30);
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
	return CloudsSeenAt(g_Seen, g_Reaches, g_Push.PixelsWide, input.Position.xy, distance, 1e30);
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
