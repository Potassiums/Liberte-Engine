// What smooth surfaces mirror, by a ray from each place that is seen to where a mirror looks. docs/RAYTRACING.md tells how all
// of it works together.
#include "SharedTypes.hlsli"
Texture2D<float2> g_Normals : register(t9, space0);
#include "RayStart.hlsli"
#include "ProbeTypes.hlsli"

[[vk::push_constant]] ConstantBuffer<RayMirrorPush> g_Push;
StructuredBuffer<LightData> g_Lights : register(t5, space0); // First the suns. FirstShadow is 0 if it throws shadows.
TextureCube<float4> g_SkyPicture : register(t6, space0);
TextureCube<float4> g_SkyDiffuse : register(t7, space0);
StructuredBuffer<ProbeVolume> g_ProbeVolumes : register(t8, space0);
Texture2D<float> g_Distances : register(t10, space0);
Texture2D<float4> g_Known : register(t11, space0); // Light, and as told at CleanMain.
StructuredBuffer<float4> g_ProbePlaces : register(t12, space0);
Texture2D<float4> g_ProbeLight : register(t14, space0);
Texture3D<float> g_ProbeSight : register(t15, space0);
Texture2D<float2> g_ReflectionTable : register(t16, space0);
TextureCube<float4> g_SkyReflection : register(t17, space0);
Texture2D<float4> g_Mirrored : register(t18, space0); // As Lighting.hlsli wrote it, also the next one.
Texture2D<float4> g_MirrorNormals : register(t19, space0);
StructuredBuffer<ExposureState> g_Exposure : register(t20, space0);
ConstantBuffer<SkyMoment> g_Moment : register(b2, space0); // These only count where there is an atmosphere.
Texture2D<float4> g_Through : register(t21, space0);
Texture2D<float4> g_Scattered : register(t22, space0);
Texture2D<float4> g_Around : register(t23, space0);
Texture2D<float4> g_Noise : register(t24, space0);
SamplerState g_Smooth : register(s18, space0);
SamplerState g_Clamp : register(s19, space0);
SamplerState g_Turning : register(s20, space0);
SamplerState g_Wrap : register(s21, space0);
ConstantBuffer<CloudShadow> g_CloudShadow : register(b3, space0);
Texture2DArray<float> g_CloudShadows : register(t25, space0);
#define g_CloudWrap g_Wrap
ConstantBuffer<CloudSky> g_CloudSky : register(b4, space0);
Texture2DArray<float4> g_CloudMaps : register(t26, space0);
Texture3D<float4> g_CloudShapes : register(t27, space0);
Texture3D<float4> g_CloudLight : register(t28, space0);
SamplerState g_WrapAcross : register(s22, space0);
StructuredBuffer<PlacedCloud> g_PlacedClouds : register(t29, space0);
StructuredBuffer<uint4> g_PlacedCells : register(t30, space0);
Texture3D<float4> g_PlacedLight : register(t31, space0);
Texture3D<float> g_PlacedShapes : register(t32, space0);
Texture3D<float> g_PlacedOthers : register(t33, space0);
[[vk::image_format("rgba16f")]] RWTexture2D<float4> g_Out : register(u0, space0);

// The ground that probes know is not the one that these rays meet, and what lies below it is black for them.
static float s_LiftForProbes;
#define PlaceForProbes(volume, position) (position + float3(0, s_LiftForProbes * volume.GroundWidth, 0))
#include "AirRay.hlsli"
#include "Fog.hlsli"
#include "Reflect.hlsli"
#include "SkySeen.hlsli"
#include "PlacedMarch.hlsli"

static Surface s_Surface; // What the ray has hit.
static Reflection s_Reflection;
float3 SentOn(RayPoint found, float3 toward)
{
	return Reflect(s_Surface, s_Reflection, toward);
}
#define ExactLamps 8 // One sees single shadows there, and a guess would be seen as a pattern.
#include "LampsForRays.hlsli"

static const float Brightest = 60000;
static const float SmoothestCleaned = 0.12;

// Rough enough to blur anything. Below that a surface is as good as a mirror, and one ray is all there is to know.
float AlphaOf(float roughness)
{
	return roughness * roughness * smoothstep(0.05, SmoothestCleaned, roughness);
}

