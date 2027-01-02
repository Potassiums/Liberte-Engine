#pragma once
// What the rays of CloudView.hlsl have seen of thick clouds, for one pixel of the picture.

// The light that clouds send there, multiplied with the exposure, and how much is left of what is behind them. `distance`: of
// what is solid there, along the view. `before`: metres along the ray. Clouds that are farther away than that on average do not
// count.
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
		const float4 reach = reaches.Load(texel);
		// Rays go as far as the farthest of their pixels. So those around something thin have all seen the clouds behind it.
		const bool isBeforeAll = distance <= reach.w;
		const float4 seen = reach.y <= before && !isBeforeAll ? clouds.Load(texel) : float4(0, 0, 0, 1);
		const float apart = isBeforeAll ? 0 : max(max(reach.x - distance, distance - reach.z), 0) / distance;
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

// The clouds before something that does not hide the rest, `way` metres along the ray and `distance` along the view: as above. Only
// about as far away as that on average they count in part, so that nothing springs out of a cloud.
float4 CloudsBefore(Texture2D<float4> clouds, Texture2D<float4> reaches, uint pixelsWide, float2 pixel, float way, float distance)
{
	uint2 size;
	clouds.GetDimensions(size.x, size.y);
	const float2 at = pixel / pixelsWide - 0.5;
	const int2 low = int2(floor(at));
	const float2 share = at - low;
	float4 sum = 0;
	float all = 0;
	for (int i = 0; i < 4; i++)
	{
		const int2 corner = int2(i % 2, i / 2);
		const int3 texel = int3(clamp(low + corner, 0, int2(size) - 1), 0);
		const float4 reach = reaches.Load(texel);
		if (reach.z * 1.001 < distance) // Something solid has stopped it before clouds that hide this. The pixel's own never is.
			continue;
		const float before = saturate((way - reach.y) / (0.1 * way) + 0.5);
		const float2 shares = select(corner == 1, share, 1 - share);
		sum += shares.x * shares.y * lerp(float4(0, 0, 0, 1), clouds.Load(texel), before);
		all += shares.x * shares.y;
	}
	return all > 0 ? sum / all : float4(0, 0, 0, 1);
}
