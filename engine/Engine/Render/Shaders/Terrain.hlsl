// Draws terrain with its four layers and all light.
#define TerrainSpace space3
#include "ProbeTypes.hlsli"
// Far away ground is drawn coarser than rays know it, and where probes stand far apart finer. What then lies below the
// ground of the rays would be black: no probe sees it.
float3 GroundForProbes(ProbeVolume volume);
#define PlaceForProbes(volume, position) GroundForProbes(volume)
#include "ShownSurface.hlsli"
#include "Terrain.hlsli"
#include "UvTurn.hlsli"

Texture2D<float> g_SceneDepth : register(t20, space2); // Only for the mask.

struct Drawn
{
	precise float4 Position : SV_Position;
	float3 World : WORLD;
	float2 Place : PLACE; // In cells.
	nointerpolation uint Terrain : TERRAIN;
};

Drawn GroundVertex(uint vertex : SV_VertexID, uint index : SV_InstanceID)
{
	const TerrainPatch square = g_Patches[index];
	const TerrainData terrain = g_Terrains[square.Terrain];
	precise const float3 place = PlaceOnTerrain(terrain, square, vertex);
	Drawn output;
	output.World = TerrainToWorld(terrain, place);
	output.Position = mul(g_Frame.ClipFromWorld, float4(TerrainToWorld(terrain, place), 1));
	output.Place = place.xz;
	output.Terrain = square.Terrain;
	return output;
}

struct Footing // Where a pixel is in the pictures of a material, and how far it is to the next ones.
{
	float2 Uv;
	float2 AcrossX;
	float2 AcrossY;
};

float4 SampleAt(uint texture, Footing at)
{
	const uint place = NonUniformResourceIndex(texture & 0xffffff), sampler = NonUniformResourceIndex(texture >> 24);
	return g_Textures[place].SampleGrad(g_Samplers[sampler], at.Uv, at.AcrossX, at.AcrossY);
}

struct Ground // What all layers together come to.
{
	float3 Color;
	float2 Bumps; // How much it rises there over a metre along x and z.
	float Metalness;
	float Roughness;
	float Occlusion;
	float Missing;
};

void AddLayer(inout Ground sum, TerrainLayerData layer, float share, float2 place, float2 acrossX, float2 acrossY)
{
	if (layer.Material == NoMaterial)
	{
		sum.Color += layer.Color * share;
		sum.Roughness += layer.Roughness * share;
		sum.Occlusion += share;
		return;
	}
	const MaterialData material = g_Materials[layer.Material];
	Footing at;
	at.Uv = PlaceUv(material, place * layer.Repeats);
	at.AcrossX = PlaceUv(material, acrossX * layer.Repeats) - material.UvOffset;
	at.AcrossY = PlaceUv(material, acrossY * layer.Repeats) - material.UvOffset;
	float3 color = material.Color.rgb;
	if (material.ColorTexture != NoTexture)
		color *= SampleAt(material.ColorTexture, at).rgb;
	float2 metalRough = float2(material.Metalness, material.Roughness);
	if (material.MetalRoughTexture != NoTexture)
		metalRough *= SampleAt(material.MetalRoughTexture, at).bg;
	float occlusion = 1;
	if (material.OcclusionTexture != NoTexture)
		occlusion += material.OcclusionStrength * (SampleAt(material.OcclusionTexture, at).r - 1);
	if (material.NormalTexture != NoTexture)
	{
		float3 bent;
		bent.xy = (SampleAt(material.NormalTexture, at).xy * 2 - 1) * material.NormalStrength;
		bent.z = sqrt(saturate(1 - dot(bent.xy, bent.xy)));
		// Along U and V of the picture, where V goes down, and from there along x and z of the ground.
		const float2 slope = float2(-bent.x, bent.y) / max(bent.z, 0.05);
		const float4 turn = TurnOfUv(material);
		sum.Bumps += (turn.xy * slope.x + turn.zw * slope.y) * share;
	}
	sum.Color += color * share;
	sum.Metalness += metalRough.x * share;
	sum.Roughness += metalRough.y * share;
	sum.Occlusion += occlusion * share;
	sum.Missing += material.Flags & MaterialIsMissing ? share : 0;
}