// How much wider what a pixel shows gets with each metre: not at all without a perspective.
float PixelAngle()
{
	return g_Frame.IsOrthographic ? 0.0 : 2 * g_Frame.ViewScale.y * g_Frame.PixelSize.y;
}

float WidthOfPixel(float distance) // In metres.
{
	return HeightOfView(distance) * g_Frame.PixelSize.y;
}

// One of the directions in which microfacets that are seen from there face, the more likely the more of them do (Dupuy and
// Benyoub 2023): all around +Z.
float3 FacetToward(float3 toEye, float alpha, float2 at)
{
	const float3 stretched = normalize(float3(alpha * toEye.xy, toEye.z));
	const float up = (1 - at.y) * (1 + stretched.z) - stretched.z;
	const float across = sqrt(saturate(1 - up * up)), angle = 2 * Pi * at.x;
	const float3 between = float3(cos(angle) * across, sin(angle) * across, up) + stretched;
	return normalize(float3(alpha * between.xy, max(between.z, 1e-6)));
}

// The few that face far away from all others are left out: rays that go there find something once in a while that no neighbour
// finds, and that would be seen as dots. Neighbours on a ball look at different things, so there it is more of them. And where
// an image is blurred over a few pixels only, few neighbours look at the same, and edges in it would be ragged: there it is
// half of them.
float FacetsLeftOut(float alpha, float turn)
{
	const float pixel = g_Frame.IsOrthographic ? g_Frame.PixelSize.y : PixelAngle(); // As if all were as far as it is high.
	const float between = pixel + 2 * turn; // Two neighbours, in the way they look.
	return lerp(0.5, lerp(0.04, 0.12, 2 * turn / between), smoothstep(2.0, 12.0, 2 * alpha / between));
}

struct Mirror // As a pixel sees it.
{
	float3 Normal; // With its bumps.
	float Turn; // How far that turns up to the next pixel. A ball shows all around it, and so everything small.
	float Roughness;
	float Alpha;
};

Mirror MirrorAt(int2 pixel, float roughness)
{
	const float4 looks = g_MirrorNormals.Load(int3(pixel, 0));
	Mirror mirror;
	mirror.Normal = UnpackNormal(looks.xy);
	mirror.Turn = looks.z;
	mirror.Roughness = roughness;
	mirror.Alpha = AlphaOf(roughness);
	return mirror;
}

float3 FacetOf(SeenPoint seen, Mirror mirror, uint2 pixel)
{
	const float3 normal = mirror.Normal;
	const float alpha = mirror.Alpha;
	if (alpha <= 0)
		return normal;
	float3 right, up;
	MakeBasis(normal, right, up);
	const float3 toEye = float3(dot(seen.ToEye, right), dot(seen.ToEye, up), max(dot(seen.ToEye, normal), 1e-3));
	const float2 at = SpreadOver(pixel, 0) * float2(1, 1 - FacetsLeftOut(alpha, mirror.Turn));
	const float3 found = FacetToward(toEye, alpha, at);
	return right * found.x + up * found.y + normal * found.z;
}

float3 MirrorWay(SeenPoint seen, float3 facet)
{
	const float3 way = reflect(-seen.ToEye, facet);
	// A bump may send it into the surface that it is on.
	const float above = dot(way, seen.Normal);
	return above < 0.01 ? normalize(way + seen.Normal * (0.02 - above)) : way;
}

// All light is multiplied with the exposure here, as in the picture. `spread`: how much wider the ray gets with each metre.
float3 LightOfSky(float3 from, float3 direction, float roughness, float spread, float exposure)
{
	const float3 toSky = TurnToSky(direction);
	uint2 size;
	g_SkyPicture.GetDimensions(size.x, size.y);
	const float mip = max(log2(max(spread * size.x * 2 / Pi, 1e-6)), 0);
	// As it is drawn for what mirrors it clearly, and as it shines on things for the rest.
	const float share = g_Push.HasAtmosphere ? smoothstep(0.1, 0.3, roughness) : 1;
	float3 light = 0;
	if (share > 0)
		light = g_SkyPicture.SampleLevel(g_Smooth, toSky, mip).rgb * share;
	if (share < 1)
	{
		float3 sky = SkySeen(direction, max(PixelAngle(), 1e-5), max(spread, 1e-5), false);
		const float4 seen = AllCloudsAlong(from, direction, 1e9, 0.5, spread, 128);
		if (seen.a < 1)
			sky = sky * seen.a + Soften(seen.rgb / (1 - seen.a), g_Moment.Brightest) * (1 - seen.a);
		light += sky * (1 - share);
	}
	return light * g_Frame.SkyLight * exposure;
}

