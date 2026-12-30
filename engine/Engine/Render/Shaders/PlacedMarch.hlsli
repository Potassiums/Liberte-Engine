#pragma once
// Follows a ray through the clouds that somebody has put somewhere, among those of the sky if there are any. Whoever includes
// this has declared before, beside what CloudMarch.hlsli and PlacedCloud.hlsli ask for, where g_PlacedLight, g_PlacedOthers and
// g_SkyDiffuse are bound.
#include "CloudMarch.hlsli"
#include "PlacedCloud.hlsli"

struct PlacedLit // What shines on them, in the world.
{
	float3 ToLight;
	bool HasAir;
	float3 FromSky;
	float3 FromGround;
};

PlacedLit WhatShinesOnPlaced(SamplerState smooth, bool hasAir)
{
	const float2 along = g_CloudSky.Along;
	const float3 toLight = g_CloudSky.ToLight;
	PlacedLit lit;
	lit.ToLight = float3(along.x * toLight.x - along.y * toLight.z, toLight.y, along.y * toLight.x + along.x * toLight.z);
	lit.HasAir = hasAir;
	lit.FromSky = g_CloudSky.FromSky;
	lit.FromGround = g_CloudSky.FromGround;
	if (!hasAir)
	{
		lit.FromSky = g_SkyDiffuse.SampleLevel(smooth, float3(0, 1, 0), 0).rgb * g_Frame.SkyLight;
		lit.FromGround = g_SkyDiffuse.SampleLevel(smooth, float3(0, -1, 0), 0).rgb * g_Frame.SkyLight;
	}
	return lit;
}

struct PlacedWalk // As CloudWalk, but of all of these clouds at once.
{
	uint4 Met; // Those whose boxes the ray has not left yet.
	float Way, End;
	float Beyond; // Where the next one begins that something solid stands before.
	float Unit; // Of the smallest cloud where it has got to.
	float Next; // Where the box of another one begins, and the unit of that.
	float NextUnit;
	float Clear, Outside, By, Found;
	uint Taken, Inside;
	bool IsClose;
	float Depth;
	float2 Around;
	float3 Sun;
	float3 Light;
	float Ways, Weights, First; // Where the first cloud begins.
};

// How long a short step is, in units: from so close by that one sees through its edge, a cloud needs shorter ones.
float PlacedStep(float way, float unit)
{
	return lerp(0.01, 0.03, saturate(way / unit * 0.4));
}

// `ray`: in the world. When Way is not below End afterwards, it does not meet any of `clouds`.
PlacedWalk BeginAmongPlaced(uint4 clouds, CloudRay ray)
{
	PlacedWalk walk = (PlacedWalk)0;
	walk.Way = walk.Next = 1e9;
	walk.Beyond = 1e30;
	while (any(clouds != 0))
	{
		const uint number = NextOf(clouds);
		const PlacedCloud cloud = g_PlacedClouds[number];
		const float2 ways = WayThroughBox(InBox(cloud, ray.From), TurnToBox(cloud, ray.Direction));
		const float first = max(ways.x, 0), last = min(ways.y, ray.Farthest);
		if (ways.y > max(first, ray.Farthest))
			walk.Beyond = min(walk.Beyond, max(first, ray.Farthest));
		if (last <= first)
			continue;
		walk.Met[number / 32] |= 1u << (number % 32);
		if (first < walk.Way)
		{
			walk.Next = walk.Way;
			walk.NextUnit = walk.Unit;
			walk.Way = first;
			walk.Unit = cloud.Unit;
		}
		else if (first == walk.Way)
			walk.Unit = min(walk.Unit, cloud.Unit);
		else if (first < walk.Next)
		{
			walk.Next = first;
			walk.NextUnit = cloud.Unit;
		}
		walk.End = max(walk.End, last);
	}
	walk.Outside = walk.Way;
	walk.IsClose = walk.Way <= 0;
	walk.By = walk.IsClose ? 0 : -1;
	return walk;
}

