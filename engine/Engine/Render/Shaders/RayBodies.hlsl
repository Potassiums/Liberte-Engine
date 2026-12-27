// Puts particles that are bodies among what rays meet. Only the card knows where they are.
#include "RayTypes.hlsli"

struct Placed // As the card wants it.
{
	float4 Rows[3];
	uint SurfaceAndMask;
	uint TintAndFlags; // The first 24 bits are meant for tables of shaders, which there are none of here.
	uint2 Shape;
};

StructuredBuffer<Instance> g_Instances : register(t0, space0);
RWStructuredBuffer<Placed> g_Out : register(u0, space0);
[[vk::push_constant]] ConstantBuffer<RayBodyPush> g_Push;

[numthreads(64, 1, 1)] void PlaceMain(uint3 at : SV_DispatchThreadID)
{
	if (at.x >= g_Push.Count)
		return;
	const Instance instance = g_Instances[g_Push.First + at.x];
	Placed placed;
	placed.Rows[0] = instance.WorldRow0;
	placed.Rows[1] = instance.WorldRow1;
	placed.Rows[2] = instance.WorldRow2;
	placed.SurfaceAndMask = g_Push.Surface | (g_Push.MaskAndFlags & 0xff) << 24;
	const uint tint = instance.Tint & 0xffffff;
	// 0 stands for a thing without one, and black has other numbers too.
	placed.TintAndFlags = (instance.Tint != 0 && tint == 0 ? 1u << 21 : tint) | (g_Push.MaskAndFlags >> 8) << 24;
	// One that is gone has no size. Without a shape the card leaves it out.
	const bool isGone = !any(instance.WorldRow0.xyz) && !any(instance.WorldRow1.xyz) && !any(instance.WorldRow2.xyz);
	placed.Shape = isGone ? 0 : g_Push.Shape;
	g_Out[g_Push.FirstOut + at.x] = placed;
}
