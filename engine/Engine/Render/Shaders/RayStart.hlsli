#pragma once
// Where rays begin that leave what a pixel shows. Whoever includes this has declared g_Frame and g_Normals before.
#include "Rays.hlsli"
#include "SeenPlace.hlsli"

struct SeenPoint
{
	bool IsThere; // Otherwise there is only sky.
	float Distance; // Along the view.
	float3 Position;
	float3 Normal; // Of the surface without its normal map.
	float3 ToEye;
};

SeenPoint PointAt(uint2 pixel, float distance)
{
	SeenPoint seen;
	seen.IsThere = distance < Nothing && all(pixel < uint2(g_Frame.ScreenSize));
	seen.Distance = distance;
	seen.Position = FromView(PlaceAt(pixel + 0.5, distance));
	seen.Normal = UnpackNormal(g_Normals.Load(int3(pixel, 0)));
	seen.ToEye = g_Frame.IsOrthographic ? -g_Frame.CameraForward : normalize(g_Frame.CameraPosition - seen.Position);
	return seen;
}

// The ground that is drawn follows the eye with every step, and that of the rays does not. A place on it may be under that
// one, and would be in its shadow, so a ray begins on top of it. What is deeper than the two ever differ lies in a cellar.
float3 StartOfRays(SeenPoint seen, bool hasGround)
{
	const float lift = LeastLift(seen.Position) + 0.25 / PixelsPerMetre(seen.Distance);
	float3 from = seen.Position + seen.Normal * lift;
	if (hasGround)
	{
		// TerrainRays.cpp goes by the same distance.
		const float distance = g_Frame.IsOrthographic ? 0.866 * HeightOfView(0) : seen.Distance;
		const float up = WayUpToGround(from, 1 + distance / 16);
		if (up >= 0)
			from.y += up + lift;
	}
	return from;
}

// Points spread evenly over a square, for pixels that are looked at together: the four in a square have one in each quarter
// of it, the sixteen in the next larger one in each sixteenth, and so on up to 16 x 16 (Sobol). Those of another ray are the
// same ones moved along.
float2 SpreadOver(uint2 pixel, uint ray)
{
	uint index = 0;
	for (uint bit = 0; bit < 4; bit++)
		index |= (pixel.x >> bit & 1) << (2 * bit) | (pixel.y >> bit & 1) << (2 * bit + 1);
	uint second = 0;
	for (uint bits = index, direction = 1u << 31; bits != 0; bits >>= 1, direction ^= direction >> 1)
		if (bits & 1)
			second ^= direction;
	const float2 at = float2(reversebits(index), second) * 2.3283064365386963e-10 + 0.5 / 256;
	return frac(at + ray * float2(0.7548776662466927, 0.5698402909980532));
}

// Which neighbours are looked at together: a square of 5 x 5, of which the outermost count half when all of it counts.
static const int CleanReach = 2;

// How much one of them counts, so many steps away, when all within `reach` of them do.
float ShareOfNeighbour(int2 away, float reach)
{
	const float2 inside = saturate(reach + 0.5 - abs(float2(away)));
	return inside.x * inside.y;
}

// Whether they are on the same surface, from 1 down to 0.
float IsAlike(SeenPoint seen, float3 place, uint2 there)
{
	const float nearby = 0.0173 * HeightOfView(seen.Distance); // So far from the surface's plane still counts as the same.
	return saturate(1 - abs(dot(place - seen.Position, seen.Normal)) / nearby) *
		   pow(saturate(dot(seen.Normal, UnpackNormal(g_Normals.Load(int3(there, 0))))), 8);
}