// One step. It is the same as StepOn takes in a layer of the sky, and what is said there holds here too.
void StepAmongPlaced(inout PlacedWalk walk, inout float left, CloudRay ray, PlacedLit lit)
{
	const float still = max(int(ray.Steps - walk.Taken), 1);
	const float toNext = walk.Next - walk.Way;
	const bool isThere = toNext <= 1e-5 * walk.Way;
	if (isThere)
		walk.Unit = min(walk.Unit, walk.NextUnit);
	float fine = max(walk.Unit * PlacedStep(walk.Way, walk.Unit), walk.Way * ray.Widening);
	if (2 * still < ray.Steps) // Or what is behind the last cloud that it gets to would be lost.
		fine = max(fine, (walk.End - walk.Way) / (2 * still));
	walk.Taken++;
	float length =
		min(fine * (walk.IsClose ? 2 - saturate(2 * left) : clamp(walk.Clear / fine, 2, LongStep)), walk.End - walk.Way);
	// The step of a large cloud can be longer than a small one is. So none goes past where another box begins, as long as there
	// are many left. Where one begins, only a tiny step finds out whether another begins right behind.
	if (4 * still > ray.Steps)
		length = min(length, isThere ? 1e-4 * walk.Way : toNext);
	const float way = walk.Way + (walk.IsClose ? 0.5 : ray.Chance) * length;
	const float3 place = ray.From + ray.Direction * way;

	// What there is of each cloud. Where two reach into each other both count, and the light is that of the denser one.
	float clear = 1e9, edge = -1e9, smallest = 1e9, extinction = 0, most = 0, open = 1, softest = 0, mipThere = 0;
	walk.Next = 1e9;
	float3 color = 0, there = 0;
	uint densest = 0;
	uint4 clouds = walk.Met;
	while (any(clouds != 0))
	{
		const uint number = NextOf(clouds);
		const PlacedCloud cloud = g_PlacedClouds[number];
		const float3 inBox = InBox(cloud, place);
		const float2 ways = WayThroughBox(inBox, TurnToBox(cloud, ray.Direction));
		if (ways.y <= 0)
		{
			walk.Met[number / 32] &= ~(1u << (number % 32));
			continue;
		}
		if (ways.x > 0)
		{
			clear = min(clear, ways.x);
			edge = max(edge, -ways.x);
			if (way + ways.x < walk.Next)
			{
				walk.Next = way + ways.x;
				walk.NextUnit = cloud.Unit;
			}
			continue;
		}
		const float unit = cloud.Unit, bump = MostBump * cloud.Detail, outline = InsideOutline(cloud, inBox);
		const float mip = log2(max(way * ray.Finest, fine * 0.4) / unit * (128 / BumpPeriod)), soft = max(0.02, fine / unit * 2.5);
		float density = 0, one = 1, within = outline, inside = outline;
		if (outline >= -bump)
			density = DensityInside(cloud, inBox, outline, mip, fine < 0.09 * unit, soft, 0, one, within, inside);
		smallest = min(smallest, unit);
		edge = max(edge, inside * unit);
		if (density <= 0.002)
		{
			// Between the texels of a long cloud, which are far apart, it can be nearer than they say.
			const float near = 0.02 * max(cloud.Half.x, max(cloud.Half.y, cloud.Half.z));
			clear = min(clear, unit * (outline < -bump ? max(-bump - outline - near, 0) * 0.7
													   : max(-within, 0) / (1 + 9 * bump / BumpPeriod)));
			continue;
		}
		const float here = density * cloud.Density / unit;
		extinction += here;
		color += here * cloud.Color;
		if (here > most)
		{
			most = here;
			densest = number;
			open = one;
			there = inBox;
			softest = soft;
			mipThere = mip;
		}
	}
	if (smallest < 1e8)
		walk.Unit = smallest;
	if (most <= 0)
	{
		walk.Clear = clear;
		walk.Outside = way;
		walk.By = min(edge, 0);
		walk.IsClose = walk.By < 0 && walk.Found > way;
		walk.Way = walk.IsClose ? max(walk.Found - 0.5 * fine, way) : max(walk.Way + length, way + walk.Clear);
		return;
	}
	if (walk.By < 0 || !walk.IsClose)
	{
		const float apart = way - walk.Outside, by = max(walk.By, -1.5 * apart);
		const float begin = walk.Outside + apart * by / (by - max(edge, 1e-6));
		const bool isExact = apart < 2.5 * fine;
		walk.Way = isExact ? begin : max(begin - fine, walk.Outside);
		walk.By = isExact ? 0 : walk.By;
		walk.Found = way;
		walk.IsClose = true;
		walk.Inside = 0;
		return;
	}

	if (walk.Inside < 2 || walk.Inside % 2 == 0)
	{
		const PlacedCloud cloud = g_PlacedClouds[densest];
		const float3 toward = TurnToBox(cloud, lit.ToLight) * cloud.Unit;
		const float reach = 0.32;
		const uint looks = fine < 0.05 * cloud.Unit && left > 0.35 ? 4 : 2;
		float depth = 0, last = 0;
		for (uint i = 1; i <= looks; i++)
		{
			const float next = reach * (looks == 4 ? Square(i * 0.25) : i == 1 ? 0.2 : 1);
			depth += DensityAt(cloud, there + toward * ((last + next) * 0.5), mipThere + i * (1.6 / looks),
						 i < looks && fine < 0.09 * cloud.Unit, softest, max(0.5 * (next - last - softest), 0)) *
					 (next - last);
			last = next;
		}
		depth *= cloud.Density;
		const float3 beyond = there + toward * reach;
		if (all(abs(beyond) < 1))
			depth += g_PlacedLight.SampleLevel(g_Clamp, InSlot(cloud, beyond, PlacedLightTexels), 0).r;
		const float3 inTables = InSlot(cloud, there, PlacedLightTexels);
		walk.Depth = depth + g_PlacedOthers.SampleLevel(g_Clamp, inTables, 0);
		walk.Around = g_PlacedLight.SampleLevel(g_Clamp, inTables, 0).gb;
		walk.Sun = g_CloudSky.Light;
		if (lit.HasAir)
			walk.Sun *= LightThrough(g_Through, g_Clamp, max(place.y, 0) * 0.001, lit.ToLight.y);
	}
	walk.Inside++;
	if (walk.Weights <= 0)
		walk.First = walk.Way;
	const float kept = exp(-extinction * length), here = left * (1 - kept);
	walk.Light += here * (color / extinction) * LightInCloud(walk.Sun, walk.Depth, walk.Around, lit.FromSky, lit.FromGround, open, ray);
	walk.Ways += here * way;
	walk.Weights += here;
	left *= kept;
	walk.Way += length;
}

