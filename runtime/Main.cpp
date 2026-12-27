// Plays the game that lies beside this program. docs/EXPORT.md says how it gets there.
#include "Engine/Core/Failures.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Id.h"
#include "Engine/Core/Log.h"
#include "Engine/Core/Product.h"
#include "Engine/Platform/Folders.h"
#include "Engine/Platform/Message.h"
#include "Engine/Platform/Process.h"
#include "Engine/Player/Player.h"
#include "Engine/Player/Recording.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <format>
#include <optional>
#include <thread>

namespace
{

using namespace Engine;

constexpr const char* s_Help =
	"Without an option it plays the game that lies beside it.\n"
	"\n"
	"  --check          opens everything the game has and says what is wrong with it\n"
	"  --replay <file>  plays what was recorded, unseen, unheard and as fast as it can, and says how it went\n"
	"  --with-others    with one of these two: the game reaches others as it does for a player. A recording is\n"
	"                   played as fast as the clock goes then\n"
	"  --hidden         plays without showing its window and without a sound, for --rounds pictures\n"
	"  --rounds <n>     how many those are; otherwise 60\n"
	"  --version        says which version of the engine this is\n";

struct Options
{
	enum class Mode
	{
		Play,
		Check,
		Replay,
		Hidden,
		Version,
		Help,
	};
	Mode What = Mode::Play;
	std::string File;
	int Rounds = 60;
	bool ReachesOthers = false;
	std::vector<std::string> Others; // What means nothing to the program itself.
};

Result<Options> ReadOptions(const std::vector<std::string>& arguments)
{
	Options options;
	for (size_t i = 0; i < arguments.size(); i++)
	{
		const std::string& argument = arguments[i];
		if (argument == "--check")
			options.What = Options::Mode::Check;
		else if (argument == "--hidden")
			options.What = Options::Mode::Hidden;
		else if (argument == "--version")
			options.What = Options::Mode::Version;
		else if (argument == "--help")
			options.What = Options::Mode::Help;
		else if (argument == "--replay" && i + 1 < arguments.size())
		{
			options.What = Options::Mode::Replay;
			options.File = arguments[++i];
		}
		else if (argument == "--rounds" && i + 1 < arguments.size())
			options.Rounds = std::atoi(arguments[++i].c_str());
		else if (argument == "--with-others")
			options.ReachesOthers = true;
		else if (argument.starts_with("--"))
			return Error{std::format("there is no option {}, or something is missing behind it", argument)};
		else // A file that was dropped onto it, or what a launcher adds. Steam says so where an invitation leads.
		{
			options.Others.push_back(argument);
			Log::Info("Game", "It was started with {}, which means nothing to the engine", argument);
		}
	}
	if (options.ReachesOthers && options.What != Options::Mode::Replay && options.What != Options::Mode::Hidden)
		return Error{"--with-others goes with --replay or --hidden"};
	return options;
}

// What a program that started this one wants to know, as one line.
void Print(const Json& answer)
{
	PrintAnswer(WriteJson(answer, JsonStyle::Compact));
}

// In place of what a player has, for whoever only tries the game: plugins find nothing there and may write. It is only
// made if one does.
class NobodysFolder
{
public:
	explicit NobodysFolder(const std::filesystem::path& among)
		: m_Path(among / (std::string(ProductFileName) + "-" + IdToText(RandomBits())))
	{
	}
	~NobodysFolder()
	{
		std::error_code ignored;
		std::filesystem::remove_all(m_Path, ignored);
	}
	NobodysFolder(const NobodysFolder&) = delete;
	NobodysFolder& operator=(const NobodysFolder&) = delete;
	const std::filesystem::path& Path() const { return m_Path; }

private:
	std::filesystem::path m_Path;
};

// What was written into the log. That keeps only the newest lines, so somebody has to listen while much is said.
struct Listener
{
	uint64_t Last = 0;
	Json Said = Json::MakeArray(), Problems = Json::MakeArray();

