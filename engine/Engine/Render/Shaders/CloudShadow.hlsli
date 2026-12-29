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
float SmoothlyFrom(Texture2DArray<float> maps, SamplerState wrap, float2 uv, uint layer)
{
	float3 size;
	maps.GetDimensions(size.x, size.y, size.z);
	const float2 at = uv * size.xy - 0.5, first = floor(at), x = at - first, y = 1 - x;
	const float2 w0 = y * y * y / 6, w1 = 2.0 / 3 - 0.5 * x * x * (2 - x), w3 = x * x * x / 6;
	const float2 low = w0 + w1, high = 1 - low;
	const float2 a = (first - 0.5 + w1 / low) / size.xy, b = (first + 1.5 + w3 / high) / size.xy;
	return lerp(lerp(maps.SampleLevel(wrap, float3(a, layer), 0), maps.SampleLevel(wrap, float3(b.x, a.y, layer), 0), high.x),
		lerp(maps.SampleLevel(wrap, float3(a.x, b.y, layer), 0), maps.SampleLevel(wrap, float3(b, layer), 0), high.x), high.y);
}

// Where in the picture of a layer's shadows light goes through that arrives at a place, both looking along the wind.
float2 WhereThrough(CloudLayerShadow clouds, float3 place, float3 toLight)
{
	const float3 toward = ThroughClouds(toLight);
	float2 at = place.xz + toward.xz / toward.y * (clouds.Bottom - place.y);
	at.x -= clouds.Drift;
	return at / clouds.Period;
}

// Within them it is as if they got thinner upward evenly.
float LeftWithin(CloudLayerShadow clouds, float left, float height)
{
	return lerp(left, 1, saturate((height - clouds.Bottom) / (clouds.Top - clouds.Bottom)));
}

// For another layer of clouds. The light that comes through one of them is spread out when it gets to the next, so what lies
// some hundred metres around counts as well, and where nothing comes straight through some still does.
float LeftByLayer(CloudLayer above, uint layer, Texture2DArray<float> maps, SamplerState wrap, float3 place, float3 toLight)
{
	CloudLayerShadow clouds;
	clouds.Drift = above.Drift;
	clouds.Period = above.Period;
	clouds.Bottom = above.Bottom;
	clouds.Top = above.Bottom + above.Thickness;
	const float2 at = WhereThrough(clouds, place, toLight);
	const float beside = 0.12 * (clouds.Bottom - place.y) / clouds.Period;
	float left = 0;
	for (uint i = 0; i < 4; i++)
		left += 0.25 * maps.SampleLevel(wrap, float3(at + beside * float2((i & 1) ? 1 : -1, (i & 2) ? 1 : -1), layer), 0);
	return LeftWithin(clouds, lerp(0.3, 1, left), place.y);
}

float LeftByClouds(CloudShadow clouds, Texture2DArray<float> maps, SamplerState wrap, float3 place, float3 toLight)
{
	const float2 along = clouds.Along;
	const float3 there = float3(dot(place.xz, along), place.y, along.x * place.z - along.y * place.x);
	const float3 toward = float3(dot(toLight.xz, along), toLight.y, along.x * toLight.z - along.y * toLight.x);
	float left = 1;
	for (uint i = 0; i < CloudLayers; i++)
		if (clouds.Layers[i].Top > clouds.Layers[i].Bottom)
			left *= LeftWithin(clouds.Layers[i],
				SmoothlyFrom(maps, wrap, WhereThrough(clouds.Layers[i], there, toward), i), place.y);
	return left;
}
