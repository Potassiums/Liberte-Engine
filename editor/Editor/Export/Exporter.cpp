#include "Editor/Export/Exporter.h"

#include "Editor/Export/ProgramResources.h"
#include "Editor/Session.h"
#include "Editor/Textures/TextureUses.h"
#include "Engine/Assets/Pack.h"
#include "Engine/Assets/Texture.h"
#include "Engine/Audio/Sound.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Hash.h"
#include "Engine/Core/Id.h"
#include "Engine/Core/Product.h"
#include "Engine/Core/Text.h"
#include "Engine/Platform/Folders.h"
#include "Engine/Platform/Process.h"
#include "Engine/Player/PackedGame.h"
#include "Engine/PluginApi/PluginStamp.h"
#include "Engine/Script/Script.h"
#include "Engine/ShaderGraph/CompiledShader.h"
#include "Engine/ShaderGraph/ShaderGraph.h"
#include "Engine/World/PrefabAsset.h"
#include "Engine/World/PrefabBook.h"
#include "Engine/World/Scene.h"
#include "Engine/World/WorldAssets.h"

#include <algorithm>
#include <chrono>
#include <format>
#include <map>
#include <set>
#include <thread>

namespace Engine::Editor
{

namespace
{

constexpr const char* s_PlayerFolder = "Player"; // Beside the editor: all that goes along with every game.
constexpr const char* s_PlayerProgram = "runtime";
constexpr const char* s_PlatformWord = "<platform>"; // In PluginManifest::GameFiles.
constexpr double s_MostSecondsOfCheck = 600;
#ifdef _WIN32
constexpr const char* s_ProgramEnding = ".exe";
#else
constexpr const char* s_ProgramEnding = "";
#endif

// Whatever looks through new files for viruses, or shows them, holds them for a moment.
template <class Work>
std::error_code TryAgain(Work&& work)
{
	std::error_code code;
	for (int i = 0; i < 20; i++)
	{
		work(code);
		if (!code)
			break;
		std::this_thread::sleep_for(std::chrono::milliseconds(100));
	}
	return code;
}

std::error_code Rename(const std::filesystem::path& from, const std::filesystem::path& to)
{
	return TryAgain([&](std::error_code& code) { std::filesystem::rename(from, to, code); });
}

std::error_code RemoveAll(const std::filesystem::path& path)
{
	return TryAgain([&](std::error_code& code) { std::filesystem::remove_all(path, code); });
}

std::string HashOf(const std::filesystem::path& file) // Empty: it cannot be read.
{
	const Result<std::vector<std::byte>> bytes = ReadFile(file);
	return bytes ? IdToText(HashBytes(*bytes)) : std::string();
}

// A folder beside another one that goes away again unless it was put somewhere.
class FolderBeside
{
public:
	explicit FolderBeside(std::filesystem::path of)
		: m_Path(std::move(of))
	{
		m_Path += "." + IdToText(RandomBits());
	}
	~FolderBeside()
	{
		if (!m_IsKept)
			RemoveAll(m_Path);
	}
	FolderBeside(const FolderBeside&) = delete;
	FolderBeside& operator=(const FolderBeside&) = delete;

	const std::filesystem::path& Path() const { return m_Path; }
	void Keep() { m_IsKept = true; }

private:
	std::filesystem::path m_Path;
	bool m_IsKept = false;
};

// Null: no game was exported there.
std::optional<PackNotes> NotesIn(const std::filesystem::path& folder)
{
	const Result<std::shared_ptr<const Pack>> pack = Pack::Open(folder / s_GamePackName);
	if (!pack)
		return {};
	Result<PackNotes> notes = PackNotes::Read((*pack)->Notes(), s_GamePackName);
	return notes ? std::optional(notes.Take()) : std::nullopt;
}

// Or are the same. Both without links.
bool Holds(const std::filesystem::path& folder, const std::filesystem::path& path)
{
	const std::filesystem::path within = path.lexically_relative(folder);
	return !within.empty() && *within.begin() != "..";
}

class Exporter
{
public:
	Exporter(Session& session, const std::filesystem::path& target)
		: m_Session(session),
		  m_Project(session.ProjectFolder()),
		  m_Target(target),
		  m_Beside(target)
	{
	}

