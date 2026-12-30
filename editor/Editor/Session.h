#pragma once
// The open project and scene with their history and the game that is being played, and the one door through which all
// of it is changed: Run. The windows, the menus and the automation interface all come through here.
#include "Editor/Audio/SoundDesk.h"
#include "Editor/Commands/CommandRegistry.h"
#include "Editor/Commands/History.h"
#include "Editor/Light/LightBaking.h"
#include "Editor/LoadProgress.h"
#include "Editor/Plugin/EditorPlugins.h"
#include "Editor/Plugin/WindowRegistry.h"
#include "Editor/Preferences.h"
#include "Editor/ProjectStart.h"
#include "Editor/SceneStart.h"
#include "Editor/ShaderGraph/ShaderMaker.h"
#include "Editor/Textures/TextureMaker.h"
#include "Editor/View/SceneShapes.h"
#include "Editor/View/ViewCamera.h"
#include "Engine/Game/Simulation.h"
#include "Engine/Render/SceneRenderer.h"
#include "Engine/Script/ScriptBook.h"
#include "Engine/World/Scene.h"

#include <filesystem>
#include <functional>
#include <unordered_set>

namespace Engine::Editor
{

struct RunOptions
{
	std::string MergeKey = {}; // See History::Step.
	std::string Label = {};    // What the step is called. Empty: as the command.
};

class Session
{
public:
	// The systems are those of the games that are played here. Plugins add to both and take it out again.
	explicit Session(ComponentRegistry& components, std::vector<System> systems = {}, PluginFolders plugins = {});
	~Session();
	Session(const Session&) = delete;
	Session& operator=(const Session&) = delete;

	const ProjectSettings* Project() const { return m_Project ? &*m_Project : nullptr; } // Null: none is open.
	const std::filesystem::path& ProjectFolder() const { return m_ProjectFolder; }
	bool IsProjectModified() const;

	// The project's and, without one, those the engine brings.
	const AssetDatabase& Assets() const { return m_Assets; }
	AssetDatabase& Assets() { return m_Assets; }

	// Those the project uses are loaded, as far as that is possible, after every command that has to do with it.
	PluginLoader& Plugins() { return *m_Plugins; }
	const PluginLoader& Plugins() const { return *m_Plugins; }

	const World& Scene() const { return *m_World; }
	const std::filesystem::path& ScenePath() const { return m_ScenePath; } // Empty: never saved.
	// If it is a prefab that is open in place of a scene: that. Else null.
	AssetId OpenPrefab() const;
	PrefabBook& Prefabs() { return m_Prefabs; }
	bool IsModified() const; // The scene.
	const History& GetHistory() const { return m_History; }
	// Entities that are not as they are in the scene's file. Of what was forgotten or undone since then nothing is
	// known. Good until the next command.
	const std::unordered_set<EntityId>& Unsaved() const;
	int OpenGroups() const { return m_OpenGroups; }

	CommandRegistry& Commands() { return m_Commands; }
	const CommandRegistry& Commands() const { return m_Commands; }
	WindowRegistry& ForWindow() { return m_ForWindow; } // What plugins have for the editor's window.
	const WindowRegistry& ForWindow() const { return m_ForWindow; }

	// Runs a command with its arguments as an object. An edit that fails has changed nothing.
	Result<Json> Run(
		std::string_view command, const Json& arguments = Json::MakeObject(), const RunOptions& options = {});
	// The same in two steps, for whoever has to tell wrong arguments from a command that failed.
	static Result<AnyValue> ReadArguments(const Command& command, const Json& arguments);
	Result<Json> Run(const Command& command, const AnyValue& arguments, const RunOptions& options = {});
	// What an action asks before it does something that these stand in the way of.
	Result<void> CheckNoPluginIsRunning(std::string_view before) const;
	Result<void> CheckNoGroupIsOpen(std::string_view before) const;
	Result<void> CheckNotPlaying(std::string_view before) const;
	// Asked for by a plugin whose own code is running, so none may be loaded or taken out before that is over.
	Result<Json> RunForPlugin(std::string_view command, const Json& arguments);
	// Code of a plugin that is called for something else than a command: what draws a panel of it. The same holds then.
	// `isLooking`: whoever calls it still holds on to what it has read of the scene, so that nothing can be changed
	// before it returns.
	Result<void> CallPlugin(const std::function<Result<void>()>& call, bool isLooking = false);

