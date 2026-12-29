// How far things have got that move by themselves. They are drawn where they are, and know where they were.
#include "Motion.hlsli"
#include "Scene.hlsli"

StructuredBuffer<JointMatrix> g_Before : register(t41, space2); // From each instance to the world, some time before.

struct Drawn
{
	precise float4 Position : SV_Position;
	float4 Now : NOW;
	float4 Before : BEFORE;
};

Drawn MotionVertex([[vk::location(0)]] float3 position : POSITION, [[vk::location(1)]] float3 before : BEFORE,
	uint index : SV_InstanceID)
{
	const uint number = g_Drawn[index];
	const JointMatrix place = g_Before[number];
	const float4 from = float4(before, 1);
	Drawn output;
	output.Position = mul(g_Frame.ClipFromWorld, float4(ToWorld(g_Instances[number], position), 1));
	output.Now = output.Position;
	output.Before =
		mul(g_Motion.ClipBefore, float4(dot(place.Row0, from), dot(place.Row1, from), dot(place.Row2, from), 1));
	return output;
}

float2 MotionPixel(Drawn input) : SV_Target
{
	return HalfWay(input.Now.xy / input.Now.w, input.Before);
}
