#pragma once
// Sends rays through a scene and says what is where they hit. Knows nothing of what they are for. Whoever includes it binds
// what a RayScene holds, and the materials and textures of Scene.hlsli.
#include "Detail.hlsli"
#include "RayTypes.hlsli"
#include "Scene.hlsli"
#include "TerrainTypes.hlsli"

RaytracingAccelerationStructure g_RayScene : register(t3, space0);
StructuredBuffer<RaySurface> g_RaySurfaces : register(t4, space0);
StructuredBuffer<TerrainLayerData> g_RayLayers : register(t13, space0);

struct RayHit
{
	bool IsHit;
	bool IsFront; // The side of the triangle that its corners go around counterclockwise.
	float Distance;
	uint Surface; // In g_RaySurfaces.
	uint Tint; // Of a particle, as in Scene.hlsli. 0: none.
	uint Triangle;
	float2 Corners; // How near the second and the third one are.
	float3x4 WorldFromLocal;
	float3x4 LocalFromWorld;
};

struct RayPoint // What is there, as far as light that bounces off it is concerned.
{
	float3 Position;
	float3 FlatNormal; // Both on the side that the ray came from.
	float3 Normal;
	float3 Color;
	float Metalness;
	float Roughness;
	float3 Emission;
	uint Flags; // Of its material. Ground has none.
	float Bend; // How far its normal turns within a metre, in radians.
};

static const float Farthest = 1e5;

// So far off its surface a place has to be lifted at least, so that rays from there do not hit just that. Far from the
// middle of the world places are known less exactly.
float LeastLift(float3 place)
{
	const float3 size = abs(place);
	return 1e-3 + 1e-5 * max(size.x, max(size.y, size.z));
}

uint64_t AddressOf(uint2 halves, uint offset)
{
	return (uint64_t(halves.y) << 32 | halves.x) + offset;
}

uint3 CornersOf(RaySurface surface, uint number)
{
	return vk::RawBufferLoad<uint3>(AddressOf(surface.Indices, number * 12), 4);
}

static const uint AttributesSize = 36; // As VertexAttributes in RenderAssets.cpp.

float2 UvOf(RaySurface surface, uint vertex)
{
	return vk::RawBufferLoad<float2>(AddressOf(surface.Attributes, vertex * AttributesSize + 16), 4);
}

float2 SecondUvOf(RaySurface surface, uint vertex)
{
	return vk::RawBufferLoad<float2>(AddressOf(surface.Attributes, vertex * AttributesSize + 24), 4);
}

float3 NormalOf(RaySurface surface, uint vertex)
{
	const uint2 packed = vk::RawBufferLoad<uint2>(AddressOf(surface.Attributes, vertex * AttributesSize), 4);
	const int3 whole = int3(int(packed.x << 16) >> 16, int(packed.x) >> 16, int(packed.y << 16) >> 16);
	return max(whole / 32767.0, -1.0);
}

float4 ColorOf(RaySurface surface, uint vertex)
{
	const uint packed = vk::RawBufferLoad<uint>(AddressOf(surface.Attributes, vertex * AttributesSize + 32), 4);
	return float4(packed & 255, packed >> 8 & 255, packed >> 16 & 255, packed >> 24) / 255.0;
}

float4 SharesOf(RaySurface ground, uint vertex)
{
	const uint packed = vk::RawBufferLoad<uint>(AddressOf(ground.Attributes, vertex * 4), 4);
	return float4(packed & 255, packed >> 8 & 255, packed >> 16 & 255, packed >> 24) / 255.0;
}

float4 PaintOf(RaySurface surface, uint3 at, float3 share)
{
	if (surface.Flags & RaySurfaceIsUnpainted)
		return 1;
	return ColorOf(surface, at.x) * share.x + ColorOf(surface, at.y) * share.y + ColorOf(surface, at.z) * share.z;
}

