#include "Editor/Commands/AtmosphereCommands.h"

#include "Editor/Session.h"
#include "Engine/Reflect/Value.h"
#include "Engine/Sky/Daylight.h"

#include <cmath>
#include <format>

namespace Engine::Editor
{

namespace
{

struct AtmosphereArguments
{
	EntityId Entity;
};
void Describe(StructBuilder<AtmosphereArguments>& type)
{
	type.Name("AtmosphereArguments");
	type.Field("Entity", &AtmosphereArguments::Entity, {.IsRequired = true});
}

struct SetSunArguments
{
	EntityId Entity;
	float Height = 0;
	bool IsAfternoon = true;
	bool TurnsNorth = false;
	float Turn = 0;
};
void Describe(StructBuilder<SetSunArguments>& type)
{
	type.Name("SetSunArguments");
	type.Field("Entity", &SetSunArguments::Entity, {.IsRequired = true});
	type.Field("Height", &SetSunArguments::Height,
		{.Note = "The height of its centre above the horizon. 60: high; 6: low and warm; 0: sunset; -5: dusk; -18: "
				 "night",
			.Unit = "degrees",
			.Min = -90,
			.Max = 90,
			.IsRequired = true});
	type.Field("IsAfternoon", &SetSunArguments::IsAfternoon,
		{.Note = "True: the sun is at this height in the evening. False: in the morning"});
	type.Field("TurnsNorth", &SetSunArguments::TurnsNorth,
		{.Note = "Also changes North, so that the sun is in the direction of Turn"});
	type.Field("Turn", &SetSunArguments::Turn,
		{.Note = "Only with TurnsNorth. The direction around the vertical axis, counter-clockwise from above. 0: along "
				 "-Z; 90: along -X",
			.Unit = "degrees"});
}

// ---------------------------------------------------------------------------------------------------------------------

Result<const Atmosphere*> AtmosphereOf(const World& world, Entity entity)
{
	if (const Atmosphere* atmosphere = world.TryGet<Atmosphere>(entity))
		return atmosphere;
	return Error{std::format("\"{}\" has no Atmosphere", world.NameOf(entity))};
}

// Null on a day on which the sun does not cross the horizon.
Json WhenItCrosses(const Atmosphere& atmosphere, bool isAfternoon)
{
	Atmosphere then = atmosphere;
	then.Time = TimeOfSun(atmosphere, 0, isAfternoon);
	return std::abs(HeavensOf(then).SunHeight) < 0.1f ? Json(then.Time) : Json();
}

Result<Json> ReadAtmosphere(const World& world, const AtmosphereArguments& arguments)
{
	const Entity entity = world.Find(arguments.Entity);
	if (entity == Entity::None)
		return Error{std::format("there is no entity with the id {}", arguments.Entity.ToText())};
	const Result<const Atmosphere*> found = AtmosphereOf(world, entity);
	if (!found)
		return found.GetError();
	const Atmosphere& atmosphere = **found;
	DaylightMaker maker;
	const Daylight& light = maker.Of(atmosphere);
	const Heavens& at = light.At;

	const bool isSun = light.ToLight == at.ToSun, isLit = light.Light != vec3(0);
	return Json::MakeObject({
		{"Time", atmosphere.Time},
		{"Sun",
			Json::MakeObject({{"Height", at.SunHeight}, {"Bearing", at.SunBearing}, {"Direction", ToJson(at.ToSun)}})},
		{"Moon",
			Json::MakeObject({{"Height", at.MoonHeight}, {"Bearing", at.MoonBearing}, {"Direction", ToJson(at.ToMoon)},
				{"Lit", at.MoonLit}, {"Phase", at.MoonPhase}, {"Behind", at.MoonBehind}})},
		{"Sunrise", WhenItCrosses(atmosphere, false)},
		{"Noon", TimeOfSun(atmosphere, 90, true)},
		{"Sunset", WhenItCrosses(atmosphere, true)},
		{"Light", Json::MakeObject({{"From", isLit ? Json(isSun ? "Sun" : "Moon") : Json()},
					  {"Color", ToJson(light.Light)}, {"FromSky", ToJson(light.FromSky)}})},
	});
}

Result<Json> SetSun(EditContext& edit, const SetSunArguments& arguments)
{
	const Result<Entity> entity = edit.Find(arguments.Entity);
	if (!entity)
		return entity.GetError();
	const Result<const Atmosphere*> found = AtmosphereOf(edit.Scene(), *entity);
	if (!found)
		return found.GetError();
	Atmosphere atmosphere = **found;
	const auto heightAt = [&](float wanted)
	{
		atmosphere.Time = TimeOfSun(atmosphere, wanted, arguments.IsAfternoon);
		return HeavensOf(atmosphere).SunHeight;
	};
	if (std::abs(heightAt(arguments.Height) - arguments.Height) > 0.1f)
	{
		const float lowest = heightAt(-90), highest = heightAt(90);
		return Error{std::format("the sun does not reach {} degrees at a latitude of {} on {:04}-{:02}-{:02}: it moves "
								 "between {:.1f} and {:.1f} degrees there. Change Latitude, Month or Day",
			arguments.Height, atmosphere.Latitude, atmosphere.Year, atmosphere.Month, atmosphere.Day, lowest, highest)};
	}
	Json values = Json::MakeObject({{"Time", atmosphere.Time}});
	if (arguments.TurnsNorth)
	{
		// Kept from -180 to 180: a sum of turns would read badly.
		const float north = HeavensOf(atmosphere).SunBearing + arguments.Turn;
		values.Set("North", north - 360 * std::floor(north / 360 + 0.5f));
	}
	if (const Result<void> set = edit.SetFields(*entity, "Atmosphere", values); !set)
		return set.GetError();
	return values;
}

} // namespace

void AddAtmosphereCommands(CommandRegistry& commands, Session& session)
{
	commands.AddQuery<AtmosphereArguments>(
		{"Atmosphere.Read", "Read atmosphere",
			"Returns where the sun and the moon are at the atmosphere's time, and the light they give. Height is in "
			"degrees above the horizon, Bearing in degrees clockwise from north, Direction points towards it in the "
			"world. Lit is the share of the moon that is lit. Sunrise, Noon and Sunset are hours of that day, or null "
			"if the sun does not rise or set. Light describes the light that casts shadows: From is Sun, Moon or null, "
			"Color is in lux, and FromSky is the light of the sky on level ground."},
		[&](const AtmosphereArguments& arguments) { return ReadAtmosphere(session.Shown(), arguments); });
	commands.AddEdit<SetSunArguments>(
		{"Atmosphere.SetSun", "Place sun",
			"Finds the Time at which the sun reaches this height on the atmosphere's date, as in {\"Height\": 4} for a "
			"low evening sun, sets it and returns it. The place and the date then decide the direction of the sun; "
			"TurnsNorth rotates the whole sky so that the sun is in the direction of Turn."},
		SetSun);
}

} // namespace Engine::Editor
