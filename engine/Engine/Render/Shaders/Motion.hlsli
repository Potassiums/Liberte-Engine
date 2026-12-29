#pragma once
// What a pixel moved by in the picture, for all that measures it.
#include "SharedTypes.hlsli"

#ifndef MotionSpace
#define MotionSpace space2
#endif

ConstantBuffer<MotionConstants> g_Motion : register(b2, MotionSpace);

float2 NoLongerThan(float2 way, float most)
{
	const float squared = dot(way, way);
	return squared > most * most ? way * (most / sqrt(squared)) : way;
}

// Half of the way that something goes in the picture while its light is gathered, in pixels. It is where these say, in
// clip space, and was there some time before.
float2 HalfWay(float2 now, float4 before)
{
	if (before.w <= 0) // Behind the camera: nobody knows from where it came into the picture.
		return 0;
	const float2 way = (now - before.xy / before.w) * float2(0.5, -0.5) * g_Motion.Size;
	return NoLongerThan(way * g_Motion.Share, g_Motion.Most);
}