	// --- the game that is played. It has a world of its own, so the scene stays exactly as it was ---
	const Simulation* Game() const { return m_Game.get(); } // Null: nothing is played.
	Simulation* Game() { return m_Game.get(); }
	bool IsPaused() const { return m_IsPaused; }
	// Plays the scene for so many steps in a game of its own, which nobody sees or hears. `begin` is called before the
	// first step and `after` after each.
	Result<void> PlayAside(int steps, const std::function<void(Simulation& game)>& begin,
		const std::function<void(const Simulation& game)>& after);
	SoundDesk& Sounds() { return m_Sounds; }
	const SoundDesk& Sounds() const { return m_Sounds; }
	// The world on the screen: the game's while it is played, else the scene.
	const World& Shown() const { return m_Game ? m_Game->Content() : *m_World; }
	// To be called again and again with the time that has passed; the game runs on unless it is paused.
	void Advance(double seconds);
	// The game was held up, and what has passed when Advance is called next is not to be made up for.
	void LeaveOutTime() { m_LeavesOutTime = true; }
	// To be called again and again as well: goes on with what plugins do on other threads, with shaders, and with
	// light that is baked.
	void Poll();

	// --- what the user looks at, which is neither part of the scene nor a step of the history ---
	// Those of them that are there, in the scene or in the game that is shown. The last one is the main one: what is
	// shown of only one entity is shown of it.
	std::vector<EntityId> Selected() const;
	void Select(std::vector<EntityId> entities) { m_Selected = std::move(entities); }
	ViewCamera& View() { return m_View; }
	const ViewCamera& View() const { return m_View; }
	// What is left out of the view, with everything below it. A game that is played shows it.
	const std::unordered_set<EntityId>& Hidden() const { return m_Hidden; }
	void Hide(EntityId entity, bool isHidden);
	bool IsHidden(Entity entity) const; // By itself or by what is above it.
	// What the user sees of the world that is shown. A prefab that has no sun gets one while it is open.
	void GatherShown(RenderScene& scene);
	GraphicsSettings Graphics() const; // Those of the game while it is played, else the project's.
	// Whether shadows come from rays now, for which a light's Size counts, and not from maps, for which it is its
	// ShadowSoftness.
	bool HasRayShadows() const;
	// The interface of the game, or of the scene that is edited, on a picture of this size. Good until the next command
	// or step.
	InterfaceLayout InterfaceFor(vec2 pixels);
	SceneShapes& Shapes() { return m_Shapes; }
	ScriptBook& Scripts() { return m_Scripts; }
	// What plugins have for scripts.
	const std::vector<ScriptFunction>& ScriptFunctions() const { return m_ScriptFunctions; }
	const std::vector<TransportKind>& Transports() const { return m_Transports; }
	const std::vector<LobbyKind>& Lobbies() const { return m_Lobbies; }
	ShaderMaker& Shaders() { return m_Shaders; }
	TextureMaker& Textures() { return m_Textures; }
	// For looking at how characters stand. The renderer and the game have others.
	AnimationPlayer& Animations() { return m_Animations; }

	// Draws the scene and the game. The graphics card is only opened when one of these is called for the first time, so
	// that everything else works on a computer without one.
	Result<SceneRenderer*> Renderer();
	Result<GraphicsDevice*> Card();
	LightBaking& Baking() { return m_Baking; }
	const LightBaking& Baking() const { return m_Baking; }
	// Has to be said before that if pictures are to go to a window: Window::RequiredExtensions.
	void UseWindows(std::vector<std::string> surfaceExtensions) { m_SurfaceExtensions = std::move(surfaceExtensions); }

	// The user's own settings. Without a file, as in tests, they last as long as the session.
	Preferences& UserPreferences() { return m_Preferences; }
	const Preferences& UserPreferences() const { return m_Preferences; }
	void LoadPreferencesFrom(const std::filesystem::path& path);
	Result<void> SavePreferences(); // If they are not as they are in the file.
	// Where pictures of the user's projects are, for the list of those there are. Empty: nowhere, as in tests.
	std::filesystem::path ProjectPictures() const;
	// Called before the open project is closed by another one, whoever opens that.
	void BeforeClosing(std::function<void()> run) { m_BeforeClosing = std::move(run); }
	// Called before a plugin is taken out. Whoever keeps values of its types lets go of them: only its code can.
	void BeforePluginGoes(std::function<void()> run) { m_BeforePluginGoes = std::move(run); }
	void TellPluginGoes() const // Its loader says so.
	{
		if (m_BeforePluginGoes)
			m_BeforePluginGoes();
	}

