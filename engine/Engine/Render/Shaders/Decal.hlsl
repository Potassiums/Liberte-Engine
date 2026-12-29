// Decals whose materials have no nodes, and the boxes of all.
#include "DecalBox.hlsli"

static float2 s_AcrossX, s_AcrossY; // As in DecalPlace, of this pixel.
#define SampleOnSurface(texture, uv) SampleTextureAcross(texture, uv, s_AcrossX, s_AcrossY)
#define SampleDetail(texture, uv, tiling) SampleTextureAcross(texture, uv, s_AcrossX * tiling, s_AcrossY * tiling)
#include "MaterialSurface.hlsli"

DecalDrawn DecalVertex(uint vertex : SV_VertexID, uint index : SV_InstanceID)
{
	const DecalData decal = g_Decals[index];
	const Instance instance = g_Instances[decal.Instance];
	// Six sides of two triangles, whose corners are the bits of these two numbers.
	const uint side = vertex / 6, axis = side / 2, corner = vertex % 6;
	float2 along = float2(0x16u >> corner & 1, 0x34u >> corner & 1) - 0.5;
	const bool isMirrored = dot(instance.WorldRow0.xyz, cross(instance.WorldRow1.xyz, instance.WorldRow2.xyz)) < 0;
	if ((side % 2 == 1) != isMirrored) // So that all go around the same way as seen from outside.
		along.x = -along.x;
	float3 place;
	place[axis] = side % 2 == 1 ? -0.5 : 0.5;
	place[(axis + 1) % 3] = along.x;
	place[(axis + 2) % 3] = along.y;
	DecalDrawn output;
	output.Position = mul(g_Frame.ClipFromWorld, float4(ToWorld(instance, place * decal.Size), 1));
	output.Decal = index;
	return output;
}

DecalLaid DecalPixel(DecalDrawn input)
{
	const DecalData decal = g_Decals[input.Decal];
	const Instance instance = g_Instances[decal.Instance];
	const MaterialData material = g_Materials[instance.Material];
	const DecalPlace at = PlaceUnder(decal, instance, material, input.Position.xy);
	if (at.Opacity <= 0)
		discard;
	s_AcrossX = at.AcrossX;
	s_AcrossY = at.AcrossY;
	const Surface surface = SurfaceOf(material, material.Color, 1, at.Normal, at.Tangent, at.Uv, at.Uv, true);
	return LayDown(surface, material, at.Opacity, material.NormalTexture != NoTexture, input.Position.xy);
}
