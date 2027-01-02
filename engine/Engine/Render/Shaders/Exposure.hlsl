// How bright the picture should be: from a count of how many pixels are how bright.
#include "Common.hlsli"

[[vk::push_constant]] ConstantBuffer<ExposurePush> g_Push;
ConstantBuffer<FrameConstants> g_Frame : register(b0, space0);
Texture2D<float4> g_Light : register(t0, space0);
Texture2D<float> g_Distances : register(t1, space0); // Only if there is fog.
RWStructuredBuffer<ExposureState> g_State : register(u0, space0);
RWStructuredBuffer<uint> g_Counts : register(u1, space0);

static const float Darkest = -16; // The first step, as a power of two; eight steps for each doubling.
static const uint StepCount = 256;
static const uint WholePixel = 32; // What one counts that no fog is before.

#include "Fog.hlsli"

// Before anything is drawn: the picture takes what the last one ended with.
[numthreads(1, 1, 1)] void BeginMain()
{
	if (!g_Push.IsAutomatic)
		g_State[0].Current = g_Push.Compensation;
	g_State[0].Used = clamp(g_State[0].Current, 1e-9, 1e9);
	for (uint i = 0; i < StepCount; i++)
		g_Counts[i] = 0;
}

// The share of what a pixel shows that fog hides.
float HiddenAt(uint2 pixel)
{
	const float2 uv = (pixel + 0.5) * g_Frame.PixelSize;
	const float3 direction = DirectionThrough(g_Frame, uv);
	float3 from = g_Frame.CameraPosition;
	if (g_Frame.IsOrthographic)
	{
		const float2 across = (uv * float2(2, -2) + float2(-1, 1)) * g_Frame.ViewScale;
		from += g_Frame.ViewFromWorld[0].xyz * across.x + g_Frame.ViewFromWorld[1].xyz * across.y;
	}
	const float ahead = g_Distances.Load(int3(pixel, 0));
	const float start = g_Frame.FogStart;
	if (ahead >= Nothing)
		return FogBefore(from, direction, start + FogToSky, start) * g_Frame.FogOnSky;
	return FogBefore(from, direction, ahead / max(dot(direction, g_Frame.CameraForward), 1e-3), start);
}

[numthreads(8, 8, 1)] void CountMain(uint3 at : SV_DispatchThreadID)
{
	if (any(at.xy >= g_Push.Size))
		return;
	float3 light = g_Light.Load(int3(at.xy, 0)).rgb / g_State[0].Used;
	uint count = WholePixel;
	// Fog has light of its own, and nothing else in the scene is brighter for it. So an eye that adapted to it would make
	// the whole scene darker for brighter fog. What is behind it counts, as bright as it is without it. As good as nothing
	// is known of that where the fog is thickest: there the fog itself counts, for so little that it only decides where
	// there is hardly anything else.
	if (g_Frame.FogDensity > 0)
	{
		const float left = 1 - HiddenAt(at.xy);
		count = uint(round(WholePixel * saturate(left * 16 - 0.25))); // All from 8 % on, and none below 2 %.
		if (count > 0)
			light = max(light - g_Frame.FogLight * (1 - left), 0) / left;
		else
			count = 1;
	}
	const float step = (log2(max(Luminance(light), 1e-9)) - Darkest) * 8;
	InterlockedAdd(g_Counts[uint(clamp(step, 0, StepCount - 1))], count);
}

[numthreads(1, 1, 1)] void ChooseMain()
{
	// The darkest half does not count, nor the brightest twentieth: neither a night around a lit house nor a lamp in the
	// picture should decide.
	uint all = 0;
	uint i;
	for (i = 0; i < StepCount; i++)
		all += g_Counts[i];
	const float from = all * 0.5, to = all * 0.95;
	float seen = 0, sum = 0, weights = 0;
	for (i = 0; i < StepCount; i++)
	{
		const float count = g_Counts[i];
		const float counted = max(min(seen + count, to) - max(seen, from), 0);
		seen += count;
		sum += counted * (Darkest + (i + 0.5) / 8);
		weights += counted;
	}
	const float average = exp2(sum / max(weights, 1));
	const float wanted = clamp(0.18 / average, g_Push.Darkest, g_Push.Brightest) * g_Push.Compensation;
	// Doublings take the same time each, as for an eye.
	const float before = max(g_State[0].Current, 1e-9);
	g_State[0].Current = exp2(lerp(log2(before), log2(wanted), g_Push.Adaptation));
}
