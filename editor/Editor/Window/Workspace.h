#pragma once
// What the panels of the window share: the session they show, the actions, and what one of them wants of another.
#include "Editor/Commands/Names.h"
#include "Editor/Session.h"
#include "Editor/Window/Actions.h"
#include "Engine/Core/Log.h"
#include "Engine/World/Transform.h"

#include <functional>
#include <optional>

namespace Engine::Editor::Ui
{

enum class PanelId : uint8_t
{
	Viewport,
	Modelling, // Only seen in its mode, as the next two.
	Tiles,
	Terrain,
	Outliner,
	Details,
	Lighting,
	Browser,
	Log,
	History,
	ShaderEditor,
	Timeline,
	AnimationGraph,
	StateMachine,
	GameInterface,
	Effects,
	Count
};
inline constexpr size_t s_PanelCount = static_cast<size_t>(PanelId::Count);

// Between the interface and the window it is shown in. In a test there is no window, and nobody listens.
struct WindowFrame
{
	// What the window says.
	bool HasOwnTitle = false; // The first row is its title, with its three buttons; else the system gives it one.
	bool IsActive = true;
	bool IsWatched = false; // Somebody sees it and works in it, so what only looks well may move.
	bool IsMaximized = false;
	bool WasAskedToClose = false;
	bool HasCard = true; // False: nothing draws the scene, for want of a graphics card.
	// Of the mouse since the last picture, also where the pointer cannot go on. None: as Dear ImGui says.
	std::optional<vec2> Motion;

	// What the interface wants. It says so anew in every picture.
	std::string Title;
	float TitleHeight = 0;
	std::vector<ImVec4> TitleHoles;  // Places in the title by which the window is not to be moved.
	std::vector<ImVec4> TitlePlaces; // More places by which it is.
	ImVec4 MaximizeButton;
	bool WantsPointer = false; // Hidden and held, so that a drag can go on and on.
	bool WantsToMinimize = false;
	bool WantsToMaximize = false; // Or back.
	bool WantsGameWindow = false; // Of its own, for the game that has just begun.
};

// Ways to ask the user for a place on the disk. Without them one is typed.
struct FileDialogs
{
	std::function<std::optional<std::filesystem::path>(const std::string& title)> AskForFolder;
	std::function<std::vector<std::filesystem::path>(const std::string& title)> AskForFiles;
	std::function<void(const std::filesystem::path& path)> Reveal; // Shows it in the system's own browser of files.
	// In the program that the user writes text in, at this line if it is not 0.
	std::function<void(const std::filesystem::path& file, int line)> OpenText;
	std::function<bool(TextEditor which)> HasEditor; // Whether this computer has it. Without that all are offered.
	std::function<void(const std::filesystem::path& file)> OpenWith; // The system asks in which program.
};

class AssetPictures;
class Modeller;
class SheetPictures;
class TerrainTools;
class TileTools;

class Workspace
{
public:
	explicit Workspace(Session& session);
	~Workspace();
	Workspace(const Workspace&) = delete;
	Workspace& operator=(const Workspace&) = delete;

	Session& Edited;
	ActionTable Actions;
	WindowFrame Frame;
	FileDialogs Dialogs;

	Preferences& Settings() { return Edited.UserPreferences(); }
	EditMode ModeNow() const { return Edited.UserPreferences().Mode; }
	KnownProject* Known(); // The open project's place in there. Null: none is open.

	// Runs a command of the session. What goes wrong is said to the user; then there is no answer.
	std::optional<Json> Run(
		std::string_view command, const Json& arguments = Json::MakeObject(), const RunOptions& options = {});
	// In the status bar, for a while. What is a warning or worse goes to the log as well.
	void Say(std::string text, LogLevel level = LogLevel::Info);

