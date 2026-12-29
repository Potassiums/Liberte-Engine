#pragma once
// What the rays of CloudView.hlsl have seen of thick clouds, for one pixel of the picture.

// The light that clouds send there, and how much is left of what is behind them. `distance`: of what is solid there, along the
// view. `before`: metres along the ray. Clouds that are farther away than that on average do not count.
float4 CloudsSeenAt(Texture2D<float4> clouds, Texture2D<float2> reaches, uint pixelsWide, float2 pixel, float distance,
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
	for (int i = 0; i < 9; i++) // Of the nine around it, weighed by a B-spline, those whose rays went about as far.
	{
		const int3 texel = int3(clamp(middle + int2(i % 3, i / 3) - 1, 0, int2(size) - 1), 0);
		const float2 reach = reaches.Load(texel);
		const float apart = abs(reach.x - distance) / distance;
		const float4 seen = reach.y <= before ? clouds.Load(texel) : float4(0, 0, 0, 1);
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
