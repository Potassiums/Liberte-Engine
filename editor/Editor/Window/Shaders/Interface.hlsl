// Draws the editor's interface: triangles with a colour and a texture, in the numbers of the screen, not of light.
struct InterfacePush
{
	float2 Scale; // From points to the picture's -1 to 1.
	float2 Move;
	uint Mode; // PictureMode
};
[[vk::push_constant]] ConstantBuffer<InterfacePush> g_Push;
Texture2D g_Picture : register(t0);
SamplerState g_Filter : register(s0);

struct Corner
{
	float4 Position : SV_Position;
	float2 Uv : TEXCOORD;
	float4 Color : COLOR;
};

Corner VertexMain(float2 position : POSITION, float2 uv : TEXCOORD, float4 color : COLOR)
{
	Corner corner;
	corner.Position = float4(position * g_Push.Scale + g_Push.Move, 0, 1);
	corner.Uv = uv;
	corner.Color = color;
	return corner;
}

float4 PixelMain(Corner corner) : SV_Target
{
	float4 pixel = g_Picture.Sample(g_Filter, corner.Uv);
	if (g_Push.Mode == 1)
	{
		// Sprite copies are premultiplied in linear light. The interface blends straight colors in sRGB.
		float3 light = saturate(pixel.rgb / max(pixel.a, 1e-5));
		pixel.rgb = select(light <= 0.0031308, 12.92 * light, 1.055 * pow(light, 1 / 2.4) - 0.055);
	}
	else if (g_Push.Mode == 2)
	{
		float2 xy = pixel.rg * 2 - 1;
		pixel.b = 0.5 + 0.5 * sqrt(saturate(1 - dot(xy, xy)));
	}
	return corner.Color * pixel;
}
