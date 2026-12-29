#pragma once
// Follows a ray through thick clouds. Whoever includes this has declared before, beside what CloudField.hlsli asks for, where
// g_CloudLight, g_CloudShadows, g_WrapAcross, g_Through and g_Clamp are bound.
#include "AirTables.hlsli"
#include "CloudField.hlsli"
#include "CloudShadow.hlsli"

struct CloudsSeen
{
	float3 Light; // That they send to the eye.
	float Left;	  // How much of what is behind them is seen.
	float Distance; // Where most of that light comes from, in metres.
};

// Where on a ray its height above the ground is `height` again or for the first time, as the Earth bends away below it; the
// nearer and the farther place. False: it never is.
bool WhereAt(float from, float up, float height, out float2 ways)
{
	const float bend = (1 - up * up) / (2 * EarthRadius), below = height - from;
	const float root = up * up + 4 * bend * below;
	ways = 0;
	if (root < 0)
		return false;
	const float sum = up >= 0 ? up + sqrt(root) : up - sqrt(root);
	// Both ends of a square equation, each the way that loses no digits.
	const float a = abs(sum) < 1e-9 ? 1e9 : 2 * below / sum, b = bend < 1e-12 ? (up < 0 ? 1e9 : -1e9) : -sum / (2 * bend);
	ways = float2(min(a, b), max(a, b));
	return true;
}

// The part of a ray in which clouds can be. Below 0: there is none.
float2 WayThroughLayer(float from, float up)
{
	const float top = g_Clouds.Bottom + g_Clouds.Thickness;
	float2 low, high, ground;
	const bool meetsLow = WhereAt(from, up, g_Clouds.Bottom, low), meetsHigh = WhereAt(from, up, top, high);
	if (from < g_Clouds.Bottom)
	{
		if (WhereAt(from, up, -2, ground) && up < 0 && ground.x > 0)
			return -1;
		return float2(low.y, high.y);
	}
	const bool goesDown = meetsLow && up < 0 && low.x > 0;
	if (from <= top)
		return float2(0, goesDown ? low.x : high.y);
	if (!meetsHigh || up >= 0 || high.y < 0)
		return -1;
	return float2(high.x, goesDown ? low.x : high.y);
}

float Lobe(float cosine, float g) // Henyey and Greenstein 1941.
{
	const float squared = g * g;
	return (1 - squared) / (4 * Pi * pow(max(1 + squared - 2 * g * cosine, 1e-4), 1.5));
}

// Light that has bounced around in a cloud for long goes everywhere and gets far: it does not fade as what comes straight does,
// but with the depth itself.
float Deep(float depth)
{
	return 1 / (1 + 0.15 * depth);
}

float3 CloudPlace(float3 from, float3 direction, float way)
{
	float3 place = from + direction * way;
	place.y += (1 - Square(direction.y)) / (2 * EarthRadius) * way * way - g_Clouds.Bottom;
	place.x -= g_Clouds.Drift;
	return Upright(place);
}

