// The next smaller mip of a picture, in which what cannot be seen has no say about the colour.
Texture2D<float4> g_From : register(t0);
[[vk::image_format("rgba16f")]] RWTexture2D<float4> g_To : register(u0);

[numthreads(8, 8, 1)]
void ShrinkMain(uint3 at : SV_DispatchThreadID)
{
	uint2 size;
	g_To.GetDimensions(size.x, size.y);
	if (any(at.xy >= size))
		return;
	float3 color = 0, plain = 0;
	float opacity = 0;
	for (uint i = 0; i < 4; i++)
	{
		const float4 one = g_From.Load(int3(at.xy * 2 + uint2(i & 1, i >> 1), 0));
		color += one.rgb * one.a;
		plain += one.rgb;
		opacity += one.a;
	}
	g_To[at.xy] = float4(opacity > 0 ? color / opacity : plain / 4, opacity / 4);
}