	bool WantsToQuit() const { return m_WantsToQuit; }

	// --- what the commands for projects, scenes, history and playing do ---
	// Makes the folder if need be, and opens the project. What it begins with are files already.
	Result<void> CreateProject(
		const std::filesystem::path& folder, const std::string& name, ProjectStart start = ProjectStart::Empty);
	// The folder, or the project file in it. Returns what could not be read of the start scene.
	Result<std::vector<Error>> OpenProject(const std::filesystem::path& path);
	// Told by OpenProject what it is doing, for as long as nobody else is.
	void FollowLoading(std::function<void(const LoadProgress& progress)> follower);
	Result<void> SaveProject();
	// The files of terrains that were changed follow by themselves after a moment: Poll. This is for whoever needs them
	// at once.
	Result<void> SaveGrounds() { return m_Grounds.Write(); }
	bool HasUnsavedGrounds() const { return m_Grounds.HasUnwritten(); }
	// Loads a plugin anew, with those that need it, and whatever else the project uses and could not be loaded before.
	Result<std::vector<Error>> ReloadPlugin(const std::string& id);
	Result<void> NewScene(SceneStart start = SceneStart::Empty);
	// Of a scene or a prefab. Returns what could not be read and was kept.
	Result<std::vector<Error>> OpenScene(const std::filesystem::path& path);
	Result<void> SaveScene(const std::filesystem::path& path);
	// The whole path of a file a command names. With a project it has to be inside it.
	Result<std::filesystem::path> FindFile(const std::string& path) const;
	// How a file is called in answers: by its path in the project, if one is open.
	std::string NameFile(const std::filesystem::path& path) const;

	// --- files and folders of the project. None of this is a step of the history ---
	// The whole path of something in the project's folder that is no plugin's and not hidden.
	Result<std::filesystem::path> PlaceOfFile(const std::string& path) const;
	// Paths as above. The scene that is open and the start scene are followed.
	Result<void> MoveFile(const std::string& from, const std::string& to);
	Result<void> CopyFile(const std::string& from, const std::string& to);
	Result<void> DeleteFiles(const std::vector<std::string>& paths);
	// Where deleted files go: the system's Recycle Bin, or in tests a folder of theirs.
	void SetTrash(std::function<Result<void>(const std::filesystem::path& path)> trash) { m_Trash = std::move(trash); }

	Result<std::string> Undo(); // The label of the step.
	// See History::GiveUp. Not while a game is played or a group is open, whose step it would be.
	void GiveUpStep(const std::string& mergeKey, uint64_t after);
	Result<std::string> Redo();
	// Everything run until EndGroup is one step. Groups may be nested: the outermost counts.
	void BeginGroup(std::string label);
	Result<void> EndGroup();
	Result<void> CancelGroup(); // Takes back what was done in all open groups.

	// The same seed gives the same game. 0: one that nobody knows before.
	Result<void> StartGame(bool isPaused, uint64_t seed = 1);
	Result<void> StopGame();
	Result<void> PauseGame(bool isPaused);
	Result<void> StepGame(int frames); // Pauses it as well. Fewer, if the game ends itself.
	// For all games in this editor, also the one that is played now. Kept for the user.
	void SetNetworkConditions(const NetworkConditions& conditions);
	Result<void> SendInput(const std::vector<InputEvent>& events);
	Result<void> MovePointer(vec2 to);
	Result<void> ClickInGame(EntityId item); // As if somebody had clicked it, wherever it is.
	// Into that InputField, or if it is null, into the one that has the focus. Returns what is in it then.
	Result<std::string> TypeInGame(const std::string& text, EntityId field);
	// Of the animation graph that a character in the game plays, as its scripts would.
	Result<void> SetGameParameter(EntityId entity, const std::string& name, const Json& value);
	void Quit() { m_WantsToQuit = true; }

private:
	void AddStep(
		std::string label, ChangeList changes, const std::string& mergeKey, const std::vector<EntityId>& selected);
	void Reset(std::unique_ptr<World> world);
	// To where one looks at a scene from first: at a flat one as its camera does.
	void ResetView();
	void SyncReplacements(); // With those that the project names now.
	// Has the plugins loaded that the project names now. Returns what went wrong.
	std::vector<Error> SyncPlugins();
	// Lets components come and go in all that is made of prefabs, too. One that is reloaded goes even if it is still
	// used.
	std::vector<Error> ExchangePlugins(const std::string& reloaded = {});
	// Makes copies anew whose prefab somebody has changed, here or in another program.
	void FollowPrefabs();
	Result<std::vector<Error>> ShowScene(LoadedScene scene, const std::filesystem::path& path);
	Result<void> SavePrefabFile(const std::filesystem::path& path);
	Result<Json> RunEdit(const Command& command, const AnyValue& arguments, const RunOptions& options);
	Document Edited() { return {*m_World, m_Assets, m_Prefabs, m_Grounds, m_Project ? &*m_Project : nullptr}; }
	Result<void> CheckPlaying() const;
	ScriptOptions OptionsOfScripts(uint64_t seed);
	ProjectSettings SettingsToPlay() const;
	void FollowSounds() { m_Sounds.Follow(m_Game.get(), m_IsPaused, m_Preferences.MutesGames); }