// Within all that a rough mirror gathers the normals of something round turn, and it is looked at from more than one side:
// both make its highlights wider, as roughness does. Otherwise one ray in thousands would meet the sun in a metal ball, and be
// seen as a bright square.
float RoughnessWithin(RayPoint found, float distance, float alpha)
{
	const float turned = alpha * (found.Bend * distance + 0.5);
	return min(sqrt(sqrt(Square(Square(max(found.Roughness, 0.045))) + Square(turned))), 1);
}

float3 LightOfPoint(RayPoint found, bool isGround, float3 direction, float chance, float exposure)
{
	if (found.Flags & MaterialIsMissing)
		return float3(0.5, 0, 0.5);
	if (found.Flags & MaterialIsUnlit)
		return found.Color + found.Emission;
	s_Surface.Color = found.Color;
	s_Surface.Opacity = 1;
	s_Surface.Normal = found.Normal;
	s_Surface.FlatNormal = found.FlatNormal;
	s_Surface.Metalness = found.Metalness;
	s_Surface.Roughness = max(found.Roughness, 0.045);
	s_Surface.Occlusion = 1;
	s_Surface.Emission = found.Emission;
	s_Reflection = GetReflection(s_Surface, -direction);
	s_LiftForProbes = isGround ? 0.25 : 0;
	float3 none;
	const float3 lifted = found.Position + found.FlatNormal * LeastLift(found.Position);
	return (found.Emission + LightFromSky(s_Surface, s_Reflection, found.Position, 1, 0, none) +
			   LightOfLamps(found, lifted, chance, g_Push.SunCount, g_Push.LightCount)) *
		   exposure;
}

// The haze between two places, of which the second is so many metres away.
float3 ThroughHaze(float3 light, float3 from, float3 direction, float distance, float exposure)
{
	if (g_Frame.AirPerMetre <= 0 || !g_Push.HasAtmosphere)
		return light;
	AirRay ray = BeginRay(EyeHeight + clamp(from.y * 0.001, 0.0, 20.0), AsHazeIsSeen(direction));
	const uint steps = 4;
	for (uint i = 1; i <= steps; i++)
		GoOn(ray, distance * g_Frame.AirPerMetre * AirVolumeReach * Square(float(i) / steps));
	const float3 added = Soften(ray.Light + g_Moment.NightGlow * (1 - ray.Left), g_Moment.Brightest);
	return light * ray.Left + added * g_Frame.SkyLight * exposure;
}

// The same with the clouds before it that somebody has put somewhere. Those of the sky are behind them here, wherever they are.
float3 BehindPlaced(float3 light, float3 from, float3 direction, float distance, float spread, float clear, float exposure)
{
	uint4 all = 0;
	for (uint i = 0; i < 4; i++)
	{
		const uint count = clamp(int(g_CloudShadow.PlacedCount) - int(i * 32), 0, 32);
		all[i] = count == 32 ? 0xffffffff : (1u << count) - 1;
	}
	const SeenOfClouds seen =
		CloudsAlong(all, false, g_Smooth, from, direction, distance, 0.5, spread, 96, g_Push.HasAtmosphere);
	if (seen.Left >= 1)
		return light;
	float3 theirs = seen.Light / (1 - seen.Left);
	if (g_Push.HasAtmosphere)
		theirs = Soften(theirs, g_Moment.Brightest) * g_Frame.SkyLight;
	theirs = lerp(theirs, g_Frame.FogLight, FogBefore(from, direction, seen.PlacedWay, clear));
	return light * seen.Left + theirs * ((1 - seen.Left) * exposure);
}

