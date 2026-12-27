#include "Editor/Commands/SoundCommands.h"

#include "Editor/Audio/SoundCheck.h"
#include "Editor/Audio/SoundMaker.h"
#include "Editor/Commands/Answers.h"
#include "Editor/Session.h"
#include "Engine/Audio/AudioWorld.h"
#include "Engine/Core/File.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine::Editor
{

namespace
{

struct ListenArguments
{
	AssetId Sound;
	SoundDesk::How How;
};
void Describe(StructBuilder<ListenArguments>& type)
{
	type.Name("ListenArguments");
	type.Field("Sound", &ListenArguments::Sound, {.IsRequired = true, .AssetKind = Sound::s_AssetKind});
	type.Field("How", &ListenArguments::How);
}

struct GroupArguments
{
	std::string Group;
	float Volume = 1;
	float FadeSeconds = 0;
};
void Describe(StructBuilder<GroupArguments>& type)
{
	type.Name("GroupArguments");
	type.Field("Group", &GroupArguments::Group,
		{.Note = "One of the project's Audio.Groups, or Master for everything", .IsRequired = true});
	type.Field("Volume", &GroupArguments::Volume, {.Min = 0, .Max = 100, .IsRequired = true});
	type.Field("FadeSeconds", &GroupArguments::FadeSeconds,
		{.Note = "The duration of the change, in game time", .Unit = "s", .Min = 0});
}

struct LevelArguments
{
	float Seconds = 5;
	float Window = 0.5f;
};
void Describe(StructBuilder<LevelArguments>& type)
{
	type.Name("LevelArguments");
	type.Field("Seconds", &LevelArguments::Seconds,
		{.Note = "How much of the most recent sound to return", .Unit = "s", .Min = 0.05, .Max = 60});
	type.Field("Window", &LevelArguments::Window,
		{.Note = "The duration of each line. Short sounds are lost in long lines",
			.Unit = "s",
			.Min = 0.05,
			.Max = 60});
}

struct CreateArguments
{
	std::string Path;
	std::vector<Tone> Tones;
	bool Overwrite = false;
};
void Describe(StructBuilder<CreateArguments>& type)
{
	type.Name("CreateSoundArguments");
	type.Field("Path", &CreateArguments::Path,
		{.Note = "A file that ends in .wav, relative to the project's folder: Sounds/Coin.wav", .IsRequired = true});
	type.Field("Tones", &CreateArguments::Tones,
		{.Note = "They can start one after the other, or together: a tune with chords", .IsRequired = true});
	type.Field("Overwrite", &CreateArguments::Overwrite, {.Note = "True: a file at Path is replaced"});
}

struct CheckArguments
{
	float Seconds = 10;
	float Window = 0.5f;
	std::string Path;
	bool Overwrite = false;
};
void Describe(StructBuilder<CheckArguments>& type)
{
	type.Name("CheckArguments");
	type.Field("Seconds", &CheckArguments::Seconds,
		{.Note = "How much of the game is played, as fast as possible", .Unit = "s", .Min = 0.05, .Max = 300});
	type.Field("Window", &CheckArguments::Window,
		{.Note = "The duration of each line of the Levels", .Unit = "s", .Min = 0.05, .Max = 300});
	type.Field("Path", &CheckArguments::Path,
		{.Note = "Where to save the sound, for somebody who can listen to it: a file that ends in .wav, relative to "
				 "the project's folder. In that folder it becomes an asset. Empty: it is not saved"});
	type.Field("Overwrite", &CheckArguments::Overwrite, {.Note = "True: a file at Path is replaced"});
}

double Hundredths(float value)
{
	return std::round(static_cast<double>(value) * 100) / 100;
}

Json NameSound(const Session& session, AssetId sound)
{
	const AssetEntry* entry = session.Assets().Find(sound);
	return Json::MakeObject({{"Sound", sound.ToText()}, {"Name", entry ? Json(entry->Name) : Json()}});
}

Json ReadPlaying(const Session& session, const Simulation& game)
{
	Json list = Json::MakeArray();
	for (const PlayingSound& playing : game.Audio().Playing())
	{
		Json sound = NameSound(session, playing.Sound);
		const bool hasOwner = game.Content().IsAlive(playing.Owner);
		sound.Set("Entity", hasOwner ? Json(game.Content().IdOf(playing.Owner).ToText()) : Json());
		if (hasOwner)
			sound.Set("EntityName", game.Content().NameOf(playing.Owner));
		sound.Set("Group", playing.Group);
		sound.Set("Seconds", Hundredths(playing.Seconds));
		sound.Set("Length", Hundredths(playing.Length));
		sound.Set("Loops", playing.Loops);
		sound.Set("Volume", Decibels(playing.Volume));
		if (playing.At)
		{
			sound.Set("Position", ToJson(*playing.At));
			sound.Set("Distance", Hundredths(playing.Distance));
		}
		if (playing.IsEnding)
			sound.Set("IsEnding", true);
		if (!playing.IsHeard)
			sound.Set("Unheard", playing.IsLeftOut ? "TooMany" : "TooSoft");
		list.Append(std::move(sound));
	}
	return list;
}

Json ReadSounds(Session& session)
{
	Json out = Json::MakeObject();
	const Simulation* game = session.Game();
	if (game)
	{
		const AudioWorld& audio = game->Audio();
		out.Set("Playing", ReadPlaying(session, *game));
		Json groups = Json::MakeArray();
		const std::deque<LevelWindow>& levels = audio.Mixer()->Levels();
		const std::vector<SoundGroup> all = audio.Groups();
		for (size_t at = 0; at < all.size(); ++at)
		{
			const SoundLevel level = levels.empty() ? SoundLevel()
									 : at == 0      ? levels.back().All
													: levels.back().Groups[at - 1];
			groups.Append(Json::MakeObject({{"Name", all[at].Name}, {"Volume", Hundredths(all[at].Volume)},
				{"Level", Decibels(std::sqrt((level.Square.x + level.Square.y) / 2))}}));
		}
		out.Set("Groups", std::move(groups));
		const Ears& ears = audio.Listener();
		Json listener = Json::MakeObject({{"Entity", Json()}});
		if (game->Content().IsAlive(ears.At))
			listener = Json::MakeObject(
				{{"Entity", game->Content().IdOf(ears.At).ToText()}, {"Name", game->Content().NameOf(ears.At)}});
		listener.Set("Position", ToJson(ears.Position));
		listener.Set("Right", ToJson(ears.Right));
		listener.Set("IsFlat", ears.IsFlat);
		out.Set("Listener", std::move(listener));
		out.Set("MostSounds", audio.MostSounds());
	}
	else
		out.Set("Playing", Json());

	const std::optional<SoundDesk::Listening> single = session.Sounds().NowListening();
	Json listening;
	if (single)
	{
		listening = NameSound(session, single->Sound);
		listening.Set("Seconds", Hundredths(single->Seconds));
		listening.Set("Length", Hundredths(single->Length));
		listening.Set("Loops", single->Loops);
	}
	out.Set("Listening", std::move(listening));
	const Speakers::State speakers = session.Sounds().GetState();
	out.Set("Speakers", Json::MakeObject({{"MayPlay", session.Sounds().IsAllowed()}, {"IsPlaying", speakers.IsOpen},
							{"Device", TextOrNull(speakers.Device)}, {"Problem", TextOrNull(speakers.Problem)},
							{"MutesGames", session.UserPreferences().MutesGames}}));
	return out;
}

Result<void> CheckIsPlayed(const Session& session)
{
	if (session.Game())
		return {};
	return Error{"no game is running. Play.Start starts one, but Sound.Check does not need one"};
}

Result<Json> SetGroup(Session& session, const GroupArguments& arguments)
{
	if (const Result<void> good = CheckIsPlayed(session); !good)
		return good.GetError();
	AudioWorld& audio = session.Game()->Audio();
	std::string names;
	for (const SoundGroup& group : audio.Groups())
	{
		if (group.Name == arguments.Group)
		{
			audio.SetGroupVolume(arguments.Group, arguments.Volume, arguments.FadeSeconds);
			return Json::MakeObject();
		}
		names += (names.empty() ? "" : ", ") + group.Name;
	}
	return Error{std::format("there is no volume group \"{}\". The groups are {}", arguments.Group, names)};
}

Result<Json> ReadLevels(const Session& session, const LevelArguments& arguments)
{
	if (const Result<void> good = CheckIsPlayed(session); !good)
		return good.GetError();
	const AudioWorld& audio = session.Game()->Audio();
	const std::deque<LevelWindow>& levels = audio.Mixer()->Levels();
	std::vector<std::string> groups;
	for (const SoundGroup& group : audio.Groups())
		if (group.Name != s_MasterGroup)
			groups.push_back(group.Name);
	const uint64_t windows =
		static_cast<uint64_t>(std::lround(arguments.Seconds * AudioMixer::Rate / LevelWindow::Frames));
	const uint64_t end = levels.empty() ? 0 : levels.back().Number + 1;
	const uint64_t from = std::max(end > windows ? end - windows : 0, levels.empty() ? 0 : levels.front().Number);
	return Json::MakeObject({{"Seconds", static_cast<double>(end - from) * LevelWindow::Frames / AudioMixer::Rate},
		{"Levels", DescribeLevels(levels, from, static_cast<double>(arguments.Window), groups)}});
}

Result<Json> Check(Session& session, const CheckArguments& arguments)
{
	SoundCheck how{.Seconds = static_cast<double>(arguments.Seconds), .Window = static_cast<double>(arguments.Window)};
	if (!arguments.Path.empty())
	{
		Result<std::filesystem::path> path = session.FindFile(arguments.Path);
		if (!path)
			return path.GetError();
		if (path->extension() != ".wav")
			return Error{"the name of the sound file has to end in .wav", arguments.Path};
		std::error_code code;
		if (!arguments.Overwrite && std::filesystem::exists(*path, code))
			return Error{"already exists. Overwrite: true replaces it", session.NameFile(*path)};
		how.File = path.Take();
	}
	return CheckSound(session, how);
}

Result<Json> Create(Session& session, const CreateArguments& arguments)
{
	if (!session.Project())
		return Error{std::string(NoProjectIsOpen)};
	const Result<std::filesystem::path> path = session.Assets().PlaceOf(arguments.Path);
	if (!path)
		return path.GetError();
	if (path->extension() != ".wav")
		return Error{"the name of the sound file has to end in .wav", arguments.Path};
	std::error_code code;
	if (!arguments.Overwrite && std::filesystem::exists(*path, code))
		return Error{"already exists. Overwrite: true replaces it", session.NameFile(*path)};
	if (arguments.Tones.empty())
		return Error{"there are no Tones. A short example: [{\"Frequency\": 660, \"Seconds\": 0.1}]"};
	for (const Tone& tone : arguments.Tones)
		if (tone.Start + tone.Seconds > MostSecondsOfTones)
			return Error{std::format("a tone ends after {:g} s, but a sound made of tones can be at most {:g} s long",
				tone.Start + tone.Seconds, MostSecondsOfTones)};
	std::vector<float> samples = MakeSound(arguments.Tones);
	float loudest = 0;
	for (const float sample : samples)
		loudest = std::max(loudest, std::abs(sample));
	if (loudest > 1) // Cut off it would crackle.
		for (float& sample : samples)
			sample /= loudest;
	if (const Result<void> good = WriteWav(*path, samples, 1); !good)
		return good.GetError();
	session.Assets().Refresh();
	const AssetEntry* const entry = session.Assets().FindFile(session.NameFile(*path));
	if (!entry)
		return Error{"was written, but is not a valid asset", session.NameFile(*path)};
	Json out = Json::MakeObject({{"Asset", entry->Id.ToText()}, {"Path", entry->Path},
		{"Seconds", std::round(double(samples.size()) / AudioMixer::Rate * 1000) / 1000},
		{"Loudest", std::round(std::min(loudest, 1.0f) * 1000) / 1000}});
	if (loudest > 1)
		out.Set("Warning", std::format("The tones together were {:.2f} times too loud, so all of them were made "
									   "quieter. Lower Volumes avoid this",
							   loudest));
	return out;
}

} // namespace

void Describe(StructBuilder<SoundDesk::How>& type)
{
	type.Name("Listening");
	type.Field("Volume", &SoundDesk::How::Volume, {.Min = 0, .Max = 4});
	type.Field("Pitch", &SoundDesk::How::Pitch, {.Note = "As in a SoundSource", .Min = 0.05, .Max = 16});
	type.Field("Loops", &SoundDesk::How::Loops);
	type.Field("Start", &SoundDesk::How::Start,
		{.Note = "The position in the sound at which it starts", .Unit = "s", .Min = 0});
}

Json DescribeSound(const Sound& sound)
{
	Json out = Json::MakeObject({{"Seconds", std::round(sound.Seconds() * 1000) / 1000}, {"Rate", sound.Rate},
		{"Channels", sound.Channels}, {"IsStreamed", sound.IsStreamed()}});
	if (sound.IsStreamed())
		return out;
	float peak = 0;
	double square = 0;
	for (const float sample : sound.Samples)
	{
		peak = std::max(peak, std::abs(sample));
		square += static_cast<double>(sample) * static_cast<double>(sample);
	}
	out.Set("Peak", Decibels(peak));
	out.Set("Loudness", Decibels(static_cast<float>(std::sqrt(square / static_cast<double>(sound.Samples.size())))));
	return out;
}

void AddSoundCommands(CommandRegistry& commands, Session& session)
{
	commands.AddAction<CreateArguments>(
		{"Sound.Create", "New sound",
			"Creates a sound from tones and writes it to the project as an asset: a beep, a jump, a crash, a short "
			"tune. A jump is a tone that glides up, an explosion is Noise that glides down with a long Release, a coin "
			"is two short tones after each other. The volumes of simultaneous tones add up, and more than 1 is too "
			"loud. Returns the Asset, for a SoundSource or for Sound.Play in a script."},
		[&](const CreateArguments& arguments) { return Create(session, arguments); });
	commands.AddAction<ListenArguments>(
		{"Sound.Play", "Listen",
			"Plays a single sound file for the user at the computer. It replaces the previous one. An editor without a "
			"visible window refuses this unless it was started with --sound."},
		[&](const ListenArguments& arguments)
		{ return EmptyOr(session.Sounds().Listen(arguments.Sound, arguments.How)); });
	commands.AddAction<NoArguments>(
		{"Sound.Stop", "Stop sound preview", "Stops the sound that Sound.Play has started."},
		[&](const NoArguments&)
		{
			session.Sounds().StopListening();
			return Json::MakeObject();
		});
	commands.AddQuery<NoArguments>(
		{"Sound.Read", "Read sounds",
			"Returns all sounds of the running game, including those that cannot be heard at the moment (Unheard gives "
			"the reason: TooSoft, usually because it is too far away, or TooMany), the volume of each group, the "
			"position of the listener, and the sound that Sound.Play is playing. Volume is the loudness of a sound "
			"after fade, group and distance; Level is the actual output. Both are in decibels: 0 is full volume, -6 "
			"half, -100 silence."},
		[&](const NoArguments&) { return Result<Json>(ReadSounds(session)); });
	commands.AddAction<GroupArguments>(
		{"Sound.SetGroup", "Set group volume",
			"Changes the volume of a group in the running game, as the game's own code can. The next game starts with "
			"the project's Audio settings again, which Project.Set changes."},
		[&](const GroupArguments& arguments) { return SetGroup(session, arguments); });
	commands.AddQuery<LevelArguments>(
		{"Sound.Levels", "Levels",
			"Returns the loudness of the last seconds of the running game, line by line, the most recent last. In "
			"decibels: 0 is the maximum, -100 silence. Left, Right and Groups are RMS values, which are close to the "
			"perceived loudness. TurnedDown is included when the mix was too loud, and is the amount by which it was "
			"turned down."},
		[&](const LevelArguments& arguments) { return ReadLevels(session, arguments); });
	commands.AddAction<CheckArguments>(
		{"Sound.Check", "Check scene sound",
			"Analyzes what the open scene sounds like when it is played, without playing it aloud: it runs a copy of "
			"the scene from the start, without any player input, and measures the output. Levels is as in "
			"Sound.Levels, by game time. Sounds lists everything that was played: when it Begins and Ends (null: not "
			"in this time), its highest Volume in decibels (-100: never heard) and its smallest distance. Warnings "
			"lists probable mistakes. The Peak of music should stay well below 0 to leave headroom for other sounds."},
		[&](const CheckArguments& arguments) { return Check(session, arguments); });
}

} // namespace Engine::Editor