// Through the layer that was chosen, looking along the wind. `finest`: how wide what a pixel shows gets with each metre.
// `chance`: from 0 to 1, another one for each pixel, so that no steps are seen.
CloudsSeen CloudsAlong(float3 from, float3 direction, float farthest, float chance, float finest, uint steps)
{
	CloudsSeen seen;
	seen.Light = 0;
	seen.Left = 1;
	seen.Distance = 0;
	if (g_Clouds.Cover <= 0)
		return seen;
	const float2 part = WayThroughLayer(from.y, direction.y);
	const float end = min(min(part.y, farthest), 160000);
	if (part.x < 0 || part.x >= end)
		return seen;

	const float towering = Towering(), most = MostAdded(towering), extinction = g_Clouds.Density;
	const float3 toLight = g_CloudSky.ToLight, upright = Upright(toLight);
	const float cosine = dot(direction, toLight);
	const bool isBelowOthers = s_Layer + 1 < CloudLayers && g_CloudSky.Layers[s_Layer + 1].Cover > 0;
	// What comes from the light at the first bounce, and what still knows after a few of them where it came from.
	const float once = 0.85 * Lobe(cosine, 0.80) + 0.15 * Lobe(cosine, -0.25), few = Lobe(cosine, 0.42);
	// From far to where the first cloud is in long steps, then back a little and on in short ones: what is seen of it lies in
	// its first hundred metres.
	const float closest = 9, widening = max(finest, 0.0016), longer = 4;
	const float farthestApart = (end - part.x) / 64; // No layer is thinner than a step.
	const float reach = clamp(g_Clouds.Thickness * 0.16, 120, 600);
	const float skipped = 0.7 / (1 + g_Clouds.Shear); // Of a distance that is only about right.
	float way = part.x, weights = 0;
	way += chance * min(max(closest, way * widening), farthestApart) * longer;
	uint empty = 0, inside = 0; // Steps: how many in a row without cloud, and how many with it.
	bool isClose = false;
	float depth = 0;   // Of cloud toward the light.
	float2 around = 0; // The same toward the sky and the ground.
	float3 light = 0;
	for (uint i = 0; i < steps && way < end && seen.Left > 0.01; i++)
	{
		const float fine = min(max(closest, way * widening), farthestApart);
		const float length = fine * (isClose ? 2 - saturate(2 * seen.Left) : longer); // Longer where little is seen of it.
		const float3 place = CloudPlace(from, direction, way);
		const float4 map = CloudMapAt(place);
		float sheet;
		const float outline = InsideHeap(map, place.y, towering, most, sheet);
		if (outline < -most)
		{
			way += max(fine * longer, (-most - outline) * skipped);
			isClose = false;
			continue;
		}
		const float mip = log2(max(way * finest, fine * 0.4) / (CloudShapePeriod() / 128));
		const float soft = max(35, fine * 2.5);
		float open;
		const float density = DensityWithin(outline, sheet, towering, most, place, mip, fine < 150, soft, open);
		if (density > 0.002 && !isClose)
		{
			isClose = true;
			empty = 0;
			way = max(way - fine * (longer - 1), part.x);
			continue;
		}
		if (density <= 0.002)
		{
			if (isClose && ++empty > 5)
				isClose = false;
			way += length;
			continue;
		}
		empty = 0;

		// Close by toward the light everything counts, and beyond that what the table of all clouds says. What is far away or
		// hidden by most of the cloud already is looked at half as often, and all but the edge at every other step.
		if (inside < 2 || inside % 2 == 0)
		{
			const uint looks = fine < 60 && seen.Left > 0.35 ? 4 : 2;
			float toward = 0, last = 0, none;
			for (uint j = 1; j <= looks; j++)
			{
				const float next = reach * Square(float(j) / looks), middle = (last + next) * 0.5;
				toward += CloudDensity(place + upright * middle, mip + j * (1.6 / looks), looks == 4 && j < 4, soft, none) *
						  (next - last);
				last = next;
			}
			around = g_CloudLight.SampleLevel(g_WrapAcross, InTables(place), 0).gb;
			const float3 beyond = place + upright * reach;
			if (beyond.y > 0 && beyond.y < g_Clouds.Thickness)
				toward += g_CloudLight.SampleLevel(g_WrapAcross, InTables(beyond), 0).r;
			depth = toward * extinction;

			const float height = (place.y + g_Clouds.Bottom) * 0.001;
			const float lightUp = toLight.y + dot(direction.xz * way, toLight.xz) / EarthRadius;
			light = g_CloudSky.Light * LightThrough(g_Through, g_Clamp, height, lightUp);
			if (isBelowOthers)
				light *= LeftByLayer(g_CloudSky.Layers[s_Layer + 1], s_Layer + 1, g_CloudShadows, g_Wrap,
					from + direction * way, toLight);
		}
		inside++;
		const float3 fromLight =
			light * (once * exp(-depth) + few * 0.9 * exp(-depth * 0.28) + 2.3 / (4 * Pi) * Deep(depth) * lerp(0.6, 1, open));
		const float3 fromAround = (g_CloudSky.FromSky * (0.8 * Deep(around.x * extinction)) +
									  g_CloudSky.FromGround * (0.35 * Deep(around.y * extinction))) * lerp(0.35, 1, open);
		const float kept = exp(-density * extinction * length), here = seen.Left * (1 - kept);
		seen.Light += here * (fromLight + fromAround);
		seen.Distance += here * way;
		weights += here;
		seen.Left *= kept;
		way += length;
	}
	seen.Distance = weights > 0 ? seen.Distance / weights : 0;
	seen.Left = seen.Left <= 0.01 ? 0 : seen.Left;
	return seen;
}