	std::vector<EntityId> Selected() const { return Edited.Selected(); }
	void Select(std::vector<EntityId> entities);
	// By a click on it in the viewport: with Ctrl it is added or taken away again, with Shift added. Null: beside all.
	void SelectByClick(EntityId hit);
	// The tools of the Modelling Mode, whether they can be seen or not.
	Modeller& ModelTools() { return *m_Modeller; }
	const Modeller& ModelTools() const { return *m_Modeller; }
	TileTools& TilePainter() { return *m_TileTools; }
	const TileTools& TilePainter() const { return *m_TileTools; }
	TerrainTools& TerrainPainter() { return *m_TerrainTools; }
	const TerrainTools& TerrainPainter() const { return *m_TerrainTools; }
	SheetPictures& Sheets() { return *m_Sheets; }
	AssetPictures& Pictures() { return *m_Pictures; }
	bool IsPlaying() const { return Edited.Game() != nullptr; }
	bool IsEditing() const { return !IsPlaying(); }

	// Brings a panel to the front, and opens it if need be.
	void Show(PanelId panel);
	// The same for one of a plugin, by its id. They are all open but those that somebody has closed.
	void ShowPluginPanel(const std::string& id);
	void OpenPluginPanel(const std::string& id, bool isOpen = true); // Or closes it, wherever it is.
	bool IsPluginPanelOpen(const std::string& id) const;
	// Shows where assets of its kind are worked on: the page of a plugin, a panel that says it can open it, or Details.
	void OpenOnPage(AssetId asset);
	bool OpenInPluginPanel(const AssetEntry& asset); // False: no panel can.
	void ShowAsset(AssetId asset);                   // In the Content Browser.
	void NoteUse(AssetId asset);                     // Among those that were used last.
	// Where something belongs that is made at this place in the world: while a prefab is open below its first entity,
	// because there can be only one above all others.
	struct NewPlace
	{
		EntityId Parent; // Null: at the top.
		Transform At;
	};
	NewPlace PlaceOfNew(const Transform& inWorld) const;
	// In the user's text editor, for which hints are written so that it can complete names.
	void OpenScript(AssetId script, int line = 0);
	bool CanOpenScript(AssetId script) const;
	// There is something that moves, so another picture has to follow this one.
	void StayAwake() { IsAwake = true; }
	// The same where fewer pictures do: so many seconds later at the latest.
	void DrawAgainIn(double seconds) { LongestRest = std::min(LongestRest, seconds); }

	struct Remark
	{
		std::string Text;
		LogLevel Level = LogLevel::Info;
		double At = -1000; // ImGui::GetTime()
	};
	Remark LastRemark;

	std::array<bool, s_PanelCount> IsOpen{true, true, true, true, true, true, true, true, true, true};
	std::optional<PanelId> ToFront;
	std::string PluginToFront; // Likewise, the id of a plugin's panel.
	struct Opening
	{
		std::string Page; // Of a plugin.
		AssetId Asset;
		bool IsShown = false; // The page is in front, so its panels can be told.
	};
	std::optional<Opening> ToOpen;
	// What parts of plugins want to have run. That is done when all is drawn, because it may change what is drawn or
	// take the plugin out that asked for it.
	struct AskedCommand
	{
		std::string Part; // Whose it is, by its id.
		std::string Command;
		Json Arguments;
	};
	std::vector<AskedCommand> Asked;
	// The handle of a part was dragged and then given up with Esc. All that this led to is taken back after those.
	struct GivenUpDrag
	{
		std::string Part;
		uint64_t After = 0; // The number of the last step before it (History::LastNumber).
	};
	std::optional<GivenUpDrag> GivenUp;
	PanelId InUse = PanelId::Viewport; // Where was clicked last.
	bool WantsToRename = false;        // What is selected, in the Outliner or on the Interface page.
	AssetId AssetToShow;
	AssetId AssetToPlace;    // Into the middle of what the viewport shows.
	std::string SceneToOpen; // From the project's folder; first it is asked whether the open one is to be saved.
	std::vector<AskedCommand> AfterScene;            // Meant for that scene: they wait until it is open.
	std::vector<std::filesystem::path> DroppedFiles; // From other programs, to be brought into the project.
	std::vector<AssetId> SelectedAssets;             // In the Content Browser.
	bool IsAssetInDetails = false;                   // What was clicked last was an asset, not an entity.
	std::vector<AssetId> DraggedAssets;              // From the Content Browser: all of them, where one is not enough.
	std::vector<EntityId> Dragged;                   // From the Outliner, the main one last.
	bool HasGameInput = false;                       // The game has the keys and the mouse.
	PlayMode Played = PlayMode::Viewport;
	bool IsFlying = false; // The keys move the view.
	double SpeedChangedAt = -1000;
	bool IsAwake = false;
	double LongestRest = std::numeric_limits<double>::infinity(); // Until the next picture.

