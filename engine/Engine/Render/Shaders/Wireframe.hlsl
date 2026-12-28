// Draws a scene as lines alone: the edges of all triangles, and those of the squares in which sprites and tiles lie.
#include "Wires.hlsli"

StructuredBuffer<SpriteData> g_Sprites : register(t21, space2);
StructuredBuffer<uint> g_Tiles : register(t23, space2);

Wire MeshVertex([[vk::location(0)]] float3 position : POSITION, uint index : SV_InstanceID)
{
	const Instance instance = g_Instances[g_Drawn[index]];
	return WireAt(ToWorld(instance, position), instance.Flags & InstanceOutline, asfloat(instance.Tint));
}

// Eight corners go once around a square, two for each side. A square of a map has them for each of its cells.
Wire SquareVertex(uint vertex : SV_VertexID, uint index : SV_InstanceID)
{
	const SpriteData sprite = g_Sprites[index];
	const uint corner = (vertex % 8 + 1) / 2 % 4, cell = vertex / 8;
	float2 along = float2(corner == 1 || corner == 2, corner >= 2);
	if (sprite.Flags & SpriteIsTiles)
		along += (int2)sprite.Extent + int2(cell % TilesAcross, cell / TilesAcross);
	Wire output = WireAt(sprite.Corner + sprite.Right * along.x + sprite.Up * along.y,
		sprite.Flags >> SpriteOutlineShift, min(length(sprite.Right), length(sprite.Up)));
	if (sprite.Flags & SpriteIsTiles && g_Tiles[sprite.FirstTile + cell] == NoTile)
		output.Position = float4(0, 0, -1, 1); // Nowhere in the picture.
	return output;
}

float4 WirePixel(Wire input) : SV_Target
{
	return input.Color;
}
