#pragma once
// How strong a line is in a view of lines, whatever it is an edge of.
#include "Scene.hlsli"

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