[numthreads(8, 8, 1)] void TraceMain(uint3 at : SV_DispatchThreadID)
{
	const float4 mirrored = g_Mirrored.Load(int3(at.xy, 0));
	const SeenPoint seen = PointAt(at.xy, g_Distances.Load(int3(at.xy, 0)));
	if (!seen.IsThere || all(mirrored.rgb <= 0))
	{
		g_Out[at.xy] = 0;
		return;
	}
	const Mirror mirror = MirrorAt(at.xy, mirrored.a);
	const float exposure = g_Exposure[0].Used, alpha = mirror.Alpha;
	const float3 direction = MirrorWay(seen, FacetOf(seen, mirror, at.xy));
	const float3 from = StartOfRays(seen, g_Push.HasGround);
	const float spread = PixelAngle() + alpha * 0.5; // Of a rough one, a sixteenth of all that it mirrors.
	const float before = length(seen.Position - g_Frame.CameraPosition), clear = max(g_Frame.FogStart - before, 0);
	const RayHit hit = TraceSight(from, direction, Farthest);
	float3 light;
	float distance = 1e4;
	if (hit.IsHit)
	{
		distance = min(hit.Distance, distance);
		RayPoint found = ReadPoint(hit, from, direction, WidthOfPixel(before) + hit.Distance * spread);
		found.Roughness = RoughnessWithin(found, hit.Distance, alpha);
		light = LightOfPoint(found, g_RaySurfaces[hit.Surface].Flags & RaySurfaceIsGround, direction,
			SpreadOver(at.xy, 1).x, exposure);
		light = ThroughHaze(light, from, direction, hit.Distance, exposure);
		light = lerp(light, g_Frame.FogLight * exposure, FogBefore(from, direction, hit.Distance, clear));
	}
	else
		light = SkyThroughFog(LightOfSky(from, direction, mirrored.a, spread, 1), from, direction, clear) * exposure;
	if (g_CloudShadow.PlacedCount > 0)
		light = BehindPlaced(light, from, direction, hit.IsHit ? hit.Distance : 1e9, spread, clear, exposure);
	g_Out[at.xy] = float4(clamp(light, 0, Brightest), distance);
}

// How many microfacets face there, for each that would if they were spread evenly.
float FacetsAt(float3 normal, float3 facet, float alpha)
{
	const float3 across = cross(normal, facet);
	const float squared = alpha * alpha, sine = dot(across, across);
	return squared / Square(squared * (1 - sine) + sine);
}

// How many pixels wide a point becomes in the image of something so far away.
float WidthOfPoint(SeenPoint seen, Mirror mirror, float way)
{
	const float pixel = WidthOfPixel(way + length(seen.Position - g_Frame.CameraPosition)) + 2 * mirror.Turn * way;
	return 2 * mirror.Alpha * way / pixel;
}

struct Neighbour
{
	bool Counts;
	float Alike;
	Mirror Looks;
	SeenPoint Seen;
	float4 Known;
};

Neighbour NeighbourAt(int2 there, SeenPoint seen, float roughness)
{
	Neighbour found = (Neighbour)0;
	if (any(there < 0) || any(there >= int2(g_Frame.ScreenSize)))
		return found;
	const float4 mirrored = g_Mirrored.Load(int3(there, 0));
	if (!any(mirrored.rgb > 0))
		return found;
	found.Seen = PointAt(there, g_Distances.Load(int3(there, 0)));
	found.Looks = MirrorAt(there, mirrored.a);
	found.Known = g_Known.Load(int3(there, 0));
	found.Alike = IsAlike(seen, found.Seen.Position, there) * saturate(1 - 8 * abs(mirrored.a - roughness));
	found.Counts = found.Alike > 0;
	return found;
}

