#pragma once
// Where what a pixel shows is, and which way it faces. Whoever includes this has declared g_Frame and g_Normals before.

static const float Nothing = 1e6; // The distance of the sky.

// In view space with depth going forward: right, down, ahead. That is how the picture lies.
float3 PlaceAt(float2 pixel, float distance)
{
	const float2 clip = pixel * g_Frame.PixelSize * 2 - 1;
	return float3(clip * g_Frame.ViewScale * (g_Frame.IsOrthographic ? 1.0 : distance), distance);
}

float3 NormalAt(uint2 pixel)
{
	const float3 normal = mul((float3x3)g_Frame.ViewFromWorld, UnpackNormal(g_Normals.Load(int3(pixel, 0))));
	return float3(normal.x, -normal.y, -normal.z);
}

// How many metres the picture is high there.
float HeightOfView(float distance)
{
	return 2 * g_Frame.ViewScale.y * (g_Frame.IsOrthographic ? 1.0 : distance);
}

// How many pixels a metre is long there, if one looks at it straight.
float PixelsPerMetre(float distance)
{
	return g_Frame.ScreenSize.y / HeightOfView(distance);
}

float3 TurnFromView(float3 way) // To the world.
{
	return mul(float3(way.x, -way.y, -way.z), (float3x3)g_Frame.ViewFromWorld); // Its rows stand upright on each other.
}

float3 FromView(float3 place)
{
	return g_Frame.CameraPosition + TurnFromView(place);
}
