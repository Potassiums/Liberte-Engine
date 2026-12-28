// Draws the sky of an atmosphere behind everything: the light in the air, thin clouds, and beyond them sun, moon and
// stars.
#include "AirTables.hlsli"

// The numbers go on where those of the scene end (Scene.hlsli), whose frame this shares.
ConstantBuffer<FrameConstants> g_Frame : register(b0, space0);
ConstantBuffer<SkyMoment> g_Moment : register(b1, space1);
Texture2D<float4> g_Through : register(t3, space1);
Texture2D<float4> g_Around : register(t4, space1);
Texture2D<float4> g_Noise : register(t5, space1);
StructuredBuffer<ExposureState> g_Exposure : register(t6, space1);
SamplerState g_Clamp : register(s18, space1);
SamplerState g_Turning : register(s19, space1); // Goes on across, but not up.
SamplerState g_Wrap : register(s20, space1);
#include "Fog.hlsli"
#include "SkySeen.hlsli"

float4 AtmospherePixel(ScreenVertex input) : SV_Target
{
	float3 direction = g_Frame.CameraForward;
	if (!g_Frame.IsOrthographic)
	{
		const float4 at = mul(g_Frame.WorldFromClip, float4(input.Uv * float2(2, -2) + float2(-1, 1), 1, 1));
		direction = normalize(at.xyz / at.w - g_Frame.CameraPosition);
	}
	const float pixel = max(2 * g_Frame.ViewScale.y * g_Frame.PixelSize.y, 1e-5); // The angle it spans.
	const float3 light = SkyThroughFog(
		SkySeen(direction, pixel, pixel, true) * g_Frame.SkyLight, g_Frame.CameraPosition, direction, g_Frame.FogStart);
	return float4(clamp(light * g_Exposure[0].Used, 0, 60000), 1);
}
