#pragma once
// What a surface makes of the light that falls on it, and what light comes to it from all around. Whoever includes this
// has declared before where g_Frame, g_ReflectionTable, g_SkyReflection and g_SkyDiffuse are bound, and what Probes.hlsli
// needs.
#include "Probes.hlsli"
#include "Surface.hlsli"

struct Reflection // What does not depend on the light.
{
	float3 Diffuse;
	float3 Specular; // Seen straight on.
	float Alpha;
	float3 ToEye;
	float NDotV;
	float3 Regained; // Light that bounces between microfacets more than once is lost without this (Kulla and Conty).
	float2 Table;
};

Reflection GetReflection(Surface surface, float3 toEye)
{
	Reflection reflection;
	reflection.Diffuse = surface.Color * (1 - surface.Metalness);
	reflection.Specular = lerp(0.04, surface.Color, surface.Metalness);
	reflection.Alpha = surface.Roughness * surface.Roughness;
	reflection.ToEye = toEye;
	reflection.NDotV = clamp(dot(surface.Normal, toEye), 1e-4, 1.0);
	reflection.Table =
		g_ReflectionTable.SampleLevel(g_Smooth, float2(reflection.NDotV, surface.Roughness), 0);
	const float all = reflection.Table.x + reflection.Table.y;
	reflection.Regained = 1 + reflection.Specular * (1 / max(all, 0.01) - 1);
	return reflection;
}

float3 Reflect(Surface surface, Reflection reflection, float3 toward)
{
	const float nDotL = saturate(dot(surface.Normal, toward));
	if (nDotL <= 0)
		return 0;
	const float3 between = normalize(toward + reflection.ToEye);
	const float nDotH = saturate(dot(surface.Normal, between));
	const float vDotH = saturate(dot(reflection.ToEye, between));
	const float edge = pow(1 - vDotH, 5);
	const float3 fresnel = reflection.Specular + (saturate(50 * reflection.Specular.g) - reflection.Specular) * edge;
	const float3 specular = fresnel * reflection.Regained * DistributeGgx(nDotH, reflection.Alpha) *
							VisibilityGgx(nDotL, reflection.NDotV, reflection.Alpha);
	return (reflection.Diffuse * (1 - fresnel) / Pi + specular) * nDotL;
}

float3 TurnToSky(float3 direction)
{
	return float3(dot(g_Frame.SkyTurnX, direction), direction.y, dot(g_Frame.SkyTurnZ, direction));
}

// Shade in a corner is not black: what falls in there bounces, and takes on the colour (Jimenez et al. 2016).
float3 BounceOcclusion(float visible, float3 color)
{
	const float3 a = 2.0404 * color - 0.3324, b = -4.7951 * color + 0.6417, c = 2.7552 * color + 0.6903;
	return max(visible, ((visible * a + b) * visible + c) * visible);
}

// Where the light of a place that is drawn is looked up. Whoever draws something in another shape than rays know it in
// says so before.
#ifndef PlaceForProbes
#define PlaceForProbes(volume, position) position
#endif

// Where probes know what light comes from around, that takes the place of the sky's. All with its intensity already.
void LookAround(Surface surface, float3 position, float3 mirrored, inout float3 irradiance, inout float3 reflected)
{
	const float3 sky = irradiance;
	const float3 skyAhead = g_SkyDiffuse.SampleLevel(g_Smooth, TurnToSky(mirrored), 0).rgb * g_Frame.SkyLight;
	float3 around = 0, ahead = 0;
	float left = 1;
	for (uint i = 0; i < g_Frame.ProbeVolumes && left > 0; i++)
	{
		const ProbeVolume volume = g_ProbeVolumes[i];
		float share;
		const ProbeLight light = SampleVolume(volume, PlaceForProbes(volume, position), surface.Normal,
			surface.FlatNormal, mirrored, true, share);
		share *= FadeOf(volume, position);
		if (share <= 0)
			continue;
		// What is in it beside the sky has bounced.
		const float more = volume.Intensity - 1;
		around += (light.Around.rgb + more * max(light.Around.rgb - light.Around.a * sky, 0)) * share * left;
		// The sky is mirrored as sharply as ever, as much of it as is seen there, and what else there is only roughly.
		const float3 bounced = max(light.Mirrored.rgb - light.Mirrored.a * skyAhead, 0) * volume.Intensity;
		ahead += (light.Mirrored.a * reflected + bounced) * share * left;
		left *= 1 - share;
	}
	irradiance = around + sky * left;
	reflected = ahead + reflected * left;
}

// How much of what a surface mirrors is found by rays, where that is done: all of it as long as something can be recognised
// in it.
float ShareOfRays(float roughness)
{
	return 1 - smoothstep(0.4, 0.6, roughness);
}

// Reflections are hidden where the corner is, the more so the smoother the surface (Lagarde and de Rousiers 2014).
float MirrorOcclusion(Reflection reflection, float visible)
{
	return saturate(pow(reflection.NDotV + visible, exp2(-16 * reflection.Alpha - 1)) - 1 + visible);
}

// `traced`: this share of what it mirrors is left out, and `mirrored` is what that has to be multiplied with. What is in
// the way of rays they find out themselves, so for them only its own occlusion counts.
float3 LightFromSky(Surface surface, Reflection reflection, float3 position, float screenOcclusion, float traced,
	out float3 mirroredByRays)
{
	const float visible = min(surface.Occlusion, screenOcclusion);
	float3 irradiance = g_SkyDiffuse.SampleLevel(g_Smooth, TurnToSky(surface.Normal), 0).rgb;
	const float3 mirrored = reflect(-reflection.ToEye, surface.Normal);
	float3 reflected =
		g_SkyReflection.SampleLevel(g_Smooth, TurnToSky(mirrored), surface.Roughness * g_Frame.SkyLastMip).rgb;
	float strength = g_Frame.SkyLight;
	if (g_Frame.ProbeVolumes > 0)
	{
		irradiance *= strength;
		reflected *= strength;
		strength = 1;
		LookAround(surface, position, mirrored, irradiance, reflected);
	}

	// Fdez-Aguera 2019: what is reflected once, and what is after more bounces between the microfacets.
	const float3 once = reflection.Specular * reflection.Table.x + reflection.Table.y;
	const float lost = 1 - (reflection.Table.x + reflection.Table.y);
	const float3 average = reflection.Specular + (1 - reflection.Specular) / 21;
	const float3 more = once * average / (1 - average * lost) * lost;
	const float3 diffuse = reflection.Diffuse * (1 - once - more) + more;

	const float hidden = MirrorOcclusion(reflection, visible);
	const float horizon = Square(saturate(1 + 1.3 * dot(mirrored, surface.FlatNormal)));
	mirroredByRays = 0;
	if (traced > 0)
	{
		mirroredByRays = once * (MirrorOcclusion(reflection, surface.Occlusion) * traced);
		reflected *= 1 - traced;
	}
	return (diffuse * irradiance * BounceOcclusion(visible, surface.Color) + once * reflected * hidden * horizon) *
		   strength;
}
