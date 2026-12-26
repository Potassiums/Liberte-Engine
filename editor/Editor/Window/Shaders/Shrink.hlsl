// Makes a picture half as large: each pixel is the average of four.
struct ShrinkPush
{
	float2 PixelSize; // How much of the picture one of the smaller one's covers.
};
[[vk::push_constant]] ConstantBuffer<ShrinkPush> g_Push;
Texture2D g_Picture : register(t0);
SamplerState g_Smooth : register(s0);

float4 CornerMain(uint index : SV_VertexID) : SV_Position
{
	return float4(float2((index << 1) & 2, index & 2) * float2(2, -2) + float2(-1, 1), 0, 1);
}

float4 AverageMain(float4 position : SV_Position) : SV_Target
{
	return g_Picture.SampleLevel(g_Smooth, position.xy * g_Push.PixelSize, 0);
}
