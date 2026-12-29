#include "Engine/Sky/Daylight.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <numbers>

namespace Engine
{

static constexpr float s_Pi = std::numbers::pi_v<float>;
// All for a sun of 1 above the air.
static constexpr float s_FullMoon = 2.4e-6f;
static constexpr vec3 s_MoonColor{0.66f, 0.88f, 1.32f}; // Bluish, as eyes that are used to the dark see it.
static constexpr vec3 s_NightGlow{0.95e-8f, 1.6e-8f, 2.6e-8f};
// How much of its light the sky is drawn with at night: less than falls from it on things, or a sky to which the eye is
// used would look like one of the day, and moonlight would drown the stars.
static constexpr float s_MoonInAir = 0.24f, s_GlowInAir = 0.42f;
static constexpr float s_Noon = 0.24f; // How bright a scene is then.

static float Luminance(const vec3& color)
{
	return glm::dot(color, vec3(0.2126f, 0.7152f, 0.0722f));
}

float ShownBrightness(float light)
{
	// By how many powers of ten it is below noon: full through the day, two thirds with the sun on the horizon, a
	// quarter at the end of twilight, and a night in which one can still see where one goes.
	static constexpr float Points[][2] = {{-9, 0.06f}, {-7.2f, 0.10f}, {-5.8f, 0.24f}, {-4.4f, 0.37f}, {-3, 0.53f},
		{-1.9f, 0.72f}, {-0.9f, 0.92f}, {0, 1}, {1, 1.02f}};
	constexpr size_t Last = std::size(Points) - 1;
	const float at = std::clamp(std::log10(std::max(light, 1e-12f)), Points[0][0], Points[Last][0]);
	size_t i = 0;
	while (i + 1 < Last && at > Points[i + 1][0])
		i++;
	// A curve through the points that has no corners and never turns back (Fritsch and Carlson 1980).
	const auto rise = [](size_t from)
	{ return (Points[from + 1][1] - Points[from][1]) / (Points[from + 1][0] - Points[from][0]); };
	const auto slope = [&](size_t point)
	{
		if (point == 0 || point == Last)
			return rise(std::min(point, Last - 1));
		const float before = rise(point - 1), after = rise(point);
		return 2 * before * after / (before + after);
	};
	const float width = Points[i + 1][0] - Points[i][0], t = (at - Points[i][0]) / width;
	const float squared = t * t, cubed = squared * t;
	return (2 * cubed - 3 * squared + 1) * Points[i][1] + (cubed - 2 * squared + t) * width * slope(i) +
		   (3 * squared - 2 * cubed) * Points[i + 1][1] + (cubed - squared) * width * slope(i + 1);
}

// `period`: after so many metres a layer begins again. `cells`: so many clouds stand beside each other in it. `bumps`:
// how large what they are made of is, in metres.
static Shaders::CloudLayer LayerOf(float period, uint32_t cells, float bumps, float size, CloudPattern pattern)
{
	Shaders::CloudLayer layer{};
	layer.Period = period * size;
	layer.Cells = cells;
	// A multiple of three, because the largest shapes in a storm are as large as three of these.
	layer.Bumps = 3 * std::max(std::round(layer.Period / (3 * bumps)), 1.0f);
	layer.Pattern = static_cast<uint32_t>(pattern);
	return layer;
}

static Shaders::CloudSky CloudsOf(const Atmosphere& atmosphere)
{
	static_assert(static_cast<uint32_t>(CloudPattern::Lenses) == Shaders::CloudLenses);
	Shaders::CloudSky clouds{};
	const float turn = glm::radians(atmosphere.WindDirection);
	clouds.Along = {-std::sin(turn), -std::cos(turn)};
	const float usual = Shaders::CloudPeriod;
	Shaders::CloudLayer& low = clouds.Layers[0];
	Shaders::CloudLayer& mid = clouds.Layers[1];
	if (atmosphere.CloudCover > 0 && atmosphere.CloudDensity > 0) // Rays would look for what cannot be seen.
	{
		low =
			LayerOf(usual, 24, usual / 12 * atmosphere.CloudDetailSize, atmosphere.CloudSize, atmosphere.CloudPattern);
		low.Cover = atmosphere.CloudCover;
		low.Bottom = atmosphere.CloudHeight;
		low.Thickness = atmosphere.CloudThickness;
		low.Density = 0.045f * atmosphere.CloudDensity;
		low.Detail = atmosphere.CloudDetail;
		low.Shear = atmosphere.WindShear;
		low.Anvil = atmosphere.CloudAnvil;
		low.Lift = atmosphere.CloudPattern == CloudPattern::Lenses ? 0.45f : 0;
	}
	if (atmosphere.MidCloudCover > 0 && atmosphere.MidCloudDensity > 0)
	{
		mid = LayerOf(usual / 2, 64, usual / 36, atmosphere.MidCloudSize, atmosphere.MidCloudPattern);
		mid.Cover = atmosphere.MidCloudCover;
		mid.Bottom = atmosphere.MidCloudHeight;
		mid.Thickness = atmosphere.MidCloudThickness;
		mid.Density = 0.045f * atmosphere.MidCloudDensity;
		mid.Detail = atmosphere.MidCloudDetail;
		mid.Shear = atmosphere.WindShear;
		mid.Lift = atmosphere.MidCloudPattern == CloudPattern::Lenses ? 0.45f : 0.25f;
	}
	// The card takes them from the lowest up.
	if (low.Cover > 0 && mid.Cover > 0 && mid.Bottom < low.Bottom)
		std::swap(low, mid);
	return clouds;
}

const Daylight& DaylightMaker::Of(const Atmosphere& atmosphere)
{
	if (m_IsMade && m_MadeFor == atmosphere)
		return m_Light;
	m_IsMade = true;
	m_MadeFor = atmosphere;
	m_Air.Set(MixOf(atmosphere));
	m_Light = {};
	Daylight& light = m_Light;
	light.At = HeavensOf(atmosphere);
	const Heavens& at = light.At;

	// By its phase the moon loses light faster than its lit face gets smaller (Allen 1973); here a little less so, or
	// nights of a half moon would be as dark as those without one.
	const float fromFull = glm::degrees(std::acos(std::clamp(2 * at.MoonLit - 1, -1.0f, 1.0f)));
	const float byPhase = std::pow(10.0f, -0.24f * (0.026f * fromFull + 4e-9f * std::pow(fromFull, 4.0f)));
	const vec3 moon = s_MoonColor * (s_FullMoon * atmosphere.MoonIntensity * byPhase);
	const vec3 sunHere = m_Air.Through(0, at.ToSun.y), moonHere = m_Air.Through(0, at.ToMoon.y) * moon;
	const vec3 sunInAir = m_Air.FromSky(at.ToSun.y), moonInAir = m_Air.FromSky(at.ToMoon.y) * moon;
	const vec3 fromSky = sunInAir + moonInAir + s_NightGlow * s_Pi;

	// --- the eye ---

	// On what stands and what lies. The sky counts for more than it gives, or the shade would become far brighter while
	// the last sunlight goes. As it is, it gets twice as bright from the afternoon to sunset, and darker from then on.
	const auto falls = [](const vec3& strength, float up) { return Luminance(strength) * std::max(up, 0.65f); };
	const float brightness =
		(falls(sunHere, at.ToSun.y) + falls(moonHere, at.ToMoon.y) + 3.5f * Luminance(fromSky)) / (1.35f * s_Pi);
	const float shown = ShownBrightness(brightness / s_Noon);
	const float gain = shown * s_Noon / std::max(brightness, 1e-12f);
	light.Gain = std::pow(gain, atmosphere.Adaptation);
	light.Dimming = light.Gain / gain;

	// --- what falls on the scene ---

	const vec3 all = atmosphere.Color * atmosphere.SunIntensity;
	// It goes within the last two degrees, not in the few minutes in which the disc sets.
	const auto last = [](float up) { return glm::smoothstep(-0.005f, 0.032f, up); };
	light.Sun = sunHere * all * (light.Gain * last(at.ToSun.y));
	light.Moon = moonHere * all * (light.Gain * last(at.ToMoon.y));
	light.FromSky = fromSky * all * light.Gain;
	const float sunStrength = Luminance(light.Sun), moonStrength = Luminance(light.Moon);
	const bool isSun = sunStrength >= moonStrength;
	light.ToLight = isSun ? at.ToSun : at.ToMoon;
	const float weaker = std::min(sunStrength, moonStrength), stronger = std::max(sunStrength, moonStrength);
	light.Light = (isSun ? light.Sun : light.Moon) * (stronger > 0 ? 1 - weaker / stronger : 0.0f);

	// --- for the card ---

	Shaders::SkyMoment& moment = light.Moment;
	const vec3 drawn = all * gain;
	moment.Air = m_Air.Mix();
	moment.ToSun = at.ToSun;
	moment.SunTurn = std::atan2(at.ToSun.x, at.ToSun.z);
	moment.SunLight = drawn;
	moment.ToMoon = at.ToMoon;
	moment.MoonLitFrom = at.MoonLitFrom;
	moment.MoonLight = moon * s_MoonInAir * drawn;
	// Near the horizon both look larger than they are, to the eye though not to a camera.
	const auto looks = [](float height) { return 1 + 0.7f * std::exp(-std::max(height, 0.0f) / 7); };
	moment.SunRadius = glm::radians(0.2666f) * atmosphere.SunSize * looks(at.SunHeight);
	moment.MoonRadius = glm::radians(0.2590f) * atmosphere.MoonSize * looks(at.MoonHeight);
	light.LightRadius = isSun ? moment.SunRadius : moment.MoonRadius;
	moment.Starlight = std::clamp(gain / 4.5e4f, 0.0f, 1.0f);
	moment.NightGlow = s_NightGlow * s_GlowInAir * drawn;
	moment.Shown = shown * atmosphere.SunIntensity / 4;
	const vec3 onGround = fromSky + sunHere * std::max(at.ToSun.y, 0.0f) + moonHere * std::max(at.ToMoon.y, 0.0f);
	moment.GroundLight = onGround * drawn * atmosphere.GroundColor / s_Pi;
	moment.Clouds = atmosphere.HighClouds;
	moment.CloudLight =
		(m_Air.Through(9, at.ToSun.y) + m_Air.Through(9, at.ToMoon.y) * moon * s_MoonInAir) * drawn / s_Pi;
	moment.SkyOnThings =
		Luminance(fromSky) / Luminance(sunInAir + moonInAir * s_MoonInAir + s_NightGlow * (s_GlowInAir * s_Pi));
	// Beside a sun that has just set the sky is a hundred times as bright as the ground: all white in a picture, though
	// the eye still sees its colours.
	moment.Brightest = 1.6f * moment.Shown;
	// Some fifty kilometres an hour, counted in heights of theirs. After a thousand their pattern begins again.
	moment.CloudDrift = static_cast<float>(std::fmod(DaysSince2000(atmosphere) * 24 * 6, 1000.0));
	moment.StarsX = at.StarsX;
	moment.Stars = atmosphere.Stars;
	moment.StarsY = at.StarsY;
	moment.MilkyWay = atmosphere.MilkyWay;
	moment.StarsZ = at.StarsZ;
	// Past white while it stands high, and dim enough low down to be looked at.
	moment.SunDisc = (3 + 25 * std::clamp(at.ToSun.y * 4, 0.0f, 1.0f)) * moment.Shown;

	Shaders::CloudSky& clouds = light.Clouds;
	clouds = CloudsOf(atmosphere);
	// Up there the sun still shines when it is gone from the ground.
	float top = 0;
	for (const Shaders::CloudLayer& layer : clouds.Layers)
		if (layer.Cover > 0)
			top = std::max(top, layer.Bottom + layer.Thickness);
	top = std::min(top * 0.001f, 20.0f);
	const vec3 sunThere = m_Air.Through(top, at.ToSun.y) * moment.SunLight,
			   moonThere = m_Air.Through(top, at.ToMoon.y) * moment.MoonLight;
	light.IsSunOnClouds = Luminance(sunThere) >= Luminance(moonThere);
	const vec3 toLight = light.IsSunOnClouds ? at.ToSun : at.ToMoon;
	clouds.ToLight = {toLight.x * clouds.Along.x + toLight.z * clouds.Along.y, toLight.y,
		clouds.Along.x * toLight.z - clouds.Along.y * toLight.x};
	clouds.Light = light.IsSunOnClouds ? moment.SunLight : moment.MoonLight;
	clouds.FromSky = (sunInAir + moonInAir * s_MoonInAir + s_NightGlow * (s_GlowInAir * s_Pi)) * drawn / s_Pi;
	const float open = (1 - 0.7f * clouds.Layers[0].Cover) * (1 - 0.7f * clouds.Layers[1].Cover);
	clouds.FromGround = moment.GroundLight * open;
	return m_Light;
}

void Blow(Shaders::CloudSky& clouds, double way)
{
	for (Shaders::CloudLayer& layer : clouds.Layers)
		if (layer.Cover > 0)
		{
			const auto within = [&](double value)
			{ return static_cast<float>(std::fmod(value, double(layer.Period))); };
			layer.Drift = within(way);
			layer.Risen = within(0.1 * way);
		}
}

} // namespace Engine
