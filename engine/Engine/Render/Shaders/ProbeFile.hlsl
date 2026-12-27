// Between the textures in which the light of probes is looked up and the plain numbers of a file: BakedLight.h. For each
// probe ProbeWords of them: its place, then the light with two halves in each word, then the depths with four.
#include "ProbeTypes.hlsli"

[[vk::push_constant]] ConstantBuffer<ProbeFilePush> g_Push : register(b0);
StructuredBuffer<float4> g_ProbePlaces : register(t9);
Texture2D<float4> g_ProbeLight : register(t10);
Texture3D<float> g_ProbeSight : register(t11);
StructuredBuffer<uint> g_Words : register(t13);
RWStructuredBuffer<uint> g_WordsOut : register(u0);
[[vk::image_format("rgba32f")]] RWTexture2D<float4> g_LightOut : register(u1);
[[vk::image_format("r8")]] RWTexture3D<float> g_SightOut : register(u2);
RWStructuredBuffer<float4> g_PlacesOut : register(u3);
RWStructuredBuffer<float4> g_Sums : register(u4);

static const uint PlaceWords = 4;
static const uint LightWords = ProbeTexels * ProbeTexels * 2;

uint2 TileOf(uint probe)
{
	return uint2(probe % ProbeTilesAcross, probe / ProbeTilesAcross) * ProbeTexels;
}

uint3 BlockOf(uint probe)
{
	return uint3(probe % SightsAcross, probe / SightsAcross % SightsDown, probe / (SightsAcross * SightsDown)) *
		   SightSize;
}

// Adds what is known now to what was known before with other rays.
[numthreads(ProbeTexels, ProbeTexels, 1)]
void AddMain(uint3 group : SV_GroupID, uint3 inGroup : SV_GroupThreadID, uint index : SV_GroupIndex)
{
	g_Sums[group.x * ProbeTexels * ProbeTexels + index] +=
		g_ProbeLight.Load(uint3(TileOf(g_Push.First + group.x) + inGroup.xy, 0));
}

[numthreads(64, 1, 1)]
void PackMain(uint3 group : SV_GroupID, uint3 inGroup : SV_GroupThreadID)
{
	uint word = group.y * 64 + inGroup.x;
	if (word >= ProbeWords)
		return;
	const uint probe = g_Push.First + group.x, out_ = group.x * ProbeWords + word;
	if (word < PlaceWords)
	{
		g_WordsOut[out_] = asuint(g_ProbePlaces[probe][word]);
		return;
	}
	word -= PlaceWords;
	if (word < LightWords)
	{
		const float4 light = g_Sums[group.x * ProbeTexels * ProbeTexels + word / 2] / g_Push.Sums;
		g_WordsOut[out_] = PackLight(light)[word % 2];
		return;
	}
	word -= LightWords;
	const uint first = word * 4;
	uint four = 0;
	for (uint i = 0; i < 4; i++)
	{
		const uint3 at = uint3((first + i) % SightSize, (first + i) / SightSize % SightSize,
			(first + i) / (SightSize * SightSize));
		four |= uint(round(g_ProbeSight.Load(uint4(BlockOf(probe) + at, 0)) * 255)) << (i * 8);
	}
	g_WordsOut[out_] = four;
}

[numthreads(ProbeTexels, ProbeTexels, 1)]
void LightMain(uint3 group : SV_GroupID, uint3 inGroup : SV_GroupThreadID, uint index : SV_GroupIndex)
{
	const uint probe = g_Push.First + group.x, words = group.x * ProbeWords;
	if (index == 0)
		g_PlacesOut[probe] = asfloat(uint4(g_Words[words], g_Words[words + 1], g_Words[words + 2], g_Words[words + 3]));
	g_LightOut[TileOf(probe) + inGroup.xy] =
		UnpackLight(uint2(g_Words[words + PlaceWords + index * 2], g_Words[words + PlaceWords + index * 2 + 1]));
}

[numthreads(4, 4, 4)]
void SightMain(uint3 group : SV_GroupID, uint3 inGroup : SV_GroupThreadID)
{
	const uint probe = g_Push.First + group.y;
	const uint3 at = uint3(group.x % 3, group.x / 3 % 3, group.x / 9) * 4 + inGroup;
	const uint number = (at.z * SightSize + at.y) * SightSize + at.x;
	const uint word = g_Words[group.y * ProbeWords + PlaceWords + LightWords + number / 4];
	g_SightOut[BlockOf(probe) + at] = (word >> (number % 4 * 8) & 255) / 255.0;
}
