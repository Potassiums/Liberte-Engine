#include "Engine/Audio/AudioComponents.h"

#include "Engine/Audio/Sound.h"

#include <algorithm>
#include <format>

namespace Engine
{

namespace
{

constexpr double LeastPitch = 0.05, MostPitch = 16;

} // namespace

void Describe(EnumBuilder<SoundFalloff>& type)
{
	type.Name("SoundFalloff");
	type.Value("Natural", SoundFalloff::Natural,
		"Realistic: half as loud at twice the distance, and silent at Far. Most of the volume is lost close to the "
		"source");
	type.Value("Linear", SoundFalloff::Linear, "Decreases evenly from Near to Far: stays loud for longer");
}

float FalloffAt(float distance, float near, float far, SoundFalloff falloff)
{
	if (!(distance > near)) // Also where it cannot be told.
		return 1;
	if (distance >= far)
		return 0;
	const float share = (distance - near) / (far - near);
	if (falloff == SoundFalloff::Linear)
		return 1 - share;
	// By its nature it would never end. It is led to 0 so late that the first half hardly shows it.
	const float rest = 1 - share * share * share * share;
	return near / distance * rest * rest;
}

void Describe(StructBuilder<SoundSource>& type)
{
	type.Name("SoundSource").Note("Plays a sound while the game is running, from the entity's position or everywhere");
	type.Field("Sound", &SoundSource::Sound, {.AssetKind = Sound::s_AssetKind});
	type.Field("IsPlaying", &SoundSource::IsPlaying,
		{.Note = "In a scene: it plays from the start of the game. In a game: turning it on plays the sound, turning "
				 "it off stops it, and when the sound is over it turns itself off"});
	type.Field("Loops", &SoundSource::Loops, {.Note = "Repeats without a gap"});
	type.Field("Volume", &SoundSource::Volume, {.Note = "1: the original volume. 0.5 is 6 dB quieter", .Min = 0});
	type.Field("Pitch", &SoundSource::Pitch,
		{.Note = "2: twice as fast and one octave higher. 0.5: half as fast and one octave lower",
			.Min = LeastPitch,
			.Max = MostPitch});
	type.Field("Group", &SoundSource::Group,
		{.Note = "One of the project's Audio.Groups, which control its volume. Empty: only the overall volume"});
	type.Field("IsInSpace", &SoundSource::IsInSpace,
		{.Note = "True: it comes from the entity's position and gets quieter with distance. False: it is the same "
				 "everywhere, for music, menus and games without positions"});
	type.Field("Near", &SoundSource::Near,
		{.Note = "Up to this distance it has its full volume. Only if it IsInSpace", .Unit = "m", .Min = 0.01});
	type.Field("Far", &SoundSource::Far,
		{.Note = "Beyond this distance it cannot be heard. Only if it IsInSpace", .Unit = "m", .Min = 0.01});
	type.Field("Falloff", &SoundSource::Falloff, {.Note = "How it gets quieter between Near and Far"});
	type.Field("FadeSeconds", &SoundSource::FadeSeconds,
		{.Note = "The duration of the fade when IsPlaying or the Sound is changed. 0: at once, without a click",
			.Unit = "s",
			.Min = 0});
	type.Field("Start", &SoundSource::Start,
		{.Note = "The start time in the sound, so that several torches do not crackle in sync", .Unit = "s", .Min = 0});
	type.Field("Priority", &SoundSource::Priority,
		{.Note = "If there are more sounds than the project's Audio.MaxSounds, those with a lower priority are "
				 "skipped first, then the quietest. Give music a higher one"});
	type.Check(
		[](const SoundSource& source) -> Result<void>
		{
			if (source.Far <= source.Near)
				return Error{std::format("Far ({} m) has to be larger than Near ({} m)", source.Far, source.Near)};
			return {};
		});
}

void Describe(StructBuilder<SoundListener>& type)
{
	type.Name("SoundListener")
		.Note("The game is heard from here, facing along -Z. Only one is needed: if there are several, the first in "
			  "the Outliner is used. Without one the game is heard from its camera");
}

void Describe(StructBuilder<SoundGroup>& type)
{
	type.Name("SoundGroup");
	type.Field("Name", &SoundGroup::Name, {.Note = "The name that SoundSource.Group uses", .IsRequired = true});
	type.Field("Volume", &SoundGroup::Volume,
		{.Note = "The volume at the start of the game. Everything in the group is multiplied by it", .Min = 0});
}

void Describe(StructBuilder<AudioSettings>& type)
{
	type.Name("AudioSettings");
	type.Field("Volume", &AudioSettings::Volume, {.Note = "The overall volume. Scripts call it \"Master\"", .Min = 0});
	type.Field("Groups", &AudioSettings::Groups,
		{.Note = "The groups for SoundSource.Group, so that players can turn down the music separately, for example"});
	type.Field("MaxSounds", &AudioSettings::MaxSounds,
		{.Note = "The maximum number of sounds at the same time. If there are more, those with the lowest priority and "
				 "then the quietest are silent until there is space; they continue silently",
			.Min = 1,
			.Max = 256,
			.FormerName = "MostSounds"});
	type.Check(
		[](const AudioSettings& settings) -> Result<void>
		{
			const std::vector<SoundGroup>& groups = settings.Groups;
			if (groups.size() > SoundGroup::Most)
				return Error{std::format("there can be at most {} Groups, not {}", SoundGroup::Most, groups.size())};
			for (auto at = groups.begin(); at != groups.end(); ++at)
			{
				if (at->Name.empty())
					return Error{std::format("Groups[{}] needs a Name", at - groups.begin())};
				if (at->Name == s_MasterGroup)
					return Error{std::format(
						"a group cannot be named \"{}\": that is the overall volume, set by Volume", s_MasterGroup)};
				if (std::ranges::find(groups.begin(), at, at->Name, &SoundGroup::Name) != at)
					return Error{std::format("two Groups have the name \"{}\"", at->Name)};
			}
			return {};
		});
}

} // namespace Engine