// The air before clouds at such a distance: how much of their light comes through it.
float3 LeftOfCloudLight(float3 from, float3 direction, float distance)
{
	const float low = max(from.y, 0) * 0.001;
	const float high = max(from.y + direction.y * distance + (1 - Square(direction.y)) / (2 * EarthRadius) * distance * distance,
						   0) * 0.001;
	const AirHere ground = AirAt(g_Moment.Air, 0);
	const float between = abs(high - low) < 1e-3 ? 1e-3 : high - low;
	const float air = 8 * (exp(-low / 8) - exp(-(low + between) / 8)) / between;
	const float haze = 1.2 * (exp(-low / 1.2) - exp(-(low + between) / 1.2)) / between;
	return exp(-(g_Moment.Air.Rayleigh * air + g_Moment.Air.HazeLoss * haze) * distance * 0.001);
}

// What is seen of clouds from there: less of them the farther away they are, and the light of the air before them.
float3 SeenThroughAir(float3 from, float3 direction, CloudsSeen seen)
{
	const float3 level = normalize(float3(direction.x, max(direction.y, 0), direction.z));
	const float3 sky = g_Around.SampleLevel(g_Turning, PlaceAround(level, g_Moment.SunTurn), 0).rgb;
	const float3 left = LeftOfCloudLight(from, direction, seen.Distance);
	const float3 whole = LeftOfCloudLight(from, direction, 300000);
	return seen.Light * left + sky * saturate((1 - left) / max(1 - whole, 1e-4)) * (1 - seen.Left);
}

// What is seen of all layers from there: the light that they send, through the air before them, and how much of what is behind
// them is left. The arguments are those of CloudsAlong, looking anywhere.
float4 AllCloudsAlong(
	float3 from, float3 direction, float farthest, float chance, float finest, uint steps, out float distance)
{
	const float3 start = TurnToWind(from), way = TurnToWind(direction);
	float4 all = float4(0, 0, 0, 1);
	float nearest = 0, ways = 0;
	const uint first = from.y > g_CloudSky.Layers[CloudLayers - 1].Bottom ? CloudLayers - 1 : 0;
	for (uint i = 0; i < CloudLayers; i++) // The nearest layer comes first, as long as they do not reach into each other.
	{
		ChooseClouds(first == 0 ? i : CloudLayers - 1 - i);
		if (g_Clouds.Cover <= 0 || all.a <= 0)
			continue;
		const CloudsSeen seen = CloudsAlong(start, way, farthest, chance, finest, steps);
		if (seen.Left >= 1)
			continue;
		const float3 light = SeenThroughAir(from, direction, seen);
		if (all.a < 1 && seen.Distance < nearest)
			all.rgb = light + all.rgb * seen.Left;
		else
			all.rgb += light * all.a;
		nearest = seen.Distance;
		ways += seen.Distance * all.a * (1 - seen.Left);
		all.a *= seen.Left;
	}
	distance = all.a < 1 ? ways / (1 - all.a) : 1e9; // On average, by how much is seen of each layer.
	return all;
}

float4 AllCloudsAlong(float3 from, float3 direction, float farthest, float chance, float finest, uint steps)
{
	float distance;
	return AllCloudsAlong(from, direction, farthest, chance, finest, steps, distance);
}