float3 PositionOf(RaySurface surface, uint vertex)
{
	return vk::RawBufferLoad<float3>(AddressOf(surface.Positions, vertex * 12), 4);
}

float4 SampleTextureAt(uint texture, float2 uv, float mip)
{
	const uint place = NonUniformResourceIndex(texture & 0xffffff), sampler = NonUniformResourceIndex(texture >> 24);
	return g_Textures[place].SampleLevel(g_Samplers[sampler], uv, mip);
}

// The mip in which a circle of this width, in texture coordinates, is about as wide as a pixel.
float MipOf(uint texture, float width)
{
	const uint place = NonUniformResourceIndex(texture & 0xffffff);
	uint2 size;
	uint mips;
	g_Textures[place].GetDimensions(0, size.x, size.y, mips);
	return clamp(log2(max(width * max(size.x, size.y), 1e-6)), 0, mips - 1);
}

// Whether a ray is stopped there: asked only about things that have holes or that one sees through.
bool IsSolid(uint number, uint which, float2 corners)
{
	const RaySurface surface = g_RaySurfaces[number];
	if (surface.Flags & RaySurfaceIsTransparent)
		return false;
	if (!(surface.Flags & RaySurfaceIsCutout))
		return true;
	const uint3 at = CornersOf(surface, which);
	const float3 share = float3(1 - corners.x - corners.y, corners);
	const MaterialData material = g_Materials[surface.Material];
	const float2 uv = UvOf(surface, at.x) * share.x + UvOf(surface, at.y) * share.y + UvOf(surface, at.z) * share.z;
	float opacity = material.Color.a * PaintedOpacity(material, PaintOf(surface, at, share).a);
	if (material.ColorTexture != NoTexture)
		opacity *= SampleTextureAt(material.ColorTexture, PlaceUv(material, uv), 0).a;
	return opacity >= material.CutoutLevel;
}

RayDesc MakeRay(float3 from, float3 direction, float longest)
{
	RayDesc ray;
	ray.Origin = from;
	ray.TMin = 0;
	ray.Direction = direction;
	ray.TMax = longest;
	return ray;
}

RayHit FindHit(float3 from, float3 direction, float longest, bool isSight)
{
	RayQuery<RAY_FLAG_NONE> query;
	query.TraceRayInline(g_RayScene, isSight ? RAY_FLAG_CULL_BACK_FACING_TRIANGLES : RAY_FLAG_NONE, RaysSeeIt,
		MakeRay(from, direction, longest));
	while (query.Proceed())
	{
		const uint surface = query.CandidateInstanceID() + query.CandidateGeometryIndex();
		if (query.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE &&
			(!isSight || query.CandidateTriangleFrontFace() ||
				g_RaySurfaces[surface].Flags & (RaySurfaceIsTwoSided | RaySurfaceIsGround)) &&
			IsSolid(surface, query.CandidatePrimitiveIndex(), query.CandidateTriangleBarycentrics()))
			query.CommitNonOpaqueTriangleHit();
	}
	RayHit hit = (RayHit)0;
	hit.IsHit = query.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
	if (!hit.IsHit)
		return hit;
	hit.IsFront = query.CommittedTriangleFrontFace();
	hit.Distance = query.CommittedRayT();
	hit.Surface = query.CommittedInstanceID() + query.CommittedGeometryIndex();
	hit.Tint = query.CommittedInstanceContributionToHitGroupIndex();
	hit.Triangle = query.CommittedPrimitiveIndex();
	hit.Corners = query.CommittedTriangleBarycentrics();
	hit.WorldFromLocal = query.CommittedObjectToWorld3x4();
	hit.LocalFromWorld = query.CommittedWorldToObject3x4();
	return hit;
}

RayHit TraceRay(float3 from, float3 direction, float longest)
{
	return FindHit(from, direction, longest, false);
}

// As somebody would see it: what has one side only is not there from behind.
RayHit TraceSight(float3 from, float3 direction, float longest)
{
	return FindHit(from, direction, longest, true);
}

