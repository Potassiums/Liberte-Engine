#pragma once
// What one person has set for themself in the editor, and what it remembers from one day to the next. It belongs to no
// project, and nothing in it changes what a game is.
#include "Editor/View/Gizmo.h"
#include "Engine/Network/BadNetwork.h"

#include <filesystem>
#include <string>
#include <vector>

namespace Engine::Editor
{

struct ViewportOverlays // What lies over the picture of the scene.
{
	bool Handles = true; // With the outlines of what is selected, the icons of what has no surface, and plugins' parts.
	bool Grid = true;
	bool Colliders = false;
	bool NavigationGizmo = true;
	bool Compass = true;
	bool CameraPreview = true;
	float CameraPreviewWidth = 0; // The share of the viewport's width that somebody dragged it to. 0: nobody did.
	float CameraPreviewShape = 0; // Its width by its height, also dragged. 0: 16:9, as most screens.
	bool FrameTime = false;
	std::vector<std::string> HiddenParts; // Of those that plugins have: "<plugin>/<Part>". All others are shown.

	static constexpr float WidestCameraPreview = 0.7f, LongestCameraPreview = 100;
	float ShapeOfCameras() const; // Width by height, for all that shows what a camera sees.
};
void Describe(StructBuilder<ViewportOverlays>& type);

enum class EditMode : uint8_t
{
	Selection, // One clicks on what is there and changes it.
	Modelling, // With the tools that make shapes.
	Tiles,     // Maps of tiles are painted.
	Terrain,   // The ground is shaped and painted.
};
void Describe(EnumBuilder<EditMode>& type);

enum class PlayMode : uint8_t
{
	Viewport, // As the game's camera sees it, and it gets the keys and the mouse.
	Window,   // The same in a window of its own, while the editor's viewport looks from where it wants.
	Simulate, // From where the editor looks: the game goes on, but nobody plays.
};
void Describe(EnumBuilder<PlayMode>& type);

enum class WindowPage : uint8_t // What lies below the viewport.
{
	General, // The Content Browser, the Output Log and the History.
	Shader,
	Animation,
	Interface,
	Effects,
	Count
};
void Describe(EnumBuilder<WindowPage>& type);

enum class TextEditor : uint8_t // The program that scripts are opened in.
{
	Automatic, // What the computer has for them, else one that is known.
	VisualStudioCode,
	VisualStudio,
	Rider,
	Other, // Preferences::ScriptProgram.
};
void Describe(EnumBuilder<TextEditor>& type);

struct CanvasSettings // Of every canvas with nodes or states on it.
{
	bool Grid = true;
	bool Snap = false;
	float Step = 20; // From one line of the grid to the next, in points.
	bool Minimap = true;
	bool Side = true; // The preview and the parameters.
	bool Code = false;
};
void Describe(StructBuilder<CanvasSettings>& type);

struct InterfaceSettings // Of the page on which a game's interface is made.
{
	static constexpr float LeastOutliner = 140, MostOutliner = 800;

	bool Snap = true;       // What is moved, pulled or drawn stops at these:
	bool SnapItems = true;  // the edges and middles of what lies there,
	bool SnapCanvas = true; // those of the Canvases,
	bool SnapGrid = false;  // and lines that are so many units apart.
	float GridStep = 8;
	float OutlinerWidth = 204; // In points.
};
void Describe(StructBuilder<InterfaceSettings>& type);

struct EffectSettings
{
	bool Side = true; // The values of what is chosen.
};
void Describe(StructBuilder<EffectSettings>& type);

struct TerrainSettings // Of the brush of the Terrain Mode.
{
	static constexpr float SmallestSize = 0.5f, LargestSize = 500;

