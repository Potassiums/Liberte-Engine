// Draws a scene as lines alone: the edges of all triangles, and those of the squares in which sprites and tiles lie.
#include "Scene.hlsli"

StructuredBuffer<SpriteData> g_Sprites : register(t21, space2);
StructuredBuffer<uint> g_Tiles : register(t23, space2);

struct Wire
{
	float4 Position : SV_Position;
	float4 Color : COLOR;
};

static const float FullLine = 14; // Pixels between them from which on lines are drawn as strong as they can be.

// In the screen's numbers. `gap`: how far apart the lines around it are. The smaller that is in the picture, the more
// of them lie on each pixel, so the weaker they are: else all that is far or fine would be one bright patch.
Wire WireAt(float3 world, uint outline, float gap)
{
	Wire output;
	output.Position = mul(g_Frame.ClipFromWorld, float4(world, 1));
	const float pixels =
		gap * length(g_Frame.ClipFromWorld[1].xyz) / (2 * g_Frame.PixelSize.y * max(output.Position.w, 1e-6));
	const float strength = clamp(pixels / FullLine, 0.05, 1);
	// A grey without any colour: many weak ones on top of each other would show how each channel is rounded.
	output.Color = float4(((outline > 0 ? 1 : 0.69) * strength).xxx, strength);
	return output;
}

Wire MeshVertex([[vk::location(0)]] float3 position : POSITION, uint index : SV_InstanceID)
{
	const Instance instance = g_Instances[g_Drawn[index]];
	return WireAt(ToWorld(instance, position), instance.Outline, asfloat(instance.Tint));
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