struct SeenOfClouds
{
	float3 Light;	 // That they send,
	float Left;		 // and how much of what is behind them is seen.
	float SkyShare;	 // How much of what they hide is hidden by those of the sky.
	float SkyWay;	 // How far away those are, and those that somebody has put somewhere.
	float PlacedWay;
	float2 Open; // From where to where on the ray anything solid could stand, and as much would be seen of them.
	float First; // Where on the ray the first one begins. 0: there is none.
};

// What is seen of `placed` clouds from there, and of those of the sky if `hasSky`.
SeenOfClouds CloudsAlong(uint4 placed, bool hasSky, SamplerState smooth, float3 from, float3 direction, float farthest, float chance,
	float finest, uint steps, bool hasAir)
{
	const PlacedLit lit = WhatShinesOnPlaced(smooth, hasAir);
	CloudRay ray = MakeCloudRay(dot(direction, lit.ToLight), farthest, chance, finest, steps);
	ray.From = from;
	ray.Direction = direction;
	PlacedWalk among = BeginAmongPlaced(placed, ray);
	CloudWalk next = (CloudWalk)0, later = (CloudWalk)0;
	float left = 1;
	if (hasSky)
	{
		CloudRay above = ray;
		above.From = TurnToWind(from);
		above.Direction = TurnToWind(direction);
		later = BeginIn(1, above);
		next = BeginIn(0, above); // The last one is chosen.
		// As AllCloudsAlong does: the next step is always taken where the ray has got less far.
		for (uint i = 0; i < (CloudLayers + 1) * steps && left > 0.01; i++)
		{
			if (later.Way < later.End && (next.Way >= next.End || later.Way < next.Way))
			{
				const CloudWalk kept = next;
				next = later;
				later = kept;
				ChooseClouds(next.Layer);
			}
			const bool hasNext = next.Way < next.End;
			if (among.Way < among.End && (!hasNext || among.Way < next.Way))
				StepAmongPlaced(among, left, ray, lit);
			else if (hasNext)
				StepOn(next, left, above);
			else
				break;
		}
	}
	else
		for (uint i = 0; i < steps && among.Way < among.End && left > 0.01; i++)
			StepAmongPlaced(among, left, ray, lit);

	SeenOfClouds seen;
	const float ofSky = next.Weights + later.Weights, hidden = max(1 - left, 1e-6);
	seen.SkyShare = saturate(ofSky / hidden);
	seen.SkyWay = ofSky > 0 ? (next.Ways + later.Ways) / ofSky : 1e9;
	seen.PlacedWay = among.Weights > 0 ? among.Ways / among.Weights : 1e9;
	seen.Left = left <= 0.01 ? 0 : left;
	seen.Light = 0;
	seen.First = 1e30;
	if (among.Weights > 0)
		seen.First = among.First;
	if (next.Weights > 0)
		seen.First = min(seen.First, next.First);
	if (later.Weights > 0)
		seen.First = min(seen.First, later.First);
	if (left >= 1)
		seen.First = 0;
	if (left <= 0.01)
	{
		const float ways = max(next.Weights > 0 ? next.Way : 0, later.Weights > 0 ? later.Way : 0);
		seen.Open = float2(max(ways, among.Weights > 0 ? among.Way : 0), 1e30);
	}
	else
		seen.Open = float2(among.Weights > 0 ? among.End : 0, among.Beyond);
	if (hasSky && left > 0.01)
	{
		float2 sky = ofSky > 0 ? farthest : float2(0, 1e30);
		for (uint layer = 0; layer < CloudLayers; layer++)
		{
			ChooseClouds(layer);
			if (g_Clouds.Cover <= 0)
				continue;
			// Rays that go up a little more than one along the ground get into it, so it counts for that one as well.
			if (from.y < g_Clouds.Bottom)
				sky.y = min(sky.y, max(WayThroughLayer(from.y, max(direction.y, 0)).x, farthest));
			else
				sky = farthest;
		}
		seen.Open = float2(max(seen.Open.x, sky.x), min(seen.Open.y, sky.y));
	}
	if (left >= 1)
		return seen;
	const float taken = (1 - seen.Left) / hidden;
	if (hasSky)
		seen.Light = SeenThroughAir(from, direction, next, next.Weights * taken) +
					 SeenThroughAir(from, direction, later, later.Weights * taken);
	// They stand among all else, so the air is as thick before them as Atmosphere.Distance makes it. The sky does not ask for that.
	if (hasAir)
		seen.Light += SeenThroughAir(from, direction, among.Light, among.Ways * (g_Frame.AirPerMetre * AirVolumeReach * 1000),
			among.Weights, among.Weights * taken);
	else
		seen.Light += among.Light;
	return seen;
}
