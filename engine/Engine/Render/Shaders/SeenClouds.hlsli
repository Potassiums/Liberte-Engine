#pragma once
// What the rays of CloudView.hlsl have seen of thick clouds, for one pixel of the picture.

// The light that clouds send there, and how much is left of what is behind them. `distance`: of what is solid there, along the
// view. `before`: metres along the ray. Clouds that are farther away than that on average do not count.
float4 CloudsSeenAt(Texture2D<float4> clouds, Texture2D<float4> reaches, uint pixelsWide, float2 pixel, float distance,
	float before)
{
	uint2 size;
	clouds.GetDimensions(size.x, size.y);
	const float2 at = pixel / pixelsWide;
	const int2 middle = int2(floor(at));
	const float2 off = at - middle - 0.5;
	const float2 shares[3] = {0.5 * (0.5 - off) * (0.5 - off), 0.75 - off * off, 0.5 * (0.5 + off) * (0.5 + off)};
	float4 sum = 0, near = 0;
	float all = 0, closest = 1e30;
	for (int i = 0; i < 9; i++) // Of the nine around it, weighed by a B-spline, those that see the same up to there, or about.
	{
		const int3 texel = int3(clamp(middle + int2(i % 3, i / 3) - 1, 0, int2(size) - 1), 0);
		const float3 reach = reaches.Load(texel).xyz;
		const float4 seen = reach.y <= before ? clouds.Load(texel) : float4(0, 0, 0, 1);
		const float apart = max(max(reach.x - distance, distance - reach.z), 0) / distance;
		const float weight = shares[i % 3].x * shares[i / 3].y * saturate(1 - (apart - 0.05) * 10);
		sum += seen * weight;
		all += weight;
		if (apart < closest)
		{
			closest = apart;
			near = seen;
		}
	}
	return all > 1e-3 ? sum / all : near;
}

// How much of what does not hide the rest comes past the clouds before it, `way` metres along the ray. Only about as far away as
// that on average they count in part, so that nothing springs out of a cloud.
float LeftByCloudsBefore(Texture2D<float4> clouds, Texture2D<float4> reaches, uint pixelsWide, float2 pixel, float way)
{
	uint2 size;
	clouds.GetDimensions(size.x, size.y);
	const float2 at = pixel / pixelsWide - 0.5;
	const int2 low = int2(floor(at));
	const float2 share = at - low;
	float left = 0;
	for (int i = 0; i < 4; i++)
	{
		const int2 corner = int2(i % 2, i / 2);
		const int3 texel = int3(clamp(low + corner, 0, int2(size) - 1), 0);
		const float before = saturate((way - reaches.Load(texel).y) / (0.1 * way) + 0.5);
		const float2 shares = select(corner == 1, share, 1 - share);
		left += shares.x * shares.y * lerp(1, clouds.Load(texel).a, before);
	}
	return left;
}
