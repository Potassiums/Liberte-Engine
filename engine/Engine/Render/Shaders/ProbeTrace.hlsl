// Finds out what probes see: whether they stand well, which places around them they look at, and what light comes to them.
// docs/GLOBAL_ILLUMINATION.md tells how all of it works together.
#include "Rays.hlsli"
#include "ProbeTypes.hlsli"

[[vk::push_constant]] ConstantBuffer<ProbePush> g_Push : register(b0);
StructuredBuffer<LightData> g_Lights : register(t5); // First the suns. FirstShadow is 0 if it throws shadows.
TextureCube<float4> g_SkyPicture : register(t6);
TextureCube<float4> g_SkyDiffuse : register(t7);
StructuredBuffer<ProbeVolume> g_ProbeVolumes : register(t8);
StructuredBuffer<float4> g_ProbePlaces : register(t9);
Texture2D<float4> g_ProbeLight : register(t10);
Texture3D<float> g_ProbeSight : register(t11);
StructuredBuffer<uint> g_ProbeList : register(t12);
SamplerState g_Smooth : register(s18);
#include "Probes.hlsli"

RWStructuredBuffer<uint2> g_Slots : register(u0); // PackLight, for each probe, slot and pixel.
[[vk::image_format("rgba32f")]] RWTexture2D<float4> g_LightOut : register(u1);
[[vk::image_format("r8")]] RWTexture3D<float> g_SightOut : register(u2);
RWStructuredBuffer<float4> g_PlacesOut : register(u3);

static const float Farthest = 1e5;
static const float Brightest = 1e8;

struct Probe
{
	ProbeVolume Volume;
	uint Number;
	uint Own; // Its number in the volume.
	float3 Cell;
};

Probe GetProbe(uint listed)
{
	Probe probe;
	probe.Number = g_ProbeList[g_Push.FirstListed + listed];
	uint volume = 0;
	while (volume + 1 < g_Push.VolumeCount && g_ProbeVolumes[volume + 1].First <= probe.Number)
		volume++;
	probe.Volume = g_ProbeVolumes[volume];
	probe.Own = probe.Number - probe.Volume.First;
	const uint across = probe.Volume.Count.x, down = probe.Volume.Count.y;
	probe.Cell = float3(probe.Own % across, probe.Own / across % down, probe.Own / (across * down));
	return probe;
}

float3 FromGrid(ProbeVolume volume, float3 at)
{
	// The rows lead the other way and are upright on each other, so this is their inverse.
	const float3 moved = (at - float3(volume.GridRow0.w, volume.GridRow1.w, volume.GridRow2.w)) * volume.Spacing;
	return TurnFromBox(volume, moved);
}

// Points spread evenly over a square, also each 64 that follow each other (Sobol). Each probe has them somewhere else.
float2 PointOf(uint index, uint own)
{
	uint second = 0;
	for (uint bits = index, direction = 1u << 31; bits != 0; bits >>= 1, direction ^= direction >> 1)
		if (bits & 1)
			second ^= direction;
	const float2 at = float2(reversebits(index), second) * 2.3283064365386963e-10;
	return frac(at + float2(own * 0.7548776662466927 % 1.0, own * 0.5698402909980532 % 1.0));
}

float3 DirectionOf(uint index, uint own)
{
	const float2 at = PointOf(index, own);
	const float z = 1 - 2 * at.x, across = sqrt(saturate(1 - z * z)), turn = 2 * Pi * at.y;
	return float3(across * cos(turn), across * sin(turn), z);
}

// --- where a probe stands ---

groupshared float4 s_Hits[ProbeRays]; // The direction in the box, and how far: below 0 if what was hit was seen from behind.
groupshared float3 s_Offset;		  // In metres along the box.
groupshared bool s_IsInside;

static const float MostOffset = 0.45;	// Of the way to the next probe.
static const float LeastDistance = 0.1; // The same: as far a probe keeps away from walls.