	// The part of a Ragdoll that is worked on, in Details and in the viewport alike.
	struct RagdollChoice
	{
		EntityId Figure;
		std::string Joint;
		bool IsBend = false; // The handles turn what its joint can do, not its shape.
	};
	// Null: none. It is one only as long as its figure alone is selected.
	RagdollChoice* PartInUse();
	void ChoosePart(EntityId figure, std::string joint); // An empty joint: none.
	bool ChangesBothSides = false; // Of a body: what is done to its left arm is done to its right.

	// A key for RunOptions::MergeKey: the same as long as a value is being dragged, another one for the next drag.
	std::string DragKey() const { return "drag " + std::to_string(m_Drag); }
	void EndDrag() { m_Drag++; }

private:
	uint64_t m_Drag = 0;
	std::optional<RagdollChoice> m_Part;
	std::unique_ptr<Modeller> m_Modeller;
	std::unique_ptr<TileTools> m_TileTools;
	std::unique_ptr<TerrainTools> m_TerrainTools;
	std::unique_ptr<SheetPictures> m_Sheets;
	std::unique_ptr<AssetPictures> m_Pictures;
};

// "CastsShadows" as people read it: "Cast Shadows". What only says that it is a switch is left out, and
// "example.terrain/Brush" is a Brush.
std::string WordsOf(std::string_view name);
// The same for one of several to choose from: with its plugin, if another one would read the same.
std::string WordsAmong(std::string_view name, const std::vector<std::string_view>& all);
// The four after this also know what plugins gave icons to, once this was said. Null: nobody any more.
void TakeIconsFrom(const WindowRegistry* registry);
Icon IconOfAsset(std::string_view kind);
ImU32 ColorOfAsset(std::string_view kind);
Icon IconOfComponent(std::string_view name);
// By the most telling of its components.
Icon IconOfEntity(const World& world, Entity entity);
// "Prefabs/Lamp.prefab" for a new file of the project, and if there is one already "Prefabs/Lamp 2.prefab".
std::string FreePath(const Session& session, const std::string& folder, const std::string& name);
bool IsFileName(Workspace& workspace, const std::string& name); // Says why not.
// For a page on which something is begun that has no file yet, before it makes one: whether all of `content` can go
// into it. Else it says why not, and no file is left behind that nobody asked for. `good`: what the check for its kind
// says. `before`: what the page showed. Null: nothing that names an asset.
bool CanBegin(Workspace& workspace, const Type& type, const void* content, const std::string& kind,
	const Result<void>& good, const void* before);
template <class T>
bool CanBegin(Workspace& workspace, const T& content, const Result<void>& good, const T* before = nullptr)
{
	return CanBegin(workspace, TypeOf<T>(), &content, T::s_AssetKind, good, before);
}
// "Point Light", "Mesh", "Group": what an entity is, in a word or two. Of a copy the name of its prefab.
std::string KindOfEntity(const World& world, Entity entity);

// Dragged from one panel to another.
inline constexpr const char* s_EntityPayload = "entities"; // Nothing in it: Workspace::Dragged says which.
inline constexpr const char* s_AssetPayload = "asset";     // An AssetId.

} // namespace Engine::Editor::Ui
