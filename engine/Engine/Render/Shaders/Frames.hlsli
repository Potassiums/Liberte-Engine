#pragma once
// Colours out of a frame, a part of a picture that knows nothing of what lies beside it: for sprites, tiles, particles and
// the interface. Whoever includes this has g_Textures and g_Samplers already.
#include "Common.hlsli"

uint2 Unpack(uint two)
{
	return uint2(two & 0xffff, two >> 16);
}

// One of the smaller and smaller pictures. `at` and the frame's corners are in pixels of the largest. What is asked for
// stays inside the frame: only those pixels count that lie in it as a whole, so that nothing of its neighbours is seen.
float4 SampleMip(FrameData frame, float2 at, uint2 first, uint2 end, uint mip)
{
	const float scale = 1u << mip;
	const float2 inside = clamp(at / scale, ceil(first / scale) + 0.5, floor(end / scale) - 0.5);
	const float2 size = max(Unpack(frame.UploadedSize) >> mip, 1);
	const uint place = NonUniformResourceIndex(frame.Texture);
	return g_Textures[place].SampleLevel(g_Samplers[SmoothClampedSampler], inside / size, mip);
}

// `at`: pixels to the right and down from the frame's upper left corner. `acrossX` and `acrossY`: how far that moves from
// one pixel of the screen to the next. The colour is multiplied with the opacity already.
float4 SampleFrame(FrameData frame, float2 at, float2 acrossX, float2 acrossY)
{
	if (frame.Flags & FrameIsPlain)
		return 1;
	// Frame layout stays in source pixels. Only whole uploaded texels belong to this frame.
	const uint2 original = Unpack(frame.PictureSize), uploaded = Unpack(frame.UploadedSize);
	const uint2 corner = Unpack(frame.At);
	const uint2 first = (corner * uploaded + original - 1) / original;
	const uint2 end = (corner + Unpack(frame.Size)) * uploaded / original;
	const float2 size = end - first;
	const float2 ratio = float2(uploaded) / original;
	at = (at + corner) * ratio;
	acrossX *= ratio;
	acrossY *= ratio;
	const float most = min(frame.Flags & FrameLastMip, floor(log2(min(size.x, size.y) + 1)) - 1);
	const float level = clamp(0.5 * log2(max(dot(acrossX, acrossX), dot(acrossY, acrossY))), 0, max(most, 0));
	if (level == 0 && (frame.Flags & FrameIsPixelated))
	{
		// Squares whose edges are as soft as a pixel of the screen is wide. If they lie exactly on its pixels, they are as
		// sharp as can be; if not, they are at least all of the same size.
		const float2 wide = max(abs(acrossX) + abs(acrossY), 1e-6);
		const float2 edge = floor(at + 0.5);
		at = edge + clamp((at - edge) / wide, -0.5, 0.5);
	}
	const uint mip = (uint)level;
	const float4 color = SampleMip(frame, at, first, end, mip);
	return level > mip ? lerp(color, SampleMip(frame, at, first, end, mip + 1), level - mip) : color;
}

// Along one side of a window that is `extent` pixels long, for a frame of `size`: the borders keep their size, or get
// smaller together where there is no room for them. Returns the place in the frame, and how fast it goes there.
float2 Slice(float at, float extent, float size, float first, float last)
{
	const float both = first + last, room = min(extent / max(both, 1e-3), 1);
	if (at < first * room)
		return float2(at / room, 1 / room);
	if (at > extent - last * room)
		return float2(size - (extent - at) / room, 1 / room);
	const float speed = (size - both) / max(extent - both * room, 1e-3);
	return float2(first + (at - first * room) * speed, speed);
}