// How far it is to the first thing that keeps light from a place, by the same rules as below. -1: there is none.
float WayToObstacle(float3 from, float3 toward, float distance)
{
	RayQuery<RAY_FLAG_CULL_FRONT_FACING_TRIANGLES> query;
	query.TraceRayInline(g_RayScene, RAY_FLAG_NONE, RaysOfLightHitIt, MakeRay(from, toward, distance));
	while (query.Proceed())
	{
		const uint surface = query.CandidateInstanceID() + query.CandidateGeometryIndex();
		if (query.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE &&
			(!query.CandidateTriangleFrontFace() ||
				g_RaySurfaces[surface].Flags & (RaySurfaceIsTwoSided | RaySurfaceIsGround)) &&
			IsSolid(surface, query.CandidatePrimitiveIndex(), query.CandidateTriangleBarycentrics()))
			query.CommitNonOpaqueTriangleHit();
	}
	return query.CommittedStatus() == COMMITTED_NOTHING ? -1 : query.CommittedRayT();
}

// How far it is up to the ground above a place that is under it; -1: it is not.
float WayUpToGround(float3 from, float most)
{
	RayQuery<RAY_FLAG_FORCE_OPAQUE> query;
	query.TraceRayInline(g_RayScene, RAY_FLAG_NONE, RaysForGroundHitIt, MakeRay(from, float3(0, 1, 0), most));
	query.Proceed();
	return query.CommittedStatus() == COMMITTED_NOTHING ? -1 : query.CommittedRayT();
}

// Whether light comes through to a place. As in shadow maps, what has one side only is no obstacle from its front, but
// ground is. The card leaves the others out by itself, except in shapes that have surfaces of both kinds.
bool DoesLightArrive(float3 from, float3 toward, float distance)
{
	RayQuery<RAY_FLAG_CULL_FRONT_FACING_TRIANGLES | RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH> query;
	query.TraceRayInline(g_RayScene, RAY_FLAG_NONE, RaysOfLightHitIt, MakeRay(from, toward, distance));
	while (query.Proceed())
	{
		const uint surface = query.CandidateInstanceID() + query.CandidateGeometryIndex();
		if (query.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE &&
			(!query.CandidateTriangleFrontFace() ||
				g_RaySurfaces[surface].Flags & (RaySurfaceIsTwoSided | RaySurfaceIsGround)) &&
			IsSolid(surface, query.CandidatePrimitiveIndex(), query.CandidateTriangleBarycentrics()))
			query.CommitNonOpaqueTriangleHit();
	}
	return query.CommittedStatus() == COMMITTED_NOTHING;
}

// How deep a place lies behind the first solid thing on the way there, straight through its surface; below 0 if it lies
// before one, or before nothing at all. In metres, and no more than `most` either way. What has holes counts as if it
// were not there.
float DepthBehind(float3 from, float3 to, float most)
{
	RayQuery<RAY_FLAG_NONE> query;
	const float3 way = to - from;
	const float distance = length(way);
	if (distance < 1e-6)
		return -most;
	const float3 direction = way / distance;
	// Beyond the place, too, for what comes soon after it. A surface that is met at a flat angle may be missed so, but then
	// the place is as good as before nothing.
	query.TraceRayInline(g_RayScene, RAY_FLAG_NONE, RaysSeeIt, MakeRay(from, direction, distance + 3 * most));
	while (query.Proceed())
		if (query.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE &&
			!(g_RaySurfaces[query.CandidateInstanceID() + query.CandidateGeometryIndex()].Flags &
				(RaySurfaceIsTransparent | RaySurfaceIsCutout)))
			query.CommitNonOpaqueTriangleHit();
	if (query.CommittedStatus() != COMMITTED_TRIANGLE_HIT)
		return -most;
	const RaySurface surface = g_RaySurfaces[query.CommittedInstanceID() + query.CommittedGeometryIndex()];
	const uint3 at = CornersOf(surface, query.CommittedPrimitiveIndex());
	const float3 a = PositionOf(surface, at.x), b = PositionOf(surface, at.y), c = PositionOf(surface, at.z);
	const float3 flat = mul(cross(b - a, c - a), (float3x3)query.CommittedWorldToObject3x4());
	const float straight = abs(dot(flat, direction)) / max(length(flat), 1e-20);
	return clamp((distance - query.CommittedRayT()) * straight, -most, most);
}

