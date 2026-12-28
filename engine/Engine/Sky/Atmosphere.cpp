#include "Engine/Sky/Atmosphere.h"

#include "Engine/World/World.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>

namespace Engine
{

static std::chrono::year_month_day DateOf(const Atmosphere& atmosphere)
{
	return std::chrono::year(atmosphere.Year) / atmosphere.Month / atmosphere.Day;
}

void Describe(EnumBuilder<CloudPattern>& type)
{
	type.Name("CloudPattern").Value("Scattered", CloudPattern::Scattered);
	type.Value("Rows", CloudPattern::Rows);
	type.Value("Waves", CloudPattern::Waves);
	type.Value("Cells", CloudPattern::Cells);
	type.Value("Lenses", CloudPattern::Lenses);
}

void Describe(StructBuilder<Atmosphere>& type)
{
	type.Name("Atmosphere")
		.Version(2)
		.Note("A sky for a place, a date and a time: sun, moon, stars, clouds and haze, and all of their light. "
			  "It replaces a DirectionalLight and a Sky. A scene only needs one");
	type.Upgrade(1,
		[](Json& fields) // In version 1 the phase said where the moon stands as well.
		{
			if (const Json* phase = fields.Find("MoonPhase"); phase && phase->IsNumber())
				fields.Set("MoonBehind", 360 * phase->AsReal());
		});
	type.Field("Time", &Atmosphere::Time,
		{.Note = "The time of day, by the sun at that place: at 12 it is near its highest point",
			.Unit = "hours",
			.Min = 0,
			.Max = 24});
	type.Field("Speed", &Atmosphere::Speed,
		{.Note = "How many minutes of the day pass in a second while the game is running. 0: the time stands still; "
				 "0.0167: real time",
			.Unit = "min/s",
			.Min = -1440,
			.Max = 1440});
	type.Field("Year", &Atmosphere::Year, {.Note = "The moon is accurate from 1900 to 2100", .Min = 1, .Max = 9999});
	type.Field("Month", &Atmosphere::Month, {.Min = 1, .Max = 12});
	type.Field("Day", &Atmosphere::Day, {.Note = "The day of the month", .Min = 1, .Max = 31});
	type.Field("Latitude", &Atmosphere::Latitude,
		{.Note = "The latitude of the place; negative: south of the equator. Together with the date it decides how "
				 "high the sun rises and how long the day is",
			.Unit = "degrees",
			.Min = -90,
			.Max = 90});
	type.Field("North", &Atmosphere::North,
		{.Note = "The direction of north, around the vertical axis, counterclockwise from above. 0: along -Z, so that "
				 "the sun rises toward +X",
			.Unit = "degrees"});

	type.Field("Air", &Atmosphere::Air,
		{.Note = "The density of clear air. More: a deeper blue and redder evenings", .Min = 0, .Max = 8});
	type.Field("Haze", &Atmosphere::Haze,
		{.Note = "Dust and droplets. More: a pale horizon, a glow around the sun, and less visibility. 0.1: the air of "
				 "high mountains; 1: a clear day with 60 km of visibility; 5: a hazy one, 16 km; 30: mist, 3 km. For "
				 "fog increase Distance too: 30 and a Distance of 20 leave 150 m",
			.Min = 0,
			.Max = 30});
	type.Field("HazeColor", &Atmosphere::HazeColor, {.Note = "Linear", .Min = 0, .Max = 1, .IsColor = true});
	type.Field("HazeGlow", &Atmosphere::HazeGlow,
		{.Note = "How concentrated the glow is around the sun. 0: the haze is equally bright in all directions",
			.Min = 0,
			.Max = 0.95});
	type.Field("Ozone", &Atmosphere::Ozone, {.Note = "Keeps the sky above blue after sunset", .Min = 0, .Max = 8});
	type.Field("Distance", &Atmosphere::Distance,
		{.Note = "A multiplier for the air between the camera and distant objects. More makes a small landscape look "
				 "large. The sky does not change",
			.Min = 0,
			.Max = 1000});
	type.Field("GroundColor", &Atmosphere::GroundColor,
		{.Note = "Linear. The color of the ground outside the scene: visible below the horizon, and in the light from "
				 "below",
			.Min = 0,
			.Max = 1,
			.IsColor = true});

	type.Field("SunIntensity", &Atmosphere::SunIntensity,
		{.Note = "The intensity of sunlight before it passes through the air. The sky, the moon and the night all "
				 "depend on it",
			.Unit = "lux",
			.Min = 0});
	type.Field("SunSize", &Atmosphere::SunSize, {.Note = "Relative to its real size", .Min = 0.1, .Max = 50});
	type.Field("MoonIntensity", &Atmosphere::MoonIntensity,
		{.Note = "The strength of moonlight, relative to its real strength in that phase", .Min = 0, .Max = 100});
	type.Field("MoonSize", &Atmosphere::MoonSize, {.Note = "Relative to its real size", .Min = 0.1, .Max = 50});
	type.Field("MoonFollowsDate", &Atmosphere::MoonFollowsDate,
		{.Note = "The moon has its real position and phase for that date. If not, MoonPhase and MoonBehind set them"});
	type.Field("MoonPhase", &Atmosphere::MoonPhase,
		{.Note = "The phase of the moon. 0: new moon, 0.12: a thin crescent, 0.25: first quarter, 0.5: full moon, "
				 "0.75: last quarter, 1: new moon again",
			.Min = 0,
			.Max = 1,
			.GoesWith = "MoonFollowsDate: false"});
	type.Field("MoonBehind", &Atmosphere::MoonBehind,
		{.Note = "The angle between the sun and the moon. 0: next to the sun, visible by day; 90: visible in the "
				 "evening; 180: opposite the sun, visible all night; 270: visible in the morning",
			.Unit = "degrees",
			.Min = 0,
			.Max = 360,
			.GoesWith = "MoonFollowsDate: false"});
	type.Field("Stars", &Atmosphere::Stars, {.Note = "The brightness of the stars. 0: none", .Min = 0, .Max = 20});
	type.Field(
		"MilkyWay", &Atmosphere::MilkyWay, {.Note = "The brightness of the Milky Way. 0: none", .Min = 0, .Max = 20});
	type.Field("HighClouds", &Atmosphere::HighClouds,
		{.Note = "Thin, high clouds: the share of the sky that they cover. They move with the time",
			.Min = 0,
			.Max = 1,
			.FormerName = "Clouds"});

	type.Field("CloudCover", &Atmosphere::CloudCover,
		{.Note = "Thick clouds: the share of the sky that they cover. They cast shadows. 0: none; 0.35: fair weather; "
				 "0.7: broken; 1: overcast",
			.Min = 0,
			.Max = 1});
	type.Field("CloudHeight", &Atmosphere::CloudHeight,
		{.Note = "The height of the bottom of thick clouds above the origin", .Unit = "m", .Min = 0, .Max = 12000});
	type.Field("CloudThickness", &Atmosphere::CloudThickness,
		{.Note = "The height of the highest thick clouds, from bottom to top. It also decides their kind. 500: a flat "
				 "layer; 1400: fair-weather clouds; 7000 and more: the towers of a storm",
			.Unit = "m",
			.Min = 100,
			.Max = 12000});
	type.Field("CloudDensity", &Atmosphere::CloudDensity,
		{.Note = "How much light thick clouds block. Less makes them thin and soft", .Min = 0, .Max = 4});
	type.Field("CloudSize", &Atmosphere::CloudSize,
		{.Note = "How wide thick clouds are and how far apart they stand, as a multiple of the usual size. Their "
				 "height stays the same",
			.Min = 0.25,
			.Max = 4});
	type.Field("CloudPattern", &Atmosphere::CloudPattern,
		{.Note =
				"How thick clouds are arranged. Rows: along the wind; Waves: across the wind; Cells: close together "
				"with thin gaps; Lenses: smooth ones, as over mountains, best with little CloudDetail. The towers of a "
				"storm ignore it"});
	type.Field("CloudDetail", &Atmosphere::CloudDetail,
		{.Note = "How far the bumps of thick clouds stand out. 0: smooth", .Min = 0, .Max = 3});
	type.Field("CloudDetailSize", &Atmosphere::CloudDetailSize,
		{.Note = "The size of these bumps, as a multiple of the usual one", .Min = 0.25, .Max = 4});
	type.Field("CloudAnvil", &Atmosphere::CloudAnvil,
		{.Note = "How far the tops of storm clouds spread out in the wind. 0: not at all. It needs a CloudThickness "
				 "above 2500",
			.Min = 0,
			.Max = 1});
	type.Field("MidCloudCover", &Atmosphere::MidCloudCover,
		{.Note = "A second layer of thick clouds, usually thin and in the middle of the sky: the share of the sky that "
				 "it covers. 0: none",
			.Min = 0,
			.Max = 1});
	type.Field("MidCloudHeight", &Atmosphere::MidCloudHeight,
		{.Note = "The height of its bottom above the origin", .Unit = "m", .Min = 0, .Max = 12000});
	type.Field("MidCloudThickness", &Atmosphere::MidCloudThickness,
		{.Note = "The height of its highest clouds, from bottom to top", .Unit = "m", .Min = 100, .Max = 2500});
	type.Field("MidCloudDensity", &Atmosphere::MidCloudDensity,
		{.Note = "How much light it blocks. 0.1: a veil that the sun shines through", .Min = 0, .Max = 4});
	type.Field("MidCloudSize", &Atmosphere::MidCloudSize,
		{.Note = "How wide its clouds are, as a multiple of the usual size, about 500 m", .Min = 0.25, .Max = 8});
	type.Field("MidCloudPattern", &Atmosphere::MidCloudPattern,
		{.Note = "How its clouds are arranged: the same choices as for CloudPattern"});
	type.Field("MidCloudDetail", &Atmosphere::MidCloudDetail,
		{.Note = "How far its bumps stand out. 0: smooth", .Min = 0, .Max = 3});
	type.Field("WindSpeed", &Atmosphere::WindSpeed,
		{.Note = "How fast thick clouds move. It does not depend on Speed", .Unit = "m/s", .Min = 0, .Max = 1000});
	type.Field("WindDirection", &Atmosphere::WindDirection,
		{.Note = "Where the wind blows to, around the vertical axis, counterclockwise from above. 0: along -Z",
			.Unit = "degrees"});
	type.Field("WindShear", &Atmosphere::WindShear,
		{.Note = "How far thick clouds lean in the wind: so many meters forward with each meter of height",
			.Min = 0,
			.Max = 2});

	type.Field("Color", &Atmosphere::Color,
		{.Note = "Linear. All light from the sky is multiplied by it", .Min = 0, .IsColor = true});
	type.Field("Adaptation", &Atmosphere::Adaptation,
		{.Note = "How far the eye has adapted to the light at this time. 1: a moonlit night is dim but visible, so "
				 "that PostProcessing does not need another Exposure for it, and lamps are brighter than the moon. 0: "
				 "the real brightness, less than a hundred thousandth of the day",
			.Min = 0,
			.Max = 1});
	type.Field("CastsShadows", &Atmosphere::CastsShadows, {.Note = "Shadows from the sun, or from the moon at night"});
	type.Field("ShadowSoftness", &Atmosphere::ShadowSoftness,
		{.Note = "The blur of a shadow's edge", .Unit = "m", .Min = 0, .Max = 1});
	type.Field("ShadowDistance", &Atmosphere::ShadowDistance,
		{.Note = "The maximum distance of shadows from the sky. Less makes the near ones sharper",
			.Unit = "m",
			.Min = 1,
			.Max = 10000});
	type.Field("LightShafts", &Atmosphere::LightShafts,
		{.Note = "How clearly the light of the sun and the moon is seen in the air: beams between shadows as far as "
				 "ShadowDistance, and the shadows of thick clouds in the haze. 0: off; about 1 in the open, 5 to 10 in "
				 "a room",
			.Min = 0,
			.Max = 10});
	type.Check(
		[](const Atmosphere& atmosphere) -> Result<void>
		{
			if (DateOf(atmosphere).ok())
				return {};
			const auto last = std::chrono::year(atmosphere.Year) / atmosphere.Month / std::chrono::last;
			return Error{std::format("Day must be from 1 to {} in month {} of {}", static_cast<unsigned>(last.day()),
				atmosphere.Month, atmosphere.Year)};
		});
}

void MoveClock(Atmosphere& atmosphere, double seconds)
{
	const double time = atmosphere.Time + atmosphere.Speed * seconds / 60, days = std::floor(time / 24);
	atmosphere.Time = std::clamp(time - days * 24, 0.0, 24.0);
	if (days == 0)
		return;
	const std::chrono::year_month_day date =
		std::chrono::sys_days(DateOf(atmosphere)) + std::chrono::days(static_cast<int>(days));
	const int year = static_cast<int>(date.year());
	if (year < 1 || year > 9999)
		return;
	atmosphere.Year = year;
	atmosphere.Month = static_cast<int>(static_cast<unsigned>(date.month()));
	atmosphere.Day = static_cast<int>(static_cast<unsigned>(date.day()));
}

void MoveClocks(World& world, double seconds)
{
	world.Each<Atmosphere>(
		[&](Entity, Atmosphere& atmosphere)
		{
			if (atmosphere.Speed != 0)
				MoveClock(atmosphere, seconds);
		});
}

} // namespace Engine