	Result<ExportedGame> Run()
	{
		m_Settings = *m_Session.Project();
		FindScenesToTake();
		FindAssetsToTake();
		FindPluginsToTake();
		if (!m_Reasons.empty())
			return WhyNot();
		for (const auto step : {&Exporter::CopyPlayer, &Exporter::CopyPlugins, &Exporter::WritePack, &Exporter::Check,
				 &Exporter::PutInPlace})
			if (const Result<void> good = (this->*step)(); !good)
				return good.GetError();
		m_Game.Folder = m_Target;
		m_Game.Program = m_Target / m_Program;
		m_Game.Files = m_Files.size();
		return std::move(m_Game);
	}

private:
	// --- what belongs to the game ---

	void FindScenesToTake()
	{
		std::string& start = m_Settings.StartScene;
		const std::vector<std::string> scenes = FindScenes(m_Project);
		const auto found = std::ranges::find(scenes, Pack::KeyOf(PathFromUtf8(start)),
			[](const std::string& scene) { return Pack::KeyOf(PathFromUtf8(scene)); });
		if (start.empty())
			m_Reasons.push_back(
				{"the project has no start scene. Project.Set sets one: {\"StartScene\": \"Scenes/Main.scene\"}"});
		else if (found == scenes.end())
			m_Reasons.push_back({"is the start scene, but the project has no such scene", start});
		else
			start = *found; // As scripts are told it in the editor, in whatever letters it was written there.
		for (const std::string& scene : scenes)
		{
			m_Contents.emplace(scene, PackHow::Smallest);
			const Result<LoadedScene> loaded =
				LoadSceneFile(m_Project / PathFromUtf8(scene), m_Session.Scene().Registry(), &m_Session.Prefabs());
			if (loaded)
				NoteUses(*loaded->Content);
			else
				m_Reasons.push_back(loaded.GetError());
		}
	}

	void FindAssetsToTake()
	{
		AssetDatabase& assets = m_Session.Assets();
		const std::vector<Error> problems = assets.Refresh();
		m_Reasons.insert(m_Reasons.end(), assets.LeftOut().begin(), assets.LeftOut().end());
		// Whatever nothing here can read would be missed only when a script asks for it.
		for (const Error& problem : problems)
			if (std::ranges::none_of(assets.LeftOut(),
					[&](const Error& one) { return one.File == problem.File && one.Message == problem.Message; }))
				m_Game.Problems.push_back(problem);
		ShaderMaker& shaders = m_Session.Shaders();
		shaders.Finish();
		for (const AssetEntry* const entry : assets.All())
		{
			// A plugin brings along what it provides, but nobody could compile its shaders there.
			if (!entry->Provider.empty() && entry->Kind == ShaderGraph::s_AssetKind)
				TakeShader(*entry, shaders.Of(entry->Id));
			if (!entry->Provider.empty() && entry->ReplacedBy)
				m_Assets.Append(assets.NotesOf(entry->Id));
			if (entry->Whole || entry->Path.empty() || !entry->Provider.empty())
				continue;
			if (!entry->Problem.empty())
			{
				m_Reasons.push_back({entry->Problem, entry->Path});
				continue;
			}
			if (const std::optional<AssetDatabase::Origin> origin = assets.OriginOf(entry->Id))
				m_Copied[origin->Provider].insert(entry->Id);
			m_Assets.Append(assets.NotesOf(entry->Id));
			if (entry->Kind == Script::s_AssetKind)
			{
				Compile(*entry);
				continue;
			}
			// What a plugin reads it may want to read little by little, as sounds are.
			const AssetImporter* const importer = assets.ImporterFor(PathFromUtf8(entry->Path));
			const bool isOurs = importer && importer->Owner.empty();
			const PackHow how = isOurs && entry->Kind != Sound::s_AssetKind ? PackHow::Smallest : PackHow::AsItIs;
			const std::vector<std::string> files = assets.FilesOf(entry->Id);
			for (const std::string& file : files)
				// A model may name a picture that is not there. It is a model all the same, and Check says what it
				// misses.
				if (std::error_code code;
					&file == &files[0] || std::filesystem::exists(m_Project / PathFromUtf8(file), code))
					m_Contents.emplace(file, how);
			if (entry->Kind == ShaderGraph::s_AssetKind)
				TakeShader(*entry, shaders.Of(entry->Id));
			if (entry->Kind == Prefab::s_AssetKind)
				if (const auto content = m_Session.Prefabs().Get(entry->Id))
					NoteUses(*(*content)->Entities);
			if (assets.EditableTypeOf(entry->Id))
				if (const Result<AnyValue> values = assets.ReadValues(entry->Id))
					static_cast<void>(CheckAssets(
						values->GetType(), values->Data(),
						[&](AssetId id, const std::string&) -> Result<void>
						{
							NoteUse(id);
							return {};
						},
						entry->Path));
		}
#ifdef _WIN32
		const auto uses = TextureUses(assets, m_Sprites);
		TextureMaker& textures = m_Session.Textures();
		for (TextureCopy copy : uses)
			textures.Find(copy);
		textures.Finish();
		for (TextureCopy copy : uses)
		{
			const auto report = textures.Of(copy);
			if (report.Is == CompressedTextures::State::Ready)
				m_Contents.emplace(PathToUtf8(TexturePath({}, copy)), PackHow::Smallest);
			else if (report.Is == CompressedTextures::State::Failed)
				m_Game.Problems.push_back({report.Note, assets.Find(copy.Id)->Path});
		}
#endif
		assets.CloseFiles();
	}

