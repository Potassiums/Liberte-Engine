#pragma once
// How much of the light of an atmosphere's sun or moon comes through its thick clouds to a place.
#include "SharedTypes.hlsli"

// When light comes from close to the horizon every way through the sky meets a cloud somewhere, and nothing would be lit at
// all. So through clouds it falls a little more steeply than it does.
float3 ThroughClouds(float3 toLight)
{
	return normalize(float3(toLight.x, max(toLight.y, 0.14), toLight.z));
}

// A picture that goes on for ever, with its texels blurred into each other so that no grid is seen: four looks between them
// that weigh as much as the sixteen around (Sigg and Hadwiger 2005).
float SmoothlyFrom(Texture2D<float> map, SamplerState wrap, float2 uv)
{
	float2 size;
	map.GetDimensions(size.x, size.y);
	const float2 at = uv * size - 0.5, first = floor(at), x = at - first, y = 1 - x;
	const float2 w0 = y * y * y / 6, w1 = 2.0 / 3 - 0.5 * x * x * (2 - x), w3 = x * x * x / 6;
	const float2 low = w0 + w1, high = 1 - low;
	const float2 a = (first - 0.5 + w1 / low) / size, b = (first + 1.5 + w3 / high) / size;
	return lerp(lerp(map.SampleLevel(wrap, a, 0), map.SampleLevel(wrap, float2(b.x, a.y), 0), high.x),
		lerp(map.SampleLevel(wrap, float2(a.x, b.y), 0), map.SampleLevel(wrap, b, 0), high.x), high.y);
}

float LeftByClouds(CloudShadow clouds, Texture2D<float> map, SamplerState wrap, float3 place, float3 toLight)
{
	const float3 toward = ThroughClouds(toLight);
	const float2 at = place.xz + toward.xz / toward.y * (clouds.Bottom - place.y) - clouds.Drift;
	// Within them it is as if they got thinner upward evenly.
	return lerp(SmoothlyFrom(map, wrap, at / CloudPeriod), 1,
		saturate((place.y - clouds.Bottom) / (clouds.Top - clouds.Bottom)));
}