	ComponentRegistry& m_Components;
	std::vector<System> m_Systems;
	std::vector<ScriptFunction> m_ScriptFunctions;
	std::vector<PluginAction> m_PluginActions;
	std::vector<TransportKind> m_Transports; // The engine's own come first.
	std::vector<LobbyKind> m_Lobbies;        // Likewise.
	CommandRegistry m_Commands;
	WindowRegistry m_ForWindow;

	std::optional<ProjectSettings> m_Project;
	std::filesystem::path m_ProjectFolder;
	Json m_SavedProject; // The settings as they are in the file.
	AssetDatabase m_Assets;
	PrefabBook m_Prefabs{m_Components, m_Assets};
	GroundKeeper m_Grounds{m_Assets};
	uint64_t m_SeenAssets = 0; // Their revision when copies were made anew last.

	std::unique_ptr<World> m_World;
	std::filesystem::path m_ScenePath;
	History m_History;
	uint64_t m_SavedState = 0;

	int m_OpenGroups = 0;
	std::string m_GroupLabel;
	ChangeList m_GroupChanges;
	std::vector<EntityId> m_GroupSelected; // When it was begun.

	std::vector<EntityId> m_Selected;
	std::unordered_set<EntityId> m_Hidden;
	mutable std::unordered_set<EntityId> m_Unsaved;
	mutable std::pair<uint64_t, uint64_t> m_UnsavedFor{~0ull, ~0ull}; // The states between which they were changed.
	ViewCamera m_View;
	SceneShapes m_Shapes{m_Assets};
	ScriptBook m_Scripts{m_Assets, &m_ScriptFunctions};
	ShaderMaker m_Shaders{m_Assets}; // Before the renderer, which asks it.
	TextureMaker m_Textures{m_Assets};
	AnimationPlayer m_Animations{m_Assets};

	SoundDesk m_Sounds{m_Assets};
	std::unique_ptr<Simulation> m_Game;
	bool m_IsPaused = false;
	bool m_WantsToQuit = false;

	void FollowProjects();

	Preferences m_Preferences;
	std::filesystem::path m_PreferencesFile;
	Json m_SavedPreferences;

	std::function<Result<void>(const std::filesystem::path& path)> m_Trash;
	std::function<void()> m_BeforeClosing, m_BeforePluginGoes;
	std::function<void(const LoadProgress& progress)> m_LoadFollower = [](const LoadProgress&) {};

	std::vector<std::string> m_SurfaceExtensions;
	std::unique_ptr<GraphicsDevice> m_Card;
	std::unique_ptr<SceneRenderer> m_Renderer;
	LightBaking m_Baking{*this}; // Uses both.

	std::unique_ptr<EditorPlugins> m_Plugins;
	std::vector<PluginUse> m_SyncedPlugins; // What the project named when they were loaded.
	int m_RunDepth = 0;                     // Commands that run inside each other.
	std::string m_RunKey;                   // The MergeKey of the outermost one, for all that it runs.
	int m_PluginDepth = 0;                  // Of those the ones that plugins asked for, and other calls of their code.
	bool m_IsLooking = false;               // One of those calls may change nothing.
	bool m_IsEditing = false;
	bool m_IsStepping = false;
	bool m_LeavesOutTime = false;
};

} // namespace Engine::Editor