bool IsTwoSided(RayHit hit)
{
	return g_RaySurfaces[hit.Surface].Flags & RaySurfaceIsTwoSided;
}

// What the second layer of a material makes of the color of the first, as Surface.hlsl draws it. The places are those
// of the material's textures, and `width` how wide the ray is there.
float3 WithDetail(MaterialData material, float3 color, float2 uv, float2 secondUv, float width, float painted)
{
	const float tiles = sqrt(abs(material.DetailTiling.x * material.DetailTiling.y));
	const float4 detail = SampleTextureAt(material.DetailTexture, PlaceDetail(material, uv, secondUv),
		MipOf(material.DetailTexture, width * tiles));
	float mask = 1;
	if (material.DetailMask != NoTexture)
		mask = SampleTextureAt(material.DetailMask, uv, MipOf(material.DetailMask, width)).a;
	return AddDetail(material, color, detail, mask, painted);
}

// `width`: how wide the ray is there, in texture coordinates. `painted` is the opacity that is painted on the mesh.
void AddMaterial(inout RayPoint sum, MaterialData material, float share, float2 uv, float2 secondUv, float width,
	float painted)
{
	const float2 placed = PlaceUv(material, uv);
	const float tiles = sqrt(abs(material.UvTurn.x * material.UvTurn.w - material.UvTurn.y * material.UvTurn.z));
	const float placedWidth = width * tiles;
	float3 color = 1;
	if (material.ColorTexture != NoTexture)
		color = SampleTextureAt(material.ColorTexture, placed, MipOf(material.ColorTexture, placedWidth)).rgb;
	if (material.Detail != DetailIsNone)
		color = WithDetail(material, color, placed, PlaceUv(material, secondUv), placedWidth, painted);
	color *= material.Color.rgb;
	float2 metalRough = float2(material.Metalness, material.Roughness);
	if (material.MetalRoughTexture != NoTexture)
		metalRough *=
			SampleTextureAt(material.MetalRoughTexture, placed, MipOf(material.MetalRoughTexture, placedWidth)).bg;
	float3 emission = material.Emission;
	if (material.EmissionTexture != NoTexture)
		emission *= SampleTextureAt(material.EmissionTexture, placed, MipOf(material.EmissionTexture, placedWidth)).rgb;
	sum.Color += color * share;
	sum.Metalness += metalRough.x * share;
	sum.Roughness += metalRough.y * share;
	sum.Emission += emission * share;
}

// As it is drawn, in Terrain.hlsl. `place` and `width` in cells.
void AddLayer(inout RayPoint sum, TerrainLayerData layer, float share, float2 place, float width)
{
	if (share <= 0)
		return;
	if (layer.Material != NoMaterial)
	{
		MaterialData material = g_Materials[layer.Material];
		material.Detail = DetailIsNone;
		AddMaterial(sum, material, share, place * layer.Repeats, 0, width * layer.Repeats, 1);
		sum.Emission = 0; // Ground does not glow.
		return;
	}
	sum.Color += layer.Color * share;
	sum.Roughness += layer.Roughness * share;
}