	float Size = 10;            // Metres, from its middle to its edge.
	float Falloff = 0.5f;       // The share of that over which it fades.
	float Strength = 0.5f;      // Of all that changes heights, from 0 to 1,
	float PaintStrength = 0.5f; // and of painting, which wants another one.
	float SmoothScale = 0;      // Bumps narrower than so many metres go. 0: what fits its size.
	float NoiseScale = 20;      // How wide the bumps are that it makes.
};
void Describe(StructBuilder<TerrainSettings>& type);

struct TimelineSettings
{
	bool Clips = true; // The list of them at the left.
	bool Side = true;  // The character and the numbers of the joint at the right.
	bool Snap = true;
	bool SnapFrames = true;
	bool SnapKeys = true;
	bool SnapValues = true;
	float Keys = 150; // How high the keys above the curves are, in points.
};
void Describe(StructBuilder<TimelineSettings>& type);

struct GraphSettings // Of the Animation Graph and the State Machine.
{
	bool GraphSide = true; // The character and what can be set of the part that is chosen.
	bool StatesSide = true;
	bool Parameters = true; // They are unfolded.
};
void Describe(StructBuilder<GraphSettings>& type);

struct WindowPlace // Of the editor's window, in the units of the screen.
{
	int X = 0;
	int Y = 0;
	int Width = 0; // 0: it was never open.
	int Height = 0;
	bool IsMaximized = true;
};
void Describe(StructBuilder<WindowPlace>& type);

struct FolderMark // How a folder looks in the Content Browser.
{
	std::string Folder; // From the project's folder.
	std::string Icon;
	std::string Color; // "#c86432". Empty: grey.
};
void Describe(StructBuilder<FolderMark>& type);

struct KnownProject
{
	std::string Folder; // Its whole path.
	std::string Name;
	std::string LastScene;    // From its folder.
	std::string ExportFolder; // Where its game was exported to the last time, the whole path.
	int64_t Opened = 0;       // The last time, in seconds since 1970. 0: before that was kept.
	std::vector<FolderMark> Marks;
	std::vector<AssetId> Favorites;
	std::vector<AssetId> RecentAssets; // The last one first.

	// A folder has another path now. How it and those in it look goes along.
	void MoveMarks(const std::string& from, const std::string& to);
};
void Describe(StructBuilder<KnownProject>& type);

// A clip in a model's file, which has no place to say so as an .animation has.
struct LockedClip
{
	std::string Folder; // Of its project. Copies of a project have the same clips.
	AssetId Clip;

	bool operator==(const LockedClip&) const = default;
};
void Describe(StructBuilder<LockedClip>& type);

struct Preferences
{
	static constexpr float SlowestFlight = 0.2f, FastestFlight = 500;
	static constexpr size_t MostProjects = 20, MostRecentAssets = 30;

	float InterfaceSize = 1;
	EditMode Mode = EditMode::Selection;
	GizmoTool Tool = GizmoTool::Select;
	GizmoAxes Axes = GizmoAxes::Global;
	GizmoPivot Pivot = GizmoPivot::Median;
	GizmoSnapping Snapping;
	float FlightSpeed = 6;
	ViewportOverlays Overlays;
	PlayMode Play = PlayMode::Viewport;
	bool MutesGames = false;
	NetworkConditions BadNetwork;
	TextEditor ScriptEditor = TextEditor::Automatic;
	std::string ScriptProgram; // Its whole path, for TextEditor::Other.
	float TileSize = 96;
	bool HasTiles = true; // In the Content Browser; else a list.
	float FoldersWidth = 220;
	bool AllLighting = false; // In the panel Lighting; else the few settings that matter most.
	float NamesWidth = 0.4f;  // The share that the names of properties take of their panel.
	WindowPage Page = WindowPage::General;
	std::string PluginPage; // "<plugin>/<Page>": one that a plugin has, instead of Page as long as it is there.
	CanvasSettings Canvas;
	InterfaceSettings Interface;
	EffectSettings Effects;
	TerrainSettings Terrain;
	TimelineSettings Timeline;
	GraphSettings Graph;
	WindowPlace Window;
	std::string Layout;                    // Where the panels are, as Dear ImGui writes it. Empty: as they come.
	std::vector<std::string> ClosedPanels; // Of those that plugins have: "<plugin>/<Panel>". All others are open.
	std::vector<KnownProject> Projects;    // The one that was open last first.
	std::vector<LockedClip> LockedClips;

	// The one in this folder, which is opened now and becomes the first. It is added if it is not there.
	KnownProject& Remember(const std::filesystem::path& folder, const std::string& name);
};
void Describe(StructBuilder<Preferences>& type);

// Those of nobody if there is no such file. What cannot be understood in it is said in the log and left out, because
// nobody should be kept from their work by it.
// `saved`: what SaveChangedPreferences takes for `before` the next time. It is left alone if nothing was read.
Preferences LoadPreferences(const std::filesystem::path& path, Json* saved = nullptr);
Result<void> SavePreferences(const std::filesystem::path& path, const Preferences& preferences);
// Writes only what is not as it was `before`, down to single favorites of a project. Several editors may be open, each
// with all of the settings, and what one of them has set must not be undone by the next one that saves. What nobody can
// read stays there. If that is the whole file, it is kept beside the new one as Editor.json.broken.
Result<void> SaveChangedPreferences(const std::filesystem::path& path, const Json& now, const Json& before);

} // namespace Engine::Editor
