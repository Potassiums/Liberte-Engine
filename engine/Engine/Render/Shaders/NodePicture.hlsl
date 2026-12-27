// What nodes make of an upright square that is a metre wide and seen from straight ahead. As Graph.hlsl it is only
// compiled in the editor.
#include "Graph.hlsli"
#include "Written.hlsli"

[[vk::push_constant]] ConstantBuffer<NodePicturePush> g_Push;

ShaderPoint PointOnSquare(float2 pixel)
{
	ShaderPoint at;
	at.Uv = at.SecondUv = (pixel - g_Push.Corner) / g_Push.Size;
	at.World = at.Object = at.Own = float3(at.Uv.x - 0.5, 0.5 - at.Uv.y, 0);
	at.Origin = 0;
	at.Color = 1;
	at.Normal = at.Facing = float3(0, 0, 1);
	at.Tangent = float4(1, 0, 0, 1);
	at.ToEye = float3(0, 0, 1);
	at.Distance = 1;
	at.Seconds = g_Push.Clock;
	at.IsFront = true;
	at.Material = g_Materials[g_Push.Material];
	at.FirstValue = g_Push.FirstValue;
	at.IsForRays = false;
	return at;
}

// What comes out of a single node: the small picture under it in the editor.
float4 PicturePixel(float4 position : SV_Position) : SV_Target
{
	const ShaderPoint at = PointOnSquare(position.xy);
	Surface surface = PlainSurface(at);
	FillSurface(at, surface);
	return float4(ToSrgb(saturate(surface.Color)), 1);
}

struct Look // Of a whole material, in the same places as in the textures of a plain one.
{
	float4 Color : SV_Target0;
	float4 MetalRough : SV_Target1;
	float4 Emission : SV_Target2;
};

// For rays, which cannot run nodes. The last number of each says how much of the material is there: smaller pictures are
// made by it.
Look LookPixel(float4 position : SV_Position)
{
	ShaderPoint at = PointOnSquare(position.xy);
	at.IsForRays = true;
	Surface surface = PlainSurface(at);
	FillSurface(at, surface);
	const float opacity = at.Material.Flags & MaterialIsCutout ? saturate(surface.Opacity) : 1;
	Look look;
	look.Color = float4(saturate(surface.Color), opacity);
	look.MetalRough = float4(0, saturate(surface.Roughness), saturate(surface.Metalness), opacity);
	look.Emission = float4(clamp(surface.Emission, 0, 60000), opacity);
	return look;
}
