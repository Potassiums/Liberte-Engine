// Decals whose materials are made of nodes. As Graph.hlsl it is only compiled in the editor.
#include "DecalBox.hlsli"

// What nodes make of the place in a texture is known only here and beside it, and there may be something else. By how much
// farther that is than the next pixel on this surface, by so much the steps are too long: along the picture and down.
static float2 s_Shorter;

float4 SampleOnDecal(uint texture, float2 uv)
{
	return SampleTextureAcross(texture, uv, ddx(uv) * s_Shorter.x, ddy(uv) * s_Shorter.y);
}
#define SampleOnSurface(texture, uv) SampleOnDecal(texture, uv)
#include "Graph.hlsli"
#include "Written.hlsli"

DecalLaid DecalPixel(DecalDrawn input)
{
	const DecalData decal = g_Decals[input.Decal];
	const Instance instance = g_Instances[decal.Instance];
	ShaderPoint at;
	at.Material = g_Materials[instance.Material];
	const DecalPlace place = PlaceUnder(decal, instance, at.Material, input.Position.xy);
	s_Shorter = min(float2(length(place.AcrossX), length(place.AcrossY)) /
						max(float2(length(ddx(place.Uv)), length(ddy(place.Uv))), 1e-9),
		1);

	at.World = place.World;
	at.Object = place.InBox * decal.Size;
	at.Origin = float3(instance.WorldRow0.w, instance.WorldRow1.w, instance.WorldRow2.w);
	const float3x3 world = float3x3(instance.WorldRow0.xyz, instance.WorldRow1.xyz, instance.WorldRow2.xyz);
	const float3x3 axes = AxesOf(world);
	at.Own = mul(axes, mul(world, at.Object));
	at.Uv = at.SecondUv = place.Uv;
	at.Color = 1;
	at.Normal = place.Normal;
	at.Facing = mul(axes, at.Normal);
	at.Tangent = place.Tangent;
	const float3 toEye = g_Frame.CameraPosition - at.World;
	at.ToEye = g_Frame.IsOrthographic ? -g_Frame.CameraForward : normalize(toEye);
	at.Distance = length(toEye);
	at.Seconds = g_Frame.Clock;
	at.IsFront = true;
	at.FirstValue = instance.FirstValue;
	at.IsForRays = false;
	const MaterialData material = at.Material;
	at.Material.Flags &= ~MaterialIsCutout; // Which asks for the next pixels once more, to keep leaves from getting thin.

	Surface surface = PlainSurface(at);
	FillSurface(at, surface);
	if (place.Opacity <= 0) // Not before: the pixels beside this one needed it.
		discard;
	return LayDown(surface, material, place.Opacity, SetsNormal(material), input.Position.xy);
}
