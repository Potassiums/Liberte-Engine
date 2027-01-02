#pragma once
// Follows a ray through thick clouds. Whoever includes this has declared before, beside what CloudField.hlsli asks for, where
// g_CloudLight, g_CloudShadows, g_WrapAcross, g_Through and g_Clamp are bound.
#include "AirTables.hlsli"
#include "CloudField.hlsli"
#include "CloudShadow.hlsli"

struct CloudRay // Looking along the wind.
{
	float3 From;
	float3 Direction;
	float Farthest;
	float Finest;	// How wide what a pixel shows gets with each metre,
	float Widening; // and how long a short step.
	uint Steps;	 // At most, in each layer.
	float Chance; // From 0 to 1, another one for each pixel, so that no steps are seen.
	float Once;	  // What comes from the light at the first bounce,
	float Few;	  // and what still knows after a few of them where it came from.
};

struct CloudWalk // How far a ray has got in one layer, and what it has seen of it.
{
	uint Layer;
	float Towering, Most; // As InsideHeap wants them.
	float Begin, End;	  // The part of the ray in which the layer can be,
	float FarthestApart;  // and how long a short step may be in it.
	float Way;
	float Clear; // So many metres farther on there is no cloud yet, as far as is known.
	float Outside, By; // Where it looked last outside of all clouds, and how far outside, below 0. 0: it is in one.
	float Found; // The nearest place in a cloud that it knows of. Behind it: there is none.
	uint Taken, Inside; // Steps: all, and how many in this cloud.
	bool IsClose;
	float Depth;   // Of cloud toward the light,
	float2 Around; // and toward the sky and the ground.
	float3 Sun;	   // What gets there of the light.
	float3 Light;  // That is sent to the eye.
	float Ways, Weights;
	float First; // Where the first cloud begins.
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

static const float ShortestStep = 9; // To where the first cloud is in long steps, then back to its edge and on in short ones:
static const float LongStep = 4;	 // what is seen of a cloud lies in its first hundred metres. So many short ones.

float ShortStep(CloudWalk walk, CloudRay ray, float way)
{
	return min(max(ShortestStep, way * ray.Widening), walk.FarthestApart);
}

// How many short steps lead from there to the end, as far as they get longer with the distance.
float StepsLeft(CloudWalk walk, CloudRay ray)
{
	const float turn = ShortestStep / ray.Widening;
	const float near = max(min(walk.End, turn) - walk.Way, 0) / ShortestStep;
	const float far = log(max(walk.End, turn) / max(walk.Way, turn)) / ray.Widening;
	return max(near + far, (walk.End - walk.Way) / walk.FarthestApart);
}

// Chooses that layer. When Way is not below End afterwards, the ray does not meet it.
CloudWalk BeginIn(uint layer, CloudRay ray)
{
	ChooseClouds(layer);
	CloudWalk walk = (CloudWalk)0;
	walk.Layer = layer;
	const float2 part = g_Clouds.Cover > 0 ? WayThroughLayer(ray.From.y, ray.Direction.y) : -1;
	const float end = min(min(part.y, ray.Farthest), 160000);
	if (part.x >= 0 && part.x < end)
	{
		walk.Towering = Towering();
		walk.Most = MostAdded(walk.Towering);
		walk.Begin = part.x;
		walk.End = end;
		walk.FarthestApart = (end - part.x) / 64; // No layer is thinner than a step.
		walk.Way = walk.Outside = part.x;
		walk.By = part.x <= 0 ? 0 : -1;
		walk.IsClose = part.x <= 0; // Whoever stands in thin mist is to see it with every ray.
	}
	return walk;
}

// What the other layer takes away of the light that gets to a place in this one. Up to its bottom its shadow says so. From
// there on it is what its table says, as only that knows what lies toward the light, and in between a little of both.
void DimByOther(inout CloudWalk walk, float3 place, float3 toLight)
{
	const uint layer = 1 - s_Layer; // There are two.
	const CloudLayer other = g_CloudSky.Layers[layer];
	float3 there = float3(place.x + g_Clouds.Shear * place.y + g_Clouds.Drift, place.y + g_Clouds.Bottom, place.z);
	const float up = (there.y - other.Bottom) / other.Thickness, share = saturate(5 * up);
	if (other.Cover <= 0 || up >= 1)
		return;
	if (share < 1)
		walk.Sun *= lerp(LeftByLayer(other, layer, g_CloudShadows, g_Wrap, there, toLight), 1, share);
	if (share > 0)
	{
		there.y -= other.Bottom;
		there.x -= other.Drift + other.Shear * there.y;
		const float2 between = g_CloudLight.SampleLevel(g_WrapAcross, InTables(other, layer, there), 0).rg;
		walk.Depth += share * other.Density * between.r;
		walk.Around.x += share * other.Density * between.g;
	}
}

// What a place in a cloud sends to the eye. `depth`: of cloud toward the light, and `around` toward the sky and the ground.
// `open`: from 0 deep between two bumps to 1 on top of one.
float3 LightInCloud(float3 sun, float depth, float2 around, float3 sky, float3 ground, float open, CloudRay ray)
{
	const float3 fromLight =
		sun * (ray.Once * exp(-depth) + ray.Few * 0.9 * exp(-depth * 0.28) + 2.3 / (4 * Pi) * Deep(depth) * lerp(0.6, 1, open));
	const float3 fromAround = (sky * (0.8 * Deep(around.x)) + ground * (0.35 * Deep(around.y))) * lerp(0.35, 1, open);
	return fromLight + fromAround;
}

// One step in the layer that is chosen. `left`: how much of what is behind all of that is seen.
void StepOn(inout CloudWalk walk, inout float left, CloudRay ray)
{
	const float towering = walk.Towering, most = walk.Most, extinction = g_Clouds.Density;
	// Along the side of a cloud the steps stay short for kilometres, as bumps could reach that far. When those that are left
	// would not lead to the end, all of them get longer, or the clouds behind it would be lost. This counts on long ones at first,
	// and toward the end on such as there are along that side.
	const float still = max(int(ray.Steps - walk.Taken), 1);
	const float pace = StepsLeft(walk, ray) / (lerp(2, LongStep, still / ray.Steps) * still);
	const float fine = ShortStep(walk, ray, walk.Way) * max(pace, 1);
	walk.Taken++;
	// Longer where little is seen of it, and shorter where a cloud could be near.
	const float length =
		min(fine * (walk.IsClose ? 2 - saturate(2 * left) : clamp(walk.Clear / fine, 2, LongStep)), walk.End - walk.Way);
	// Before a cloud rays beside each other look elsewhere in their steps, or all would miss the same parts of thin ones.
	const float way = walk.Way + (walk.IsClose ? 0.5 : ray.Chance) * length;
	const float3 place = CloudPlace(ray.From, ray.Direction, way);
	float sheet, open = 1, density = 0;
	const float outline = InsideHeap(CloudMapAt(place), place.y, towering, most, sheet);
	const float mip = log2(max(way * ray.Finest, fine * 0.4) / (CloudShapePeriod() / 128)), soft = max(35, fine * 2.5);
	float within = outline, edge = outline;
	if (outline >= -most)
		density = DensityWithin(outline, sheet, towering, most, place, mip, fine < 150, soft, 0, open, within, edge);
	if (density <= 0.002)
	{
		// The outline is a distance that is only about right. It and its bumps rise by no more than so much with each metre.
		walk.Clear = outline < -most ? (-most - outline) * 0.7 / (1 + g_Clouds.Shear)
									 : -within / ((1 + 9 * most / CloudShapePeriod()) * (1 + g_Clouds.Shear));
		walk.Outside = way;
		walk.By = min(edge, 0);
		// Beside a tall and narrow cloud that is much farther than it really is. What has been found already must not be skipped.
		walk.IsClose = walk.By < 0 && walk.Found > way;
		walk.Way = walk.IsClose ? max(walk.Found - 0.5 * fine, way) : max(walk.Way + length, way + walk.Clear);
		return;
	}
	if (walk.By < 0 || !walk.IsClose)
	{
		// Steps begin where the cloud does. That is found by how deep this look and the last one before it are, again and again
		// until both are close together. If they began anywhere, rays beside each other would look at the light at other
		// depths, and that is seen: as stripes, or as dots.
		const float apart = way - walk.Outside, by = max(walk.By, -1.5 * apart), begin = walk.Outside + apart * by / (by - edge);
		const bool isExact = apart < 2.5 * fine;
		walk.Way = isExact ? begin : max(begin - fine, walk.Outside);
		walk.By = isExact ? 0 : walk.By;
		walk.Found = way;
		walk.IsClose = true;
		walk.Inside = 0;
		return;
	}

	// Close by toward the light everything counts, and beyond that what the table of all clouds says. What is far away or
	// hidden by most of the cloud already is looked at half as often, and all but the edge at every other step.
	if (walk.Inside < 2 || walk.Inside % 2 == 0)
	{
		const float3 toLight = g_CloudSky.ToLight, upright = Upright(toLight);
		const float reach = clamp(g_Clouds.Thickness * 0.16, 120, 600);
		// The first one sees the smallest shapes even if there are only two: without them a place in one of those would seem to
		// lie in the open, and the light would jump where two take over.
		const uint looks = fine < 60 && left > 0.35 ? 4 : 2;
		float toward = 0, last = 0, none;
		for (uint i = 1; i <= looks; i++)
		{
			const float next = reach * (looks == 4 ? Square(i * 0.25) : i == 1 ? 0.2 : 1), middle = (last + next) * 0.5;
			// It stands for all from the last one to the next, so it must not matter by a metre whether it is in a cloud: its
			// edge is as wide as that.
			toward += CloudDensity(place + upright * middle, mip + i * (1.6 / looks), i < looks && fine < 150, soft,
						  max(0.5 * (next - last - soft), 0), none) *
					  (next - last);
			last = next;
		}
		const float3 beyond = place + upright * reach;
		if (beyond.y > 0 && beyond.y < g_Clouds.Thickness)
			toward += g_CloudLight.SampleLevel(g_WrapAcross, InTables(beyond), 0).r;
		walk.Depth = toward * extinction;
		walk.Around = g_CloudLight.SampleLevel(g_WrapAcross, InTables(place), 0).gb * extinction;
		const float height = (place.y + g_Clouds.Bottom) * 0.001;
		const float lightUp = toLight.y + dot(ray.Direction.xz * way, toLight.xz) / EarthRadius;
		walk.Sun = g_CloudSky.Light * LightThrough(g_Through, g_Clamp, height, lightUp);
		DimByOther(walk, place, toLight);
	}
	walk.Inside++;
	if (walk.Weights <= 0)
		walk.First = walk.Way;
	const float kept = exp(-density * extinction * length), here = left * (1 - kept);
	walk.Light +=
		here * LightInCloud(walk.Sun, walk.Depth, walk.Around, g_CloudSky.FromSky, g_CloudSky.FromGround, open, ray);
	walk.Ways += here * way;
	walk.Weights += here;
	left *= kept;
	walk.Way += length;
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

// What clouds have sent to the eye and taken from what is behind them: less of it the farther away they are, and the light of the
// air before them.
float3 SeenThroughAir(float3 from, float3 direction, float3 light, float ways, float weights, float taken)
{
	if (weights <= 0)
		return 0;
	const float3 level = normalize(float3(direction.x, max(direction.y, 0), direction.z));
	const float3 sky = g_Around.SampleLevel(g_Turning, PlaceAround(level, g_Moment.SunTurn), 0).rgb;
	const float3 left = LeftOfCloudLight(from, direction, ways / weights);
	const float3 whole = LeftOfCloudLight(from, direction, 300000);
	return light * left + sky * saturate((1 - left) / max(1 - whole, 1e-4)) * taken;
}

float3 SeenThroughAir(float3 from, float3 direction, CloudWalk walk, float taken)
{
	return SeenThroughAir(from, direction, walk.Light, walk.Ways, walk.Weights, taken);
}

// Without where it begins and where it goes. `cosine`: between that and the way to the light.
CloudRay MakeCloudRay(float cosine, float farthest, float chance, float finest, uint steps)
{
	CloudRay ray = (CloudRay)0;
	ray.Farthest = farthest;
	ray.Finest = finest;
	ray.Widening = max(finest, 0.0016);
	ray.Steps = steps;
	ray.Chance = chance;
	ray.Once = 0.85 * Lobe(cosine, 0.80) + 0.15 * Lobe(cosine, -0.25);
	ray.Few = Lobe(cosine, 0.42);
	return ray;
}

// Goes on in a layer to its end, or until nothing is seen any more. Below, both walks at once.
CloudWalk FollowThrough(uint layer, inout float left, CloudRay ray)
{
	CloudWalk walk = BeginIn(layer, ray);
	for (uint i = 0; i < ray.Steps && walk.Way < walk.End && left > 0.01; i++)
		StepOn(walk, left, ray);
	return walk;
}

// What is seen of all layers from there: the light that they send, through the air before them, and how much of what is behind
// them is left. `finest`, `chance` and `steps`: as in CloudRay.
// `areApart`: no layer reaches into the other one, and whoever looks meets `nearest` first with every ray. The same is seen, but
// it takes a fifth less time.
// `distance`: of what is seen of them, on average. `first`: where the first one begins, or 0. `end`: how far the ray went, less
// than `farthest` where they hid all else.
float4 AllCloudsAlong(float3 from, float3 direction, float farthest, float chance, float finest, uint steps, bool areApart,
	uint nearest, out float distance, out float first, out float end)
{
	CloudRay ray = MakeCloudRay(dot(TurnToWind(direction), g_CloudSky.ToLight), farthest, chance, finest, steps);
	ray.From = TurnToWind(from);
	ray.Direction = TurnToWind(direction);

	CloudWalk next, later;
	float left = 1;
	if (areApart)
	{
		next = FollowThrough(nearest, left, ray);
		later = FollowThrough(1 - nearest, left, ray);
	}
	else
	{
		// Layers can reach into each other. So the next step is always taken in the one in which the ray has got less far.
		later = BeginIn(1, ray);
		next = BeginIn(0, ray); // The last one is chosen.
		for (uint i = 0; i < CloudLayers * steps && left > 0.01; i++)
		{
			if (later.Way < later.End && (next.Way >= next.End || later.Way < next.Way))
			{
				const CloudWalk kept = next;
				next = later;
				later = kept;
				ChooseClouds(next.Layer);
			}
			if (next.Way >= next.End)
				break;
			StepOn(next, left, ray);
		}
	}
	distance = 1e9;
	first = 0;
	end = farthest;
	if (left >= 1)
		return float4(0, 0, 0, 1);
	if (left <= 0.01)
		end = max(next.Weights > 0 ? next.Way : 0, later.Weights > 0 ? later.Way : 0);
	const float hidden = 1 - left;
	left = left <= 0.01 ? 0 : left;
	distance = (next.Ways + later.Ways) / hidden;
	first = min(next.Weights > 0 ? next.First : 1e30, later.Weights > 0 ? later.First : 1e30);
	const float taken = (1 - left) / hidden; // Of what they hid, with the rest of it that is no longer seen.
	return float4(SeenThroughAir(from, direction, next, next.Weights * taken) +
					  SeenThroughAir(from, direction, later, later.Weights * taken),
		left);
}

float4 AllCloudsAlong(float3 from, float3 direction, float farthest, float chance, float finest, uint steps)
{
	float distance, first, end;
	return AllCloudsAlong(from, direction, farthest, chance, finest, steps, false, 0, distance, first, end);
}