[numthreads(ProbeRays, 1, 1)]
void PlaceMain(uint3 group : SV_GroupID, uint ray : SV_GroupIndex)
{
	const Probe probe = GetProbe(group.x);
	const float3 spacing = probe.Volume.Spacing;
	const float distance = LeastDistance * min(spacing.x, min(spacing.y, spacing.z));
	if (ray == 0)
	{
		s_Offset = 0;
		s_IsInside = false;
	}
	GroupMemoryBarrierWithGroupSync();
	[loop] for (uint round = 0; round < 4; round++)
	{
		const float3 direction = DirectionOf(ray, 0);
		const float3 from = FromGrid(probe.Volume, probe.Cell + s_Offset / spacing);
		const RayHit hit = TraceRay(from, TurnFromBox(probe.Volume, direction), Farthest);
		const bool isBehind = hit.IsHit && !hit.IsFront && !IsTwoSided(hit);
		s_Hits[ray] = float4(direction, !hit.IsHit ? Farthest : isBehind ? -hit.Distance : hit.Distance);
		GroupMemoryBarrierWithGroupSync();
		if (ray == 0)
		{
			uint behind = 0;
			float nearest = Farthest, best = Farthest;
			float3 away = 0, out_ = 0;
			for (uint i = 0; i < ProbeRays; i++)
			{
				const float4 one = s_Hits[i];
				if (one.w < 0)
				{
					behind++;
					const float3 beyond = s_Offset + one.xyz * (distance - one.w);
					if (-one.w < best && all(abs(beyond) <= spacing * MostOffset))
					{
						best = -one.w;
						out_ = beyond;
					}
				}
				else if (one.w < nearest)
				{
					nearest = one.w;
					away = -one.xyz;
				}
			}
			s_IsInside = behind * 4 > ProbeRays;
			if (s_IsInside)
			{
				if (best < Farthest) // Out through the nearest wall.
					s_Offset = out_;
			}
			else if (nearest < distance && round < 3) // The last one only looks whether it is out.
				s_Offset = clamp(s_Offset + away * (distance - nearest), -spacing * MostOffset, spacing * MostOffset);
		}
		GroupMemoryBarrierWithGroupSync();
	}
	if (ray == 0)
		g_PlacesOut[probe.Number] = float4(s_Offset / spacing, s_IsInside ? 0 : 1);
}

// --- what it looks at ---

[numthreads(4, 4, 4)]
void SeeMain(uint3 group : SV_GroupID, uint3 inGroup : SV_GroupThreadID)
{
	const Probe probe = GetProbe(group.y);
	const uint3 part = uint3(group.x % 3, group.x / 3 % 3, group.x / 9) * 4 + inGroup;
	const float4 place = g_ProbePlaces[probe.Number];
	const float3 from = FromGrid(probe.Volume, probe.Cell + place.xyz);
	const float3 to = FromGrid(probe.Volume, probe.Cell + part * (2.0 / (SightSize - 1)) - 1);
	const uint3 block = uint3(probe.Number % SightsAcross, probe.Number / SightsAcross % SightsDown,
							probe.Number / (SightsAcross * SightsDown)) *
						SightSize;
	const float step = SightStep(probe.Volume);
	g_SightOut[block + part] = place.w > 0 ? 0.5 + DepthBehind(from, to, 2 * step) / (4 * step) : 1;
}

// --- the light that comes to it ---

float3 TurnToSky(float3 direction)
{
	return float3(dot(g_Push.SkyTurnX, direction), direction.y, dot(g_Push.SkyTurnZ, direction));
}

