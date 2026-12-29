#pragma once
// Suns and lamps that shine on a place that a ray has hit. Whoever includes this has declared before where g_Lights is
// bound, in which FirstShadow is 0 if a light throws shadows, g_CloudShadow, g_CloudShadows, g_CloudWrap and g_Smooth, what
// PlacedShadow.hlsli asks for, and SentOn(found, toward): how much of light that comes from there such a place sends on to
// whoever asks. ExactLamps says for how many lamps a ray each looks what is in their way.
#include "CloudShadow.hlsli"
#include "PlacedShadow.hlsli"
#include "Rays.hlsli"

// What a place that a ray has hit sends on of the light of all suns and lamps. `from`: the same place, lifted off its
// surface. `chance`: any number from 0 to 1.
float3 LightOfLamps(RayPoint found, float3 from, float chance, uint sunCount, uint lightCount)
{
	float3 light = 0;
	for (uint sun = 0; sun < sunCount; sun++)
	{
		const float3 toward = -g_Lights[sun].Direction;
		if (dot(found.Normal, toward) > 0 &&
			(g_Lights[sun].FirstShadow < 0 || DoesLightArrive(from, toward, Farthest)))
		{
			const float left = int(sun) == g_CloudShadow.Sun
								   ? LeftByClouds(g_CloudShadow, g_CloudShadows, g_CloudWrap, found.Position, toward) *
										 LeftByPlaced(g_Smooth, found.Position, toward)
								   : 1;
			light += g_Lights[sun].Color * SentOn(found, toward) * left;
		}
	}
	// The strongest ones ask whether anything is in their way, and of all the others only one, by chance.
	static const uint Exact = ExactLamps;
	uint strongest[Exact];
	float3 theirs[Exact];
	float strengths[Exact];
	for (uint i = 0; i < Exact; i++)
	{
		strongest[i] = NoTexture;
		theirs[i] = 0;
		strengths[i] = 0;
	}
	float all = 0;
	uint chosen = NoTexture;
	float3 chosenLight = 0;
	float chosenStrength = 0;
	for (uint j = sunCount; j < lightCount; j++)
	{
		const LightData lamp = g_Lights[j];
		const float3 between = lamp.Position - found.Position;
		const float squared = max(dot(between, between), 1e-4);
		const float end = saturate(1 - Square(squared * lamp.InverseRangeSquared));
		if (end <= 0)
			continue;
		const float3 toward = between / sqrt(squared);
		if (dot(found.Normal, toward) <= 0)
			continue;
		float strength = end / squared;
		if (lamp.Kind == LightIsSpot)
			strength *= Square(saturate(dot(-toward, lamp.Direction) * lamp.ConeScale + lamp.ConeOffset));
		if (strength <= 0)
			continue;
		float3 one = lamp.Color * strength * SentOn(found, toward);
		if (lamp.FirstShadow < 0)
		{
			light += one;
			continue;
		}
		uint number = j;
		float bright = Luminance(one);
		for (uint k = 0; k < Exact; k++)
			if (bright > strengths[k])
			{
				const uint lastNumber = strongest[k];
				const float3 lastLight = theirs[k];
				const float lastBright = strengths[k];
				strongest[k] = number;
				theirs[k] = one;
				strengths[k] = bright;
				number = lastNumber;
				one = lastLight;
				bright = lastBright;
			}
		if (bright <= 0)
			continue;
		all += bright;
		const float share = bright / all;
		if (chance < share)
		{
			chosen = number;
			chosenLight = one;
			chosenStrength = bright;
			chance /= share;
		}
		else
			chance = (chance - share) / (1 - share);
	}
	for (uint l = 0; l <= Exact; l++)
	{
		const uint number = l < Exact ? strongest[l] : chosen;
		if (number == NoTexture)
			continue;
		const float3 between = g_Lights[number].Position - from;
		const float distance = length(between);
		// Not quite to the end: a lamp may stand right on a floor.
		if (DoesLightArrive(from, between / distance, max(distance - length(from - found.Position), 0)))
			light += l < Exact ? theirs[l] : chosenLight * (all / chosenStrength);
	}
	return light;
}