	void Compile(const AssetEntry& script)
	{
		const Result<std::shared_ptr<const Script>> loaded = m_Session.Assets().Load<Script>(script.Id);
		if (!loaded)
		{
			m_Reasons.push_back(loaded.GetError());
			return;
		}
		Result<std::string> code = CompileScript((*loaded)->Text, script.Path);
		if (code)
			m_Compiled.emplace(script.Path, code.Take());
		else
			m_Reasons.push_back(code.GetError());
	}

	void TakeShader(const AssetEntry& shader, const ShaderMaker::Report& report)
	{
		if (report.Is == CompiledShaders::State::Ready)
			m_Contents.emplace(PathToUtf8(CompiledShaderPath({}, shader.Id)), PackHow::Smallest);
		else if (report.Problems.empty())
			m_Reasons.push_back({"could not be compiled", shader.Path});
		else
			m_Reasons.push_back({report.Problems[0].Message, shader.Path});
	}

	void NoteUses(const World& world)
	{
		EachAssetIn(world,
			[&](AssetId id, const std::string& kind, Entity, const ComponentType&)
			{
				NoteUse(id);
				if (kind == Texture::s_AssetKind)
					m_Sprites.insert(id);
			});
	}
	void NoteUse(AssetId id)
	{
		const AssetDatabase& assets = m_Session.Assets();
		const AssetEntry* entry = assets.Find(id);
		if (entry && entry->ReplacedBy)
			entry = assets.Find(entry->ReplacedBy);
		if (entry && !entry->Provider.empty() && !assets.MayExport(entry->Id))
			m_Borrowed[entry->Provider].insert(entry->Id);
	}

	void FindPluginsToTake()
	{
		m_Session.Plugins().Look(m_Project);
		const std::vector<PluginStatus> all = m_Session.Plugins().List();
		const auto isTaken = [&](const PluginUse& use)
		{
			const auto found = std::ranges::find(all, use.Id, &PluginStatus::Id);
			if (found == all.end() || found->Manifest.Id.empty())
			{
				m_Reasons.push_back({std::format("the plugin {} is used but was not found", use.Id)});
				return true;
			}
			if (!found->Problem.empty())
				m_Reasons.push_back({std::format("the plugin {} does not work: {}", use.Id, found->Problem)});
			if (found->Manifest.Runtime.empty())
				return false; // All it has is for the editor.
			TakePlugin(*found);
			return true;
		};
		std::erase_if(m_Settings.Plugins, [&](const PluginUse& use) { return !isTaken(use); });
	}