// All light that a place gets from suns and lamps, as if it were white and threw it in every direction.
float3 LightOfLamps(RayPoint found, float3 from, float chance)
{
	float3 light = 0;
	for (uint i = 0; i < g_Push.SunCount; i++)
	{
		const float cosine = dot(found.Normal, -g_Lights[i].Direction);
		if (cosine > 0 && (g_Lights[i].FirstShadow < 0 || DoesLightArrive(from, -g_Lights[i].Direction, Farthest)))
			light += g_Lights[i].Color * cosine;
	}
	// The strongest ones ask whether anything is in their way, and of all the others only one, by chance.
	static const uint Exact = 3;
	uint strongest[Exact] = {NoTexture, NoTexture, NoTexture};
	float3 theirs[Exact] = {(float3)0, (float3)0, (float3)0};
	float strengths[Exact] = {0.0, 0.0, 0.0};
	float all = 0;
	uint chosen = NoTexture;
	float3 chosenLight = 0;
	float chosenStrength = 0;
	for (uint j = g_Push.SunCount; j < g_Push.LightCount; j++)
	{
		const LightData lamp = g_Lights[j];
		const float3 between = lamp.Position - found.Position;
		const float squared = max(dot(between, between), 1e-4);
		const float end = saturate(1 - Square(squared * lamp.InverseRangeSquared));
		if (end <= 0)
			continue;
		const float3 toward = between / sqrt(squared);
		float strength = end / squared * saturate(dot(found.Normal, toward));
		if (lamp.Kind == LightIsSpot)
			strength *= Square(saturate(dot(-toward, lamp.Direction) * lamp.ConeScale + lamp.ConeOffset));
		if (strength <= 0)
			continue;
		float3 one = lamp.Color * strength;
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

// What the probes knew after the last round, and the sky where there are none.
float3 LightAround(float3 position, float3 normal, float3 flatNormal)
{
	float3 light = 0;
	float left = 1;
	for (uint i = 0; i < g_Push.VolumeCount && left > 0; i++)
	{
		float share;
		const ProbeLight known =
			SampleVolume(g_ProbeVolumes[i], position, normal, flatNormal, normal, false, share);
		light += known.Around.rgb * share * left;
		left *= 1 - share;
	}
	if (left > 0)
		light += g_SkyDiffuse.SampleLevel(g_Smooth, TurnToSky(normal), 0).rgb * g_Push.SkyLight * left;
	return light;
}

// How much of the light is sent back altogether, by what is under the surface and by the surface itself. That is what
// Reflect of Lighting.hlsli makes of it on average over all directions, to which these numbers were fitted.
float3 SentBack(RayPoint found)
{
	const float3 specular = lerp(0.04, found.Color, found.Metalness);
	const float squared = Square(found.Roughness);
	const float all = 1 - 0.59 * squared; // Of light on a perfect mirror that bounces once only between its microfacets.
	const float edge = exp2(-4.8 * squared) / 21;
	const float3 mirrored = (specular * (all - edge) + edge) * (1 + specular * (1 / all - 1));
	const float3 entering = 1 - (specular + (1 - specular) * 0.0037);
	// Nothing in the world sends back more than this, and light that hardly ever ends would take that long to find.
	return min(found.Color * (1 - found.Metalness) * entering + mirrored, 0.95);
}

float4 LightAlong(Probe probe, float3 from, uint index)
{
	const float3 direction = TurnFromBox(probe.Volume, DirectionOf(index, probe.Own));
	const RayHit hit = TraceRay(from, direction, Farthest);
	if (!hit.IsHit)
		return float4(g_SkyPicture.SampleLevel(g_Smooth, TurnToSky(direction), g_Push.SkyMip).rgb * g_Push.SkyLight, 1);
	if (!hit.IsFront && !IsTwoSided(hit))
		return 0; // From behind there is nothing to see of it.
	const float width = hit.Distance * 0.15; // Of a ray among 512 that share the sphere.
	const RayPoint found = ReadPoint(hit, from, direction, width);
	const float3 size = abs(found.Position);
	// Far from the middle of the world places are known less exactly.
	const float3 lifted = found.Position + found.FlatNormal * (1e-3 + 1e-5 * max(size.x, max(size.y, size.z)));
	const float chance = frac(PointOf(index, probe.Own).x * 61.8033988749895 + probe.Own * 0.61803398875);
	const float3 arriving = LightOfLamps(found, lifted, chance) / Pi +
							LightAround(found.Position, found.Normal, found.FlatNormal);
	return float4(clamp(found.Emission + arriving * SentBack(found), 0, Brightest), 0);
}

groupshared float4 s_Light[ProbeRays];
groupshared float3 s_Directions[ProbeRays];

float3 DirectionOfTexel(uint2 texel)
{
	return UnpackNormal(texel / (ProbeTexels - 1.0) * 2 - 1);
}

[numthreads(ProbeRays, 1, 1)]
void TraceMain(uint3 group : SV_GroupID, uint ray : SV_GroupIndex)
{
	const Probe probe = GetProbe(group.x);
	const float4 place = g_ProbePlaces[probe.Number];
	const uint index = g_Push.RayOffset + g_Push.Slot * ProbeRays + ray;
	s_Directions[ray] = DirectionOf(index, probe.Own);
	s_Light[ray] = place.w > 0 ? LightAlong(probe, FromGrid(probe.Volume, probe.Cell + place.xyz), index) : 0;
	GroupMemoryBarrierWithGroupSync();
	if (ray >= ProbeTexels * ProbeTexels)
		return;
	const float3 normal = DirectionOfTexel(uint2(ray % ProbeTexels, ray / ProbeTexels));
	float4 sum = 0;
	float weights = 0;
	for (uint i = 0; i < ProbeRays; i++)
	{
		const float weight = saturate(dot(normal, s_Directions[i]));
		sum += s_Light[i] * weight;
		weights += weight;
	}
	g_Slots[(probe.Number * ProbeSlots + g_Push.Slot) * ProbeTexels * ProbeTexels + ray] = PackLight(sum / weights);
}

// --- the average of the last rounds, as it is looked up ---

[numthreads(ProbeTexels, ProbeTexels, 1)]
void ResolveMain(uint3 group : SV_GroupID, uint3 inGroup : SV_GroupThreadID)
{
	const uint number = g_ProbeList[g_Push.FirstListed + group.x];
	float4 sum = 0;
	for (uint slot = g_Push.Slot; slot < g_Push.Slot + g_Push.Slots; slot++)
		sum += UnpackLight(
			g_Slots[(number * ProbeSlots + slot) * ProbeTexels * ProbeTexels + inGroup.y * ProbeTexels + inGroup.x]);
	const uint2 tile = uint2(number % ProbeTilesAcross, number / ProbeTilesAcross) * ProbeTexels;
	g_LightOut[tile + inGroup.xy] = sum / max(g_Push.Slots, 1);
}
