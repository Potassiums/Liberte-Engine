#pragma once
// Light that comes from all around, looked up between the probes that know it. Whoever includes this has declared before
// where g_ProbeVolumes, g_ProbePlaces, g_ProbeLight, g_ProbeSight and g_Smooth are bound.
#include "ProbeTypes.hlsli"

float3 TurnToBox(ProbeVolume volume, float3 direction)
{
	return float3(dot(volume.AxisX, direction), dot(volume.AxisY, direction), dot(volume.AxisZ, direction));
}

float3 TurnFromBox(ProbeVolume volume, float3 direction)
{
	return volume.AxisX * direction.x + volume.AxisY * direction.y + volume.AxisZ * direction.z;
}

float3 ToGrid(ProbeVolume volume, float3 position)
{
	const float4 at = float4(position, 1);
	return float3(dot(volume.GridRow0, at), dot(volume.GridRow1, at), dot(volume.GridRow2, at));
}

uint ProbeNumber(ProbeVolume volume, uint3 cell)
{
	return volume.First + (cell.z * volume.Count.y + cell.y) * volume.Count.x + cell.x;
}

// Light and how much of the sky is in it, for a direction in the box.
float4 SampleProbe(uint probe, float2 packed)
{
	const float2 tile = float2(probe % ProbeTilesAcross, probe / ProbeTilesAcross) * ProbeTexels;
	uint2 size;
	g_ProbeLight.GetDimensions(size.x, size.y);
	return g_ProbeLight.SampleLevel(g_Smooth, (tile + 0.5 + (packed * 0.5 + 0.5) * (ProbeTexels - 1)) / size, 0);
}

// Between two of the places about which a probe knows how deep they lie behind what it sees, in metres.
float SightStep(ProbeVolume volume)
{
	return max(volume.Spacing.x, max(volume.Spacing.y, volume.Spacing.z)) * 2 / (SightSize - 1);
}

// How much of a place, given in cells from the probe's own one, it sees: all of it up to a little way behind the first
// surface, so that this is still true in a corner between walls that stand at a slant. Then soon nothing. Depths, unlike
// yes and no, can be mixed between places and stay right for an even wall, however it stands.
float SeesPlace(uint probe, float3 away)
{
	const float3 block = float3(probe % SightsAcross, probe / SightsAcross % SightsDown,
							 probe / (SightsAcross * SightsDown)) *
						 SightSize;
	uint3 size;
	g_ProbeSight.GetDimensions(size.x, size.y, size.z);
	const float3 at = saturate(away * 0.5 + 0.5) * (SightSize - 1) + 0.5;
	const float steps = (g_ProbeSight.SampleLevel(g_Smooth, (block + at) / size, 0) - 0.5) * 4;
	return 1 - smoothstep(0.3, 0.7, steps);
}

struct ProbeLight // From around two directions, with how much of the sky is in it.
{
	float4 Around;	 // The normal,
	float4 Mirrored; // and where a mirror would look.
};

float FadeAt(float inside, float fade)
{
	return fade > 0 ? smoothstep(0, fade, inside) : 1;
}

// How much a volume that fades still has to say in what is drawn: at its sides nothing. Rays do not ask for it, because
// the probes at its sides know well what they see, and the light in the middle is to stay as it is.
float FadeOf(ProbeVolume volume, float3 position)
{
	const float3 grid = ToGrid(volume, position);
	const float3 inside = min(grid, volume.Count - 1 - grid) + 0.5;
	return FadeAt(inside.x, volume.FadeX) * FadeAt(inside.z, volume.FadeZ);
}

// `share`: how much this volume has to say there, from 1 in its box down to 0 half a cell away from it. All of that is
// within a cell of the outer probes, and so far they know what they see. What ends where the box does and looks out of it
// belongs to the outside: no probe stands before it.
ProbeLight SampleVolume(ProbeVolume volume, float3 position, float3 normal, float3 flatNormal, float3 mirrored,
	bool needsMirrored, out float share)
{
	ProbeLight sum = (ProbeLight)0;
	const float3 last = volume.Count - 1;
	const float3 grid = ToGrid(volume, position);
	const float3 beyond = max(-grid, grid - last) - 0.5;
	share = saturate(1 - 2 * max(beyond.x, max(beyond.y, beyond.z)));
	if (share <= 0)
		return sum;

	const float3 flatInBox = TurnToBox(volume, flatNormal), normalInBox = TurnToBox(volume, normal);
	const float2 around = PackNormal(normalInBox), ahead = PackNormal(TurnToBox(volume, mirrored));
	const float3 lift = 0.5 * SightStep(volume) / volume.Spacing;
	const float3 lifted = grid + flatInBox * lift;
	const float3 looksOut = (max(-lifted, lifted - last) - 0.5 - max(beyond, 0)) / lift;
	share *= saturate(1 - max(looksOut.x, max(looksOut.y, looksOut.z)));
	if (share <= 0)
		return sum;
	const float3 at = clamp(lifted, 0, last);
	const uint3 low = uint3(min(floor(at), max(last - 1, 0)));
	const float3 part = at - low;
	float all = 0, seen = 0;
	for (uint corner = 0; corner < 8; corner++)
	{
		const uint3 step = uint3(corner, corner >> 1, corner >> 2) & 1;
		const uint3 cell = min(low + step, uint3(last));
		const float3 near = select(step == 1, part, 1 - part);
		float weight = near.x * near.y * near.z;
		if (weight <= 0)
			continue;
		const uint probe = ProbeNumber(volume, cell);
		const float4 place = g_ProbePlaces[probe]; // How far it was moved, in cells, and whether it is of any use.
		if (place.w <= 0)
			continue;
		weight *= SeesPlace(probe, lifted - cell);
		if (weight <= 0)
			continue;
		seen += weight;
		// Probes behind the surface see little of what it sees.
		const float3 toProbe = cell + place.xyz - grid;
		weight *= Square(dot(normalize(toProbe * volume.Spacing + 1e-6), normalInBox) * 0.5 + 0.5) + 0.05;
		// Those that stand far before it are nearer than it to all that is bright on the other side of the room, and would
		// make every wall too bright. So one close to its plane counts for more, however far it is along the surface.
		weight /= Square(abs(dot(toProbe, flatInBox)) + 0.15);
		all += weight;
		sum.Around += SampleProbe(probe, around) * weight;
		if (needsMirrored)
			sum.Mirrored += SampleProbe(probe, ahead) * weight;
	}
	// Where no probe looks no light is known either, and it is better dark than bright from somewhere else.
	const float known = smoothstep(0, 1e-3, seen) / max(all, 1e-9);
	sum.Around *= known;
	sum.Mirrored *= known;
	return sum;
}