	void TakePlugin(const PluginStatus& plugin)
	{
		const std::filesystem::path target = std::filesystem::path(s_PluginsFolder) / PathFromUtf8(plugin.Id);
		std::error_code none;
		// As FindInside gives what is in it: one place can be written in many ways.
		const std::filesystem::path folder = std::filesystem::weakly_canonical(plugin.Folder, none);
		const PluginManifest& manifest = plugin.Manifest;
		// In the letters that they have on the disk, whatever those in the manifest are.
		const auto moduleOf = [&](const std::string& name)
		{ return std::filesystem::weakly_canonical(PluginModule::FileOf(folder, name), none); };
		const std::filesystem::path forGames = moduleOf(manifest.Runtime);
		const std::filesystem::path ofEditor =
			manifest.Editor.empty() ? std::filesystem::path() : moduleOf(manifest.Editor);
		const auto take = [&](const std::filesystem::path& file)
		{
			// Beside its part for games lies the one for the editor, which no game may have, and what a compiler left.
			const std::filesystem::path ending = file.extension();
			if ((file == ofEditor && file != forGames) || ending == ".pdb" || ending == ".ilk" || ending == ".lib" ||
				ending == ".exp")
				return;
			if (std::error_code code; !std::filesystem::is_regular_file(file, code))
				m_Reasons.push_back(
					{std::format("the plugin {} needs this file, but it is not there", plugin.Id), PathToUtf8(file)});
			else
				m_PluginFiles.emplace(target / file.lexically_relative(folder), file);
		};
		take(folder / s_ManifestFileName);
		take(forGames);
		for (std::string name : manifest.GameFiles)
		{
			if (const size_t at = name.find(s_PlatformWord); at != std::string::npos)
				name.replace(at, std::string_view(s_PlatformWord).size(), s_PluginPlatform);
			const Result<std::filesystem::path> path = FindInside(folder, PathFromUtf8(name));
			if (!path)
			{
				m_Reasons.push_back(path.GetError());
				continue;
			}
			std::error_code code;
			if (!std::filesystem::is_directory(*path, code))
				take(*path);
			else
				for (const auto& inside : std::filesystem::recursive_directory_iterator(*path, code))
					if (inside.is_regular_file(code))
						take(inside.path());
		}
	}

	// All at once, so that nobody has to try again for each of them.
	Error WhyNot() const
	{
		constexpr size_t most = 20;
		if (m_Reasons.size() == 1)
			return m_Reasons[0];
		std::string text = std::format("{} problems prevent the game from being exported:", m_Reasons.size());
		for (size_t i = 0; i < std::min(m_Reasons.size(), most); i++)
			text += "\n" + m_Reasons[i].Describe();
		if (m_Reasons.size() > most)
			text += std::format("\nand {} more", m_Reasons.size() - most);
		return {text};
	}

	// --- writing it ---

	Result<void> Copy(const std::filesystem::path& from, const std::filesystem::path& to)
	{
		const std::filesystem::path whole = m_Beside.Path() / to;
		std::error_code code;
		std::filesystem::create_directories(whole.parent_path(), code);
		if (!code)
			std::filesystem::copy_file(from, whole, code);
		if (code)
			return Error{"cannot be copied: " + code.message(), PathToUtf8(from)};
		m_Files.insert(PathToUtf8(to));
		return {};
	}