	void Listen()
	{
		for (const LogEntry& entry : Log::ReadAfter(Last))
		{
			Last = entry.Number;
			if (entry.Level != LogLevel::Debug)
				(entry.Level == LogLevel::Info ? Said : Problems).Append(entry.Source + ": " + entry.Message);
		}
	}
};

Result<void> CheckGame(PackedGame& game)
{
	Listener log;
	log.Listen();
	for (const Error& problem : game.Check())
		log.Problems.Append(problem.Describe());
	Print(Json::MakeObject({{"Problems", std::move(log.Problems)}}));
	return {};
}

// Lets a step take as long as it does for a player. What took longer is made up for only as far as in
// Simulation::Advance.
class StepClock
{
public:
	explicit StepClock(int stepsPerSecond)
		: m_Step(1.0 / stepsPerSecond)
	{
	}
	void Wait()
	{
		m_Next = std::max(m_Next + m_Step, Time(Clock::now()) - Seconds(0.25));
		std::this_thread::sleep_until(m_Next);
	}

private:
	using Clock = std::chrono::steady_clock;
	using Seconds = std::chrono::duration<double>;
	using Time = std::chrono::time_point<Clock, Seconds>;
	const Seconds m_Step;
	Time m_Next = Clock::now();
};

Result<void> ReplayGame(PackedGame& packed, const std::filesystem::path& file, const Options& options)
{
	const Result<Recording> recording = LoadRecording(file);
	if (!recording)
		return recording.GetError();
	Listener log{.Last = Log::LastNumber()};
	if (const Result<void> good = packed.Begin(recording->Seed, false, options.ReachesOthers); !good)
		return good;
	Simulation& game = packed.Game();
	if (options.ReachesOthers)
		game.Network().ConnectAtStart(options.Others);
	StepClock clock(packed.Settings().StepsPerSecond);
	std::unique_ptr<GraphicsDevice> card; // Only if there are pictures to take.
	std::unique_ptr<SceneRenderer> renderer;
	std::unique_ptr<GamePicture> picture;
	const uvec2 size(recording->Width, recording->Height);
	if (!recording->Pictures.empty())
	{
		Result<std::unique_ptr<GraphicsDevice>> opened = GraphicsDevice::Create({});
		if (!opened)
			return opened.GetError();
		card = opened.Take();
		Result<std::unique_ptr<SceneRenderer>> made = SceneRenderer::Create(*card, packed.Assets());
		if (!made)
			return made.GetError();
		renderer = made.Take();
		picture = std::make_unique<GamePicture>(*renderer);
	}
	const Result<void> played = Replay(game, *recording,
		[&](uint64_t step) -> Result<void>
		{
			packed.Poll();
			log.Listen();
			if (options.ReachesOthers)
				clock.Wait();
			for (const RecordedPicture& wanted : recording->Pictures)
			{
				if (wanted.Step != step)
					continue;
				const Result<Image> image = picture->Take(*card, game, size);
				if (!image)
					return image.GetError();
				if (const Result<void> good =
						WriteFile(file.parent_path() / PathFromUtf8(wanted.File), EncodePng(*image));
					!good)
					return good;
			}
			return {};
		});
	if (!played)
		return played;
	log.Listen();
	for (const RecordedPicture& wanted : recording->Pictures)
		if (wanted.Step > game.StepCount())
			log.Problems.Append(std::format("{} was not taken: the game ended itself at step {}, before step {}",
				wanted.File, game.StepCount(), wanted.Step));
	Print(Json::MakeObject({{"Steps", game.StepCount()}, {"HasEnded", game.WantsToQuit()},
		{"Scene", game.Scripts().Scene()}, {"StoppedScripts", game.Scripts().Counts().Stopped},
		{"Said", std::move(log.Said)}, {"Problems", std::move(log.Problems)}}));
	return {};
}

Result<void> PlayHidden(std::unique_ptr<PackedGame> packed, const Options& options)
{
	if (const Result<void> good = packed->Begin(1, false, options.ReachesOthers); !good)
		return good;
	if (options.ReachesOthers)
		packed->Game().Network().ConnectAtStart(options.Others);
	const Result<std::unique_ptr<Player>> player = Player::Open(std::move(packed), false);
	if (!player)
		return player.GetError();
	int count = 0;
	while (count < options.Rounds && (*player)->Round())
		count++;
	Listener log;
	log.Listen();
	Print(Json::MakeObject({{"Rounds", count}, {"Steps", (*player)->Game().StepCount()},
		{"GraphicsErrors", (*player)->Card().ErrorCount()}, {"Said", std::move(log.Said)},
		{"Problems", std::move(log.Problems)}}));
	return (*player)->Outcome();
}

Result<void> PlayGame(std::unique_ptr<PackedGame> packed, const std::vector<std::string>& arguments)
{
	if (const Result<void> good = packed->Begin(); !good)
		return good;
	packed->Game().Network().ConnectAtStart(arguments); // Before there is a graphics device.
	const Result<std::unique_ptr<Player>> player = Player::Open(std::move(packed), true);
	return player ? (*player)->Run() : player.GetError();
}

Result<void> Run(const Options& options, std::string& name)
{
	const bool hasPlayer = options.What == Options::Mode::Play;
	std::optional<NobodysFolder> nobodys; // Goes after the game does, with its plugins.
	if (!hasPlayer)
	{
		KeepOutputForAnswers();
		std::error_code code;
		const std::filesystem::path among = std::filesystem::temp_directory_path(code);
		if (code)
			return Error{"there is no folder for what is only needed for a moment. TEMP says where it is, and there is "
						 "none: " +
						 code.message()};
		nobodys.emplace(among);
	}
	Result<std::unique_ptr<PackedGame>> game =
		PackedGame::Open(ProgramFolder(), nobodys ? nobodys->Path() : std::filesystem::path());
	if (!game)
		return game.GetError();
	name = (*game)->Settings().Name;
	if (options.What == Options::Mode::Check)
		return CheckGame(**game);
	if (options.What == Options::Mode::Replay)
		return ReplayGame(**game, std::filesystem::absolute(PathFromUtf8(options.File)), options);
	if (options.What == Options::Mode::Hidden)
		return PlayHidden(game.Take(), options);
	if (const Result<void> good = Log::WriteTo((*game)->User() / "Log.txt"); !good)
		Log::Warning("Game", "{}", good.GetError().Describe()); // Nobody is kept from playing by that.
	return PlayGame(game.Take(), options.Others);
}

} // namespace

int main(int argc, char** argv)
{
	Engine::SendFailuresToStderr();
	const Result<Options> options = ReadOptions(ReadArguments(argc, argv));
	if (options && (options->What == Options::Mode::Version || options->What == Options::Mode::Help))
	{
		std::printf("%s runtime %s\n", ProductFileName, ProductVersion);
		if (options->What == Options::Mode::Help)
			std::printf("%s", s_Help);
		return 0;
	}
	std::string name = ProductName;
	Result<void> outcome;
	if (!options)
		outcome = options.GetError();
	else
		try
		{
			outcome = Run(*options, name);
		}
		catch (const std::exception& problem) // The graphics driver's library throws them when the card is gone.
		{
			outcome = Error{
				std::format("The graphics driver has stopped, or the memory was not enough. ({})", problem.what())};
		}
	if (outcome)
		return 0;
	Log::Error("Game", "{}", outcome.GetError().Describe());
	// A program that was started by another one never asks for somebody to click something away.
	if (options && options->What == Options::Mode::Play)
		TellInFront(name, std::format("{} cannot be played.\n\n{}", name, outcome.GetError().Describe()));
	return 1;
}