// First each pixel looks at what the rays of its neighbours have found, as if it had sent them itself: the more of its own
// microfacets would have sent a ray there, and the fewer of theirs, the more that says about its image (Stachowiak 2015).
// The ways in which rays are sent repeat after 16 pixels. Those of neighbours that are 4 pixels apart differ little, and the
// sixteen next to each other, which are averaged in the second round, differ much: together that is all 256 of them, the
// same for each pixel. With any other distance a part of the pattern would stay to be seen.
float4 LookAtRaysAround(int2 at, SeenPoint seen, Mirror mirror, float4 own)
{
	float width = 0;
	for (int side = 0; side < 4; side++)
	{
		const int2 there = clamp(at + int2(side & 1, side >> 1), 0, int2(g_Frame.ScreenSize) - 1);
		width += WidthOfPoint(seen, mirror, g_Known.Load(int3(there, 0)).a) / 4;
	}
	const int apart = width < 3 ? 1 : width < 6 ? 2 : 4;
	float3 sum = 0;
	float weights = 0, widths = 0, brightness = 0;
	for (int i = 0; i < Square(2 * CleanReach + 1); i++)
	{
		const int2 away = int2(i % (2 * CleanReach + 1), i / (2 * CleanReach + 1)) - CleanReach;
		const Neighbour other = NeighbourAt(at + away * apart, seen, mirror.Roughness);
		if (!other.Counts)
			continue;
		const float3 facet = FacetOf(other.Seen, other.Looks, at + away * apart);
		const float3 found = other.Seen.Position + MirrorWay(other.Seen, facet) * other.Known.a;
		const float3 wanted = normalize(normalize(found - seen.Position) + seen.ToEye);
		const float likelier = FacetsAt(mirror.Normal, wanted, mirror.Alpha) /
							 FacetsAt(other.Looks.Normal, facet, max(other.Looks.Alpha, 1e-4));
		const float weight = other.Alike * ShareOfNeighbour(away, CleanReach) * min(likelier, 8);
		sum += other.Known.rgb * weight;
		weights += weight;
		const float bright = weight * (Luminance(other.Known.rgb) + 1e-4);
		widths += bright * WidthOfPoint(seen, mirror, other.Known.a);
		brightness += bright;
	}
	// If one ray among many has found something bright and far away, it is that which has to be spread.
	return weights > 1e-4 ? float4(sum / weights, widths / brightness) : float4(own.rgb, width);
}

// Then neighbours are averaged, over a part of how wide the image is blurred there.
float4 AverageAround(int2 at, SeenPoint seen, Mirror mirror, float4 own)
{
	const float reach = clamp(own.a / 2, 0, CleanReach);
	float3 sum = 0;
	float weights = 0;
	for (int i = 0; i < Square(2 * CleanReach + 1); i++)
	{
		const int2 away = int2(i % (2 * CleanReach + 1), i / (2 * CleanReach + 1)) - CleanReach;
		const float share = ShareOfNeighbour(away, reach);
		if (share <= 0)
			continue;
		const Neighbour other = NeighbourAt(at + away, seen, mirror.Roughness);
		if (!other.Counts)
			continue;
		const float turned = max(1 - dot(mirror.Normal, other.Looks.Normal), 0);
		const float weight = share * other.Alike * exp(-2 * turned / Square(mirror.Alpha));
		sum += other.Known.rgb * weight;
		weights += weight;
	}
	return weights > 1e-4 ? float4(sum / weights, own.a) : own;
}

// Beside the light stands how far away what it comes from is, and after the first round over how many pixels it is spread.
[numthreads(8, 8, 1)] void CleanMain(uint3 at : SV_DispatchThreadID)
{
	const float4 mirrored = g_Mirrored.Load(int3(at.xy, 0)), own = g_Known.Load(int3(at.xy, 0));
	const Mirror mirror = MirrorAt(at.xy, mirrored.a);
	const SeenPoint seen = PointAt(at.xy, g_Distances.Load(int3(at.xy, 0)));
	if (!seen.IsThere || all(mirrored.rgb <= 0) || mirror.Alpha <= 1e-4) // What it found is all there is to know.
	{
		g_Out[at.xy] = own;
		return;
	}
	g_Out[at.xy] =
		g_Push.Round == 0 ? LookAtRaysAround(at.xy, seen, mirror, own) : AverageAround(at.xy, seen, mirror, own);
}

// Adds it to the picture.
float4 AddPixel(ScreenVertex input) : SV_Target
{
	const int3 at = int3(input.Position.xy, 0);
	return float4(g_Mirrored.Load(at).rgb * g_Known.Load(at).rgb, 0);
}