	Result<void> CopyPlayer()
	{
		const std::filesystem::path player = ProgramFolder() / s_PlayerFolder;
		const std::string original = std::string(s_PlayerProgram) + s_ProgramEnding;
		std::error_code code;
		if (!std::filesystem::is_regular_file(player / original, code))
			return Error{
				std::format("the editor's folder {} is missing. Every game needs the files in it", s_PlayerFolder),
				PathToUtf8(player / original)};
		m_Program = PathFromUtf8(FileNameFrom(m_Settings.Name, "Game") + s_ProgramEnding);
		for (const auto& file : std::filesystem::directory_iterator(player, code))
		{
			const std::filesystem::path name = file.path().filename(), ending = name.extension();
			if (ending == ".pdb" || ending == ".ilk" || !file.is_regular_file(code)) // For whoever debugs it.
				continue;
			if (const Result<void> good = Copy(file.path(), name == original ? m_Program : name); !good)
				return good;
		}
		std::shared_ptr<const Texture> icon;
		if (m_Settings.Window.Icon)
		{
			Result<std::shared_ptr<const Texture>> loaded = m_Session.Assets().Load<Texture>(m_Settings.Window.Icon);
			if (!loaded)
				m_Game.Problems.push_back(loaded.GetError());
			else if ((*loaded)->IsHdr())
				m_Game.Problems.push_back({"Window.Icon is an HDR image, which cannot be used as an icon"});
			else
				icon = loaded.Take();
		}
		return DressProgram(m_Beside.Path() / m_Program, m_Settings.Name, icon ? &icon->Picture : nullptr);
	}

	Result<void> CopyPlugins()
	{
		for (const auto& [to, from] : m_PluginFiles)
			if (const Result<void> good = Copy(from, to); !good)
				return good;
		return {};
	}

	Result<void> WritePack()
	{
		Result<std::unique_ptr<PackWriter>> begun = PackWriter::Begin(m_Beside.Path() / s_GamePackName);
		if (!begun)
			return begun.GetError();
		PackWriter& pack = **begun;
		const std::string project = WriteJson(MakeProjectFile(m_Settings), JsonStyle::Compact);
		if (const Result<uint64_t> good = pack.Add(s_ProjectFileName, std::as_bytes(std::span(project))); !good)
			return good.GetError();
		for (const auto& [path, code] : m_Compiled)
			if (const Result<uint64_t> good = pack.Add(path, std::as_bytes(std::span(code))); !good)
				return good.GetError();
		for (const auto& [path, how] : m_Contents)
		{
			if (pack.Has(PathFromUtf8(path))) // A model may write the name of its picture in other letters.
				continue;
			const Result<std::vector<std::byte>> bytes = ReadFile(m_Project / PathFromUtf8(path));
			if (!bytes)
				return bytes.GetError();
			if (const Result<uint64_t> good = pack.Add(path, *bytes, how); !good)
				return good.GetError();
		}
		m_Files.insert(s_GamePackName);
		return pack.Finish(PackNotes{.EngineVersion = ProductVersion,
			.Assets = m_Assets,
			.Files = {m_Files.begin(), m_Files.end()},
			.Program = HashOf(m_Beside.Path() / m_Program)}
				.ToJson());
	}

	// The game itself opens all it has once, which shows whether it can be played at all.
	Result<void> Check()
	{
		const Result<ProgramEnd> end = RunToEnd(m_Beside.Path() / m_Program, {"--check"}, s_MostSecondsOfCheck);
		if (!end)
			return Error{"the exported game could not be started for a check: " + end.GetError().Message};
		const Result<Json> answer = ReadJson(end->Output);
		const Json* const problems = answer ? answer->Find("Problems") : nullptr;
		if (end->Code != 0 || !problems || !problems->IsArray())
			return Error{std::format("the exported game cannot be played (it ended with exit code {}). {}", end->Code,
				end->Errors.empty() ? "It gave no reason" : RepairUtf8(end->Errors))};
		for (const Json& problem : problems->AsArray())
			if (problem.IsString())
				m_Game.Problems.push_back({problem.AsString()});
		for (const auto& [provider, used] : m_Borrowed)
			m_Game.Problems.push_back({std::format(
				"{} asset{} of {} {} used, which may not be redistributed: {}. They are not part of the game, and are "
				"only shown if the plugin finds them on the player's computer",
				used.size(), used.size() == 1 ? "" : "s", provider, used.size() == 1 ? "is" : "are", SomeOf(used))});
		for (const auto& [provider, copies] : m_Copied)
			m_Game.Problems.push_back(
				{std::format("{} asset{} of the project {} copied from {}, which may not be redistributed: {}. They "
							 "are part of the game",
					copies.size(), copies.size() == 1 ? "" : "s", copies.size() == 1 ? "is" : "are", provider,
					SomeOf(copies))});
#ifdef _DEBUG
		m_Game.Problems.push_back({"This editor is a Debug build. Games exported by it are slow, and only start on "
								   "computers with Visual Studio. Games exported by a Release build start everywhere"});
#endif
		return {};
	}