// How high it lies in triangles that are so many cells wide, cut as the cells are.
float HeightAt(int2 cells, float2 place, int step)
{
	const float2 at = place / step;
	const int2 square = clamp(int2(at), 0, cells / step - 1);
	const float2 part = at - square;
	const int2 side = part.x > part.y ? int2(1, 0) : int2(0, 1);
	const float first = g_Heights.Load(int3(square * step, 0));
	const float second = g_Heights.Load(int3((square + side) * step, 0));
	const float last = g_Heights.Load(int3((square + 1) * step, 0));
	return first + (second - first) * max(part.x, part.y) + (last - second) * min(part.x, part.y);
}

static uint s_Terrain; // Of the pixel, with its place in cells.
static float2 s_Place;

// Where the ground is, or above that where it is for rays: as in GroundCut, in the box of this volume.
float3 GroundForProbes(ProbeVolume volume)
{
	const TerrainData terrain = g_Terrains[s_Terrain];
	const int step = int(1u << firstbithigh(uint(clamp(volume.GroundWidth / terrain.CellSize, 1, 128))));
	float height = HeightAt(terrain.Cells, s_Place, 1);
	if (step > 1)
		height = max(height, HeightAt(terrain.Cells, s_Place, step));
	return TerrainToWorld(terrain, float3(s_Place.x, height, s_Place.y));
}

[earlydepthstencil] // What is hidden writes nothing, also not beside the picture (Lighting.hlsli).
float4 GroundPixel(Drawn input) : SV_Target
{
	s_Terrain = input.Terrain;
	s_Place = input.Place;
	const TerrainData terrain = g_Terrains[input.Terrain];
	const float2 slopes = SlopesAt(terrain, input.Place);
	const float2 acrossX = ddx(input.Place), acrossY = ddy(input.Place);
	const float4 shares = g_Shares.Sample(g_Samplers[SmoothClampedSampler], input.Place / terrain.Cells);
	Ground ground = (Ground)0;
	float all = 0;
	[loop] for (uint i = 0; i < TerrainLayers; i++)
		if (shares[i] > 0.004)
		{
			AddLayer(ground, terrain.Layers[i], shares[i], input.Place - terrain.Origin, acrossX, acrossY);
			all += shares[i];
		}
	const float part = 1 / max(all, 0.004);

	Surface surface;
	surface.Color = ground.Color * part;
	surface.Opacity = 1;
	surface.FlatNormal = TerrainNormal(terrain, slopes);
	// Bumps are as high as they are on a mesh, however the terrain is stretched: so many metres over one of the world.
	const float2 rise = terrain.Stretch * terrain.CellSize / terrain.HeightSize;
	surface.Normal = TerrainNormal(terrain, slopes + ground.Bumps * part * rise);
	surface.Metalness = ground.Metalness * part;
	surface.Roughness = ground.Roughness * part;
	surface.Occlusion = ground.Occlusion * part;
	surface.Emission = 0;
	surface.Roughness = RoughnessAcrossPixel(surface);
	MaterialData material = (MaterialData)0;
	material.Flags = ground.Missing * part > 0.5 ? MaterialIsMissing : 0;
	return ShowSurface(surface, material, input.World, input.Position.xy);
}

// As MaskPixel in Overlay.hlsl.
float2 GroundMaskPixel(Drawn input) : SV_Target
{
	const bool isSeen = input.Position.z >= g_SceneDepth.Load(int3(input.Position.xy, 0)) * 0.999;
	return float2(g_Terrains[input.Terrain].Outline * 0.5, isSeen ? 1 : 0);
}
