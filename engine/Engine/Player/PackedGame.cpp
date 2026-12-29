#include "Engine/Player/PackedGame.h"

#include "Engine/Core/File.h"
#include "Engine/Core/Log.h"
#include "Engine/Core/Product.h"
#include "Engine/Game/EngineTypes.h"
#include "Engine/Platform/Folders.h"
#include "Engine/ShaderGraph/CompiledShader.h"
#include "Engine/ShaderGraph/ShaderGraph.h"
#include "Engine/World/Scene.h"
#include "Engine/World/WorldAssets.h"

#include <format>
#include <random>

namespace Engine
{

Json PackNotes::ToJson() const
{
	Json files = Json::MakeArray();
	for (const std::string& file : Files)
		files.Append(file);
	return Json::MakeObject(
		{{"engine", EngineVersion}, {"assets", Assets}, {"files", std::move(files)}, {"program", Program}});
}

Result<PackNotes> PackNotes::Read(const Json& notes, const std::string& file)
{
	const Json *const engine = notes.Find("engine"), *const assets = notes.Find("assets"),
					  *const files = notes.Find("files");
	if (!engine || !engine->IsString() || !assets || !assets->IsArray() || !files || !files->IsArray())
		return Error{"is not the pack of a game", file};
	PackNotes read{.EngineVersion = engine->AsString(), .Assets = *assets, .Files = {}, .Program = {}};
	for (const Json& one : files->AsArray())
		if (one.IsString())
			read.Files.push_back(one.AsString());
	if (const Json* const program = notes.Find("program"); program && program->IsString())
		read.Program = program->AsString();
	return read;
}

PackedGame::PackedGame()
	: m_Systems(MakeEngineSystems()),
	  m_Transports(MakeEngineTransports()),
	  m_Lobbies(MakeEngineLobbies()),
	  m_Prefabs(m_Components, m_Assets)
{
	AddEngineComponents(m_Components);
}

PackedGame::~PackedGame() = default;

Result<std::unique_ptr<PackedGame>> PackedGame::Open(
	const std::filesystem::path& folder, const std::filesystem::path& user)
{
	std::unique_ptr<PackedGame> game(new PackedGame);
	if (const Result<void> good = game->Read(folder, user); !good)
		return good.GetError();
	return game;
}

Result<void> PackedGame::Read(const std::filesystem::path& folder, const std::filesystem::path& user)
{
	const std::filesystem::path path = folder / s_GamePackName;
	Result<std::shared_ptr<const Pack>> pack = Pack::Open(path);
	if (!pack)
		return pack.GetError();
	m_Pack = pack.Take();
	const Result<PackNotes> notes = PackNotes::Read(m_Pack->Notes(), PathToUtf8(path));
	if (!notes)
		return notes.GetError();
	// Its scripts and shaders are compiled for one version only.
	if (notes->EngineVersion != ProductVersion)
		return Error{std::format("belongs to version {} of the engine, but this program is version {}",
						 notes->EngineVersion, ProductVersion),
			PathToUtf8(path)};
	Result<ProjectFile> project = ReadProjectFile(s_ProjectFileName, m_Pack.get());
	if (!project)
		return project.GetError();
	m_Settings = std::move(project->Settings);
	m_User = user.empty() ? UserFolder(m_Settings.Name) : user;

	// Before the assets: some are read by plugins, and scenes have their components.
	m_Plugins =
		std::make_unique<PluginLoader>(PluginTargets{m_Components, m_Systems, m_Functions, m_Actions, m_Transports,
										   m_Lobbies, m_Assets, [](const auto&) {}}, // There is no world yet.
			PluginFolders{.Places = {}, .User = m_User, .IsForPlayers = true});
	if (const std::vector<Error> problems = m_Plugins->Sync(std::filesystem::absolute(folder), m_Settings.Plugins);
		!problems.empty())
		return problems[0];
	for (const PluginUse& use : m_Settings.Plugins)
		if (const LoadedPlugin* const plugin = m_Plugins->Find(use.Id))
			if (const auto settings = plugin->Settings.find(SettingsScope::Project);
				settings != plugin->Settings.end() && !settings->second.Problem.empty())
				return Error{std::format("the settings of {} cannot be read: {}", use.Id, settings->second.Problem)};
	for (const Error& problem : m_Assets.OpenPack(m_Pack, notes->Assets))
		Log::Warning("Assets", "{}", problem.Describe());
	m_Assets.SetReplacements(m_Settings.Replacements);
	return {};
}

// All ways to others are there by name, so scripts do what they do without Steam: they tell the player.
static NetworkOptions WithoutOthers(NetworkOptions network)
{
	const Error why{"the game is only being tested, without other players"};
	for (TransportKind& kind : network.Kinds)
		kind.Open = [why](uint16_t) -> Result<std::unique_ptr<Transport>> { return why; };
	for (LobbyKind& kind : network.Lobbies)
		kind.Open = [why]() -> Result<std::unique_ptr<LobbyService>> { return why; };
	return network;
}

Result<void> PackedGame::Begin(uint64_t seed, bool hasPlayer, bool reachesOthers)
{
	m_Game.reset();
	Result<LoadedScene> scene =
		LoadSceneFile(PathFromUtf8(m_Settings.StartScene), m_Components, &m_Prefabs, m_Pack.get());
	if (!scene)
		return scene.GetError();
	for (const Error& problem : scene->Problems)
		Log::Warning("Scene", "{}", problem.Describe());
	const ScriptOptions options{.Seed = seed ? seed : uint64_t(std::random_device()()) + 1,
		.Scene = m_Settings.StartScene,
		.OpenScene = {},
		.Functions = m_Functions,
		.Saves = hasPlayer ? m_User / "Saves" : std::filesystem::path()};
	NetworkOptions network{.Kinds = m_Transports, .Lobbies = m_Lobbies, .Seed = options.Seed};
	ProjectSettings settings = m_Settings;
	settings.Input = WithActions(std::move(settings.Input), m_Actions);
	m_Game = std::make_unique<Simulation>(std::move(scene->Content), m_Assets, settings, m_Systems, options,
		hasPlayer ? m_User / "Input.json" : std::filesystem::path(),
		hasPlayer || reachesOthers ? std::move(network) : WithoutOthers(std::move(network)));
	// Who finds something odd can then see it again.
	Log::Info("Game", "Started {} with the seed {}", m_Settings.Name, options.Seed);
	return {};
}

std::vector<Error> PackedGame::Check()
{
	std::vector<Error> problems;
	for (const std::string& path : m_Pack->Paths())
	{
		if (!path.ends_with(".scene"))
			continue;
		const Result<LoadedScene> scene = LoadSceneFile(PathFromUtf8(path), m_Components, &m_Prefabs, m_Pack.get());
		if (!scene)
		{
			problems.push_back(scene.GetError());
			continue;
		}
		problems.insert(problems.end(), scene->Problems.begin(), scene->Problems.end());
		const std::vector<Error> missing = FindMissingAssets(*scene->Content, m_Assets, path);
		problems.insert(problems.end(), missing.begin(), missing.end());
	}
	for (const AssetEntry* const entry : m_Assets.All())
	{
		if (entry->Path.empty() || !entry->Provider.empty())
			continue;
		if (const Result<std::shared_ptr<const void>> data = m_Assets.Load(entry->Id, entry->Kind); !data)
			problems.push_back(data.GetError());
		if (entry->Kind == ShaderGraph::s_AssetKind)
			if (const Result<CompiledShader> kept =
					LoadCompiledShader(CompiledShaderPath(m_Assets.Folder(), entry->Id), m_Pack.get());
				!kept)
				problems.push_back({"is not compiled: " + kept.GetError().Message, entry->Path});
		if (!entry->Whole)
			m_Assets.CloseFiles();
	}
	return problems;
}

} // namespace Engine