	std::string SomeOf(const std::set<AssetId>& assets) const // By name: enough to know what is meant.
	{
		constexpr size_t most = 5;
		std::vector<std::string> names;
		for (const AssetId id : assets)
			if (const AssetEntry* const entry = m_Session.Assets().Find(id))
				names.push_back(entry->Path.empty() ? entry->Name : entry->Path);
		std::ranges::sort(names);
		std::string text;
		for (size_t i = 0; i < std::min(names.size(), most); i++)
			text += (i > 0 ? ", " : "") + names[i];
		return names.size() > most ? std::format("{} and {} more", text, names.size() - most) : text;
	}

	Result<void> PutInPlace()
	{
		std::error_code code;
		for (const std::string& file : m_Files)
			m_Game.Bytes += std::filesystem::file_size(m_Beside.Path() / PathFromUtf8(file), code);
		FolderBeside before(m_Target);
		const bool isThere = std::filesystem::exists(m_Target, code);
		if (isThere && Rename(m_Target, before.Path()))
			return Error{"cannot be replaced. It may be open in another program, or the game in it may be running",
				PathToUtf8(m_Target)};
		before.Keep(); // Nothing in it is lost, whatever happens.
		if (const std::error_code problem = Rename(m_Beside.Path(), m_Target))
		{
			std::string where;
			if (isThere && Rename(before.Path(), m_Target))
				where = ". The previous contents are now in " + PathToUtf8(before.Path());
			return Error{"cannot be moved to its place: " + problem.message() + where, PathToUtf8(m_Target)};
		}
		m_Beside.Keep();
		if (isThere)
			Clear(before.Path());
		return {};
	}

	// What was exported goes away, and what somebody added goes along.
	void Clear(const std::filesystem::path& before)
	{
		std::error_code code;
		const std::optional<PackNotes> notes = NotesIn(before);
		std::set<std::string> ours, folders; // The folders that ours lie in. All as Pack::KeyOf has them.
		for (const std::string& file : notes ? notes->Files : std::vector<std::string>())
		{
			ours.insert(Pack::KeyOf(PathFromUtf8(file)));
			for (std::filesystem::path at = PathFromUtf8(file).parent_path(); !at.empty(); at = at.parent_path())
				folders.insert(Pack::KeyOf(at));
		}
		std::vector<std::filesystem::path> added, empty;
		std::filesystem::recursive_directory_iterator at(before, code);
		for (const std::filesystem::recursive_directory_iterator end; !code && at != end; at.increment(code))
		{
			// A link to a folder is moved as what it is, whatever lies behind it.
			std::error_code ignored;
			const std::filesystem::path path = at->path().lexically_relative(before);
			if (at->symlink_status(ignored).type() != std::filesystem::file_type::directory)
				added.push_back(path);
			else if (std::filesystem::is_empty(at->path(), ignored) && !folders.contains(Pack::KeyOf(path)))
				empty.push_back(path);
		}
		bool isMoved = !code; // What could not be looked at may be somebody's.
		std::erase_if(added,
			[&](const std::filesystem::path& path)
			{
				if (ours.contains(Pack::KeyOf(path)))
					return true;
				// The program under another name. It would not fit to what lies beside it now.
				return notes && !notes->Program.empty() && !path.has_parent_path() &&
					   path.extension() == m_Program.extension() && HashOf(before / path) == notes->Program;
			});
		for (const std::filesystem::path& path : empty)
			std::filesystem::create_directories(m_Target / path, code);
		for (const std::filesystem::path& path : added)
		{
			std::filesystem::create_directories((m_Target / path).parent_path(), code);
			if (std::filesystem::exists(m_Target / path, code) || Rename(before / path, m_Target / path))
				isMoved = false;
		}
		if (!isMoved)
			m_Game.Problems.push_back(
				{"The folder contained other files that could not stay there. They are here now", PathToUtf8(before)});
		else if (RemoveAll(before))
			m_Game.Problems.push_back(
				{"The previous game could not be deleted. What is left of it is here", PathToUtf8(before)});
	}