// `width`: how wide the ray is where it hits, in metres. Textures are read as coarsely.
RayPoint ReadPoint(RayHit hit, float3 from, float3 direction, float width)
{
	const RaySurface surface = g_RaySurfaces[hit.Surface];
	const uint3 at = CornersOf(surface, hit.Triangle);
	const float3 share = float3(1 - hit.Corners.x - hit.Corners.y, hit.Corners);

	RayPoint result;
	result.Position = from + direction * hit.Distance;
	const float3 a = PositionOf(surface, at.x), b = PositionOf(surface, at.y), c = PositionOf(surface, at.z);
	// Both normals as rows times the inverse: so they stay upright when the thing is stretched.
	const float3x3 turn = (float3x3)hit.LocalFromWorld;
	const float3 flat = mul(cross(b - a, c - a), turn);
	result.FlatNormal = flat / max(length(flat), 1e-20);
	if (dot(result.FlatNormal, direction) > 0)
		result.FlatNormal = -result.FlatNormal;
	result.Normal = result.FlatNormal;
	if (!(surface.Flags & RaySurfaceIsGround))
	{
		const float3 smooth = mul(NormalOf(surface, at.x) * share.x + NormalOf(surface, at.y) * share.y +
									  NormalOf(surface, at.z) * share.z,
			turn);
		if (dot(smooth, smooth) > 0)
			result.Normal = normalize(smooth);
		if (dot(result.Normal, result.FlatNormal) < 0)
			result.Normal = -result.Normal;
	}

	const float3x3 stretch = (float3x3)hit.WorldFromLocal;
	const float3 toB = mul(stretch, b - a), toC = mul(stretch, c - a);
	const float metres = length(cross(toB, toC));
	result.Bend = 0;
	result.Color = 0;
	result.Metalness = 0;
	result.Roughness = 0;
	result.Emission = 0;
	result.Flags = 0;
	if (surface.Flags & RaySurfaceIsGround)
	{
		// The pictures of the layers lie flat on the ground, along its cells.
		const float2 alongB = b.xz - a.xz, alongC = c.xz - a.xz;
		const float cells = width * sqrt(abs(alongB.x * alongC.y - alongB.y * alongC.x) / max(metres, 1e-12));
		const float2 place = a.xz * share.x + b.xz * share.y + c.xz * share.z;
		const float4 shares =
			SharesOf(surface, at.x) * share.x + SharesOf(surface, at.y) * share.y + SharesOf(surface, at.z) * share.z;
		const float4 parts = shares / max(dot(shares, 1), 0.004);
		for (uint i = 0; i < TerrainLayers; i++)
			AddLayer(result, g_RayLayers[surface.Material + i], parts[i], place, cells);
		return result;
	}
	const float3 first = normalize(mul(NormalOf(surface, at.x), turn));
	const float turnToB = length(normalize(mul(NormalOf(surface, at.y), turn)) - first);
	const float turnToC = length(normalize(mul(NormalOf(surface, at.z), turn)) - first);
	result.Bend = max(turnToB / max(length(toB), 1e-6), turnToC / max(length(toC), 1e-6));
	const float2 uvA = UvOf(surface, at.x), uvB = UvOf(surface, at.y), uvC = UvOf(surface, at.z);
	const float2 uv = uvA * share.x + uvB * share.y + uvC * share.z;
	const float2 alongB = uvB - uvA, alongC = uvC - uvA;
	const float uvWidth = width * sqrt(abs(alongB.x * alongC.y - alongB.y * alongC.x) / max(metres, 1e-12));
	const MaterialData material = g_Materials[surface.Material];
	const float4 paint = PaintOf(surface, at, share);
	float2 secondUv = 0;
	if (material.Detail != DetailIsNone && material.Flags & DetailOnSecondUv)
		secondUv = SecondUvOf(surface, at.x) * share.x + SecondUvOf(surface, at.y) * share.y +
				   SecondUvOf(surface, at.z) * share.z;
	AddMaterial(result, material, 1, uv, secondUv, uvWidth, paint.a);
	result.Flags = material.Flags;
	result.Color *= paint.rgb;
	if (hit.Tint != 0)
		result.Color *= ColorOfTint(hit.Tint);
	return result;
}