	Session& m_Session;
	std::filesystem::path m_Project, m_Target;
	FolderBeside m_Beside; // Where it is made.
	std::vector<Error> m_Reasons;

	ProjectSettings m_Settings;                    // Without the plugins that are only for the editor.
	std::map<std::string, PackHow> m_Contents;     // Files of the project by their paths,
	std::map<std::string, std::string> m_Compiled; // and scripts with what goes in place of them.
	std::set<AssetId> m_Sprites;
	Json m_Assets = Json::MakeArray();
	std::map<std::filesystem::path, std::filesystem::path> m_PluginFiles; // Where they go, and where they lie.
	std::map<std::string, std::set<AssetId>> m_Borrowed;                  // By provider: what may not be given away.
	std::map<std::string, std::set<AssetId>> m_Copied;                    // The same of files of the project.

	std::set<std::string> m_Files; // Of the exported folder.
	std::filesystem::path m_Program;
	ExportedGame m_Game;
};

Result<void> CheckIsSaved(Session& session)
{
	if (const Result<void> good = session.SaveGrounds(); !good)
		return good;
	if (session.IsProjectModified())
		return Error{
			"the project's settings have unsaved changes, which would be missing in the game. Project.Save saves them"};
	if (session.IsModified())
		return Error{
			std::format("the {} has unsaved changes, which would be missing in the game. Scene.Save saves them",
				session.OpenPrefab() ? "prefab" : "scene")};
	return {};
}

Result<void> CheckTarget(const std::filesystem::path& target, const std::filesystem::path& project, bool mayReplace)
{
	const std::string name = PathToUtf8(target);
	if (!target.has_parent_path() || target == target.root_path())
		return Error{"cannot be the folder of a game: it is a whole drive", name};
	if (Holds(project, target) || Holds(target, project))
		return Error{
			"cannot be the folder of a game: neither the game's nor the project's folder can be inside the other",
			name};
	std::error_code code;
	const std::filesystem::path editor = std::filesystem::weakly_canonical(ProgramFolder(), code);
	if (Holds(editor, target) || Holds(target, editor))
		return Error{"cannot be the folder of a game: it overlaps the editor's folder", name};
	if (!std::filesystem::exists(target, code))
		return {};
	if (!std::filesystem::is_directory(target, code))
		return Error{"is a file, but a game needs a folder", name};
	if (std::filesystem::is_empty(target, code))
		return {};
	if (!HoldsExportedGame(target))
		return Error{"already contains other files. A game needs a folder of its own", name};
	if (!mayReplace)
		return Error{"already contains an exported game. Overwrite: true replaces it", name};
	return {};
}

} // namespace

bool HoldsExportedGame(const std::filesystem::path& folder)
{
	return NotesIn(folder).has_value();
}

Result<ExportedGame> ExportProject(Session& session, const std::filesystem::path& folder, bool mayReplace)
{
	if (!session.Project())
		return Error{std::string(NoProjectIsOpen)};
	for (const Result<void>& good : {session.CheckNotPlaying("exporting it"), session.CheckNoGroupIsOpen("exporting"),
			 session.CheckNoPluginIsRunning("Project.Export"), CheckIsSaved(session)})
		if (!good)
			return good.GetError();
	if (!folder.is_absolute())
		return Error{"has to be a full path, such as C:/Games/My Game", PathToUtf8(folder)};
	std::error_code code;
	std::filesystem::path target = std::filesystem::weakly_canonical(folder, code);
	if (code)
		return Error{"is not a folder: " + code.message(), PathToUtf8(folder)};
	if (!target.has_filename()) // "C:/Games/" is the same as "C:/Games".
		target = target.parent_path();
	const std::filesystem::path project = std::filesystem::weakly_canonical(session.ProjectFolder(), code);
	if (const Result<void> good = CheckTarget(target, project, mayReplace); !good)
		return good.GetError();
	return Exporter(session, target).Run();
}

} // namespace Engine::Editor
