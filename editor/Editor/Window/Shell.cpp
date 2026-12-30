#include "Editor/Window/Shell.h"

#include "Editor/GameInterface/CanvasPaper.h"
#include "Editor/Window/AssetPictures.h"
#include "Editor/Window/BrowserPanel.h"
#include "Editor/Window/CreateMenu.h"
#include "Editor/Window/DetailsPanel.h"
#include "Editor/Window/Effects/EffectsPanel.h"
#include "Editor/Window/GameInterface/InterfacePanel.h"
#include "Editor/Window/LightingPanel.h"
#include "Editor/Window/LogPanels.h"
#include "Editor/Window/Modelling/ModellingPanel.h"
#include "Editor/Window/OutlinerPanel.h"
#include "Editor/Window/PrefabParts.h"
#include "Editor/Window/ShaderEditor/ShaderPanel.h"
#include "Editor/Window/Start/Fulfil.h"
#include "Editor/Window/Terrain/TerrainPanel.h"
#include "Editor/Window/Terrain/TerrainTools.h"
#include "Editor/Window/Tiles/SheetPictures.h"
#include "Editor/Window/Tiles/TileTools.h"
#include "Editor/Window/Tiles/TilesPanel.h"
#include "Editor/Window/ViewportPanel.h"
#include "Editor/Window/Widgets.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Product.h"
#include "Engine/Platform/Folders.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <tuple>

namespace Engine::Editor::Ui
{

namespace
{

constexpr float TitleHeight = 34, StatusHeight = 28;

// In the order of PanelId.
constexpr PanelText s_PanelTexts[s_PanelCount] = {
	{"Viewport", Icon::Perspective, ActionId::Viewport},
	{"Modeling", Icon::ModellingMode, ActionId::Modelling},
	{"Tiles", Icon::Tiles, ActionId::Tiles},
	{"Terrain", Icon::Terrain, ActionId::Terrain},
	{"Outliner", Icon::Outliner, ActionId::Outliner},
	{"Details", Icon::Details, ActionId::Details},
	{"Lighting", Icon::Sun, ActionId::Lighting},
	{"Content Browser", Icon::Browser, ActionId::Browser},
	{"Output Log", Icon::Log, ActionId::Log},
	{"History", Icon::History, ActionId::History},
	{"Shader Editor", Icon::Nodes, ActionId::ShaderEditor},
	{"Timeline", Icon::Animation, ActionId::Timeline},
	{"Animation Graph", Icon::Nodes, ActionId::AnimationGraph},
	{"State Machine", Icon::States, ActionId::StateMachine},
	{"Interface", Icon::Screen, ActionId::Interface},
	{"VFX", Icon::Effect, ActionId::Effects},
};

} // namespace

const PanelText& TextOf(PanelId panel)
{
	return s_PanelTexts[static_cast<size_t>(panel)];
}

ImGuiWindow* WindowOf(PanelId panel)
{
	return ImGui::FindWindowByName(PanelName(TextOf(panel).Name).c_str());
}

// What it takes of a room that is that wide.
float ShareOfModePanels(float width)
{
	return std::clamp(Pixels(326) / std::max(1.0f, width), 0.1f, 0.45f);
}

bool IsSeen(const std::string& name)
{
	const ImGuiWindow* window = ImGui::FindWindowByName(name.c_str());
	return window && window->WasActive && !window->Hidden;
}

const ImGuiDockNode* PlaceOf(const std::string& name)
{
	if (const ImGuiWindow* window = ImGui::FindWindowByName(name.c_str()))
		return window->DockId ? ImGui::DockBuilderGetNode(window->DockId) : nullptr;
	const ImGuiWindowSettings* settings = ImGui::FindWindowSettingsByID(ImHashStr(name.c_str()));
	return settings && settings->DockId ? ImGui::DockBuilderGetNode(settings->DockId) : nullptr;
}

bool IsKnown(const std::string& name)
{
	return ImGui::FindWindowByName(name.c_str()) || ImGui::FindWindowSettingsByID(ImHashStr(name.c_str()));
}

bool IsSeen(PanelId panel)
{
	return IsSeen(PanelName(TextOf(panel).Name));
}

const ImGuiDockNode* PlaceOf(PanelId panel)
{
	return PlaceOf(PanelName(TextOf(panel).Name));
}

namespace
{

// All that are open, down to a question if they were opened in one: that has its own answer to Esc.
bool CloseMenus() // Whether there was one.
{
	const ImVector<ImGuiPopupData>& open = ImGui::GetCurrentContext()->OpenPopupStack;
	int level = open.Size;
	while (level > 0 && !(open[level - 1].Window && (open[level - 1].Window->Flags & ImGuiWindowFlags_Modal)))
		level--;
	if (level == open.Size)
		return false;
	ImGui::ClosePopupToLevel(level, true);
	return true;
}

} // namespace

Shell::Shell(Session& session)
	: m_Workspace(session),
	  m_Projects({.Settings = session.UserPreferences(),
		  .Dialogs = m_Workspace.Dialogs,
		  .ProgramPictures = ProgramFolder() / "Resources/Start",
		  .ProjectPictures = session.ProjectPictures()})
{
	session.BeforeClosing([&session] { KeepPicture(session); });
	const auto put = [&](PanelId id, std::unique_ptr<Panel> panel)
	{ m_Panels[static_cast<size_t>(id)] = std::move(panel); };
	auto viewport = std::make_unique<ViewportPanel>();
	m_Viewport = viewport.get();
	put(PanelId::Viewport, std::move(viewport));
	put(PanelId::Modelling, std::make_unique<ModellingPanel>());
	put(PanelId::Tiles, std::make_unique<TilesPanel>());
	put(PanelId::Terrain, std::make_unique<TerrainPanel>());
	put(PanelId::Outliner, std::make_unique<OutlinerPanel>());
	auto details = std::make_unique<DetailsPanel>(m_Workspace);
	m_Details = details.get();
	put(PanelId::Details, std::move(details));
	put(PanelId::Lighting, std::make_unique<LightingPanel>());
	put(PanelId::Browser, std::make_unique<BrowserPanel>());
	put(PanelId::Log, std::make_unique<LogPanel>());
	put(PanelId::History, std::make_unique<HistoryPanel>());
	auto shaders = std::make_unique<ShaderPanel>(m_Workspace);
	m_Shaders = shaders.get();
	put(PanelId::ShaderEditor, std::move(shaders));
	put(PanelId::Timeline, m_Animation.MakeTimeline());
	put(PanelId::AnimationGraph, m_Animation.MakeGraph());
	put(PanelId::StateMachine, m_Animation.MakeStates());
	auto screens = std::make_unique<InterfacePanel>(m_Workspace);
	m_Interface = screens.get();
	put(PanelId::GameInterface, std::move(screens));
	auto effects = std::make_unique<EffectsPanel>(m_Workspace);
	m_Effects = effects.get();
	put(PanelId::Effects, std::move(effects));
	session.BeforePluginGoes([this] { m_Details->ForgetAsset(); });
	AddActions();
	AddPanelActions();
}

Shell::~Shell()
{
	m_Workspace.Edited.BeforeClosing({});
	m_Workspace.Edited.BeforePluginGoes({});
	TakeIconsFrom(nullptr);
}

void Shell::DrawPictures(nvrhi::ICommandList* commands)
{
	m_Viewport->DrawPicture(m_Workspace, commands);
	m_Shaders->DrawPictures(commands);
	m_Animation.DrawPictures(commands);
	m_Interface->DrawPictures(commands);
	m_Effects->DrawPictures(commands);
	m_Workspace.Sheets().Draw(commands);
	m_PluginPanels.DrawPictures(commands);
	m_Details->DrawPictures(commands);
	m_Workspace.Pictures().Draw(commands);
	if (!m_Pictures)
	{
		m_Pictures = std::make_unique<CardShelf>(commands->getDevice());
		m_Projects.UsePictures(m_Pictures.get());
	}
	m_Pictures->Upload(commands);
}

void Shell::SendToGame(const std::vector<InputEvent>& events, vec2 pixelsPerPoint)
{
	m_ProjectSettings.Hear(events);
	if (!m_Workspace.HasGameInput || !m_Workspace.IsPlaying() || m_Workspace.Edited.IsPaused() || events.empty())
		return;
	m_IsEscapeForGame |= m_Workspace.Edited.Game()->TakesEscape() &&
						 std::ranges::any_of(events, [](const InputEvent& event)
							 { return event.Control == InputControl::Escape && event.Value != 0; });
	const vec2 corner = m_Viewport->Corner() * pixelsPerPoint;
	std::vector<InputEvent> moved = events;
	for (InputEvent& event : moved)
		event.Pointer -= corner;
	static_cast<void>(m_Workspace.Edited.SendInput(moved));
}

// --- the actions ---

void Shell::AddActions()
{
	Workspace& shared = m_Workspace;
	Session& session = shared.Edited;
	Modeller& tools = shared.ModelTools();
	ActionTable& all = shared.Actions;
	const auto isEditing = [&shared] { return shared.IsEditing(); };
	const auto hasSelection = [&shared] { return shared.IsEditing() && !shared.Selected().empty(); };
	const auto select = [&shared](GizmoTool tool) { return [&shared, tool] { shared.Settings().Tool = tool; }; };
	const auto isSelected = [&shared](GizmoTool tool)
	{ return [&shared, tool] { return shared.Settings().Tool == tool; }; };

	all[ActionId::NewScene] = {.Name = "New Scene",
		.Look = Icon::World,
		.Keys = ImGuiMod_Ctrl | ImGuiKey_N,
		.Note = "Creates an empty scene",
		.Run = [&]
		{ WhenSaved([&] { shared.Run("Scene.New", Json::MakeObject({{"DiscardChanges", true}})); }, Leaves::Scene); },
		.Can = isEditing};
	all[ActionId::NewFlatScene] = {.Name = "New 2D Scene",
		.Look = Icon::Picture,
		.Note = "Creates a scene with a camera for 2D",
		.Run =
			[&]
		{
			WhenSaved([&] { shared.Run("Scene.New", Json::MakeObject({{"Start", "Flat"}, {"DiscardChanges", true}})); },
				Leaves::Scene);
		},
		.Can = isEditing};
	all[ActionId::NewProject] = {
		.Name = "New Project...", .Look = Icon::Plus, .Run = [&] { ShowProjects(true); }, .Can = isEditing};
	all[ActionId::OpenProject] = {.Name = "Open Project...",
		.Look = Icon::FolderOpen,
		.Run =
			[&]
		{
			if (const auto folder = shared.Dialogs.AskForFolder("Open a project"))
				OpenProject(*folder);
		},
		.Can = [&] { return shared.IsEditing() && shared.Dialogs.AskForFolder; }};
	all[ActionId::ProjectList] = {
		.Name = "Projects...", .Look = Icon::Folder, .Run = [&] { ShowProjects(); }, .Can = isEditing};
	all[ActionId::Save] = {.Name = "Save",
		.Look = Icon::Save,
		.Keys = ImGuiMod_Ctrl | ImGuiKey_S,
		.Note = "Saves the scene and the project's settings",
		.Run = [&] { Save(); },
		.Can = isEditing};
	all[ActionId::SaveAs] = {.Name = "Save As...",
		.Look = Icon::Copy,
		.Keys = ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_S,
		.Note = "Saves the scene under another name",
		.Run =
			[&]
		{
			m_AfterSaving = {};
			AskForSceneName();
		},
		.Can = isEditing};
	all[ActionId::Export] = {.Name = "Export Game...",
		.Look = Icon::Download,
		.Note = "Creates a folder with the game, which runs without the editor",
		.Run = [&] { m_Export.Ask(shared); },
		.Can = [&] { return shared.IsEditing() && session.Project() != nullptr; }};
	all[ActionId::ProjectSettings] = {.Name = "Project Settings",
		.Look = Icon::Gear,
		.Note = "The start scene, the game's window, input, collision layers, audio, plugins, and your script editor",
		.Run = [this] { m_ProjectSettings.IsOpen = !m_ProjectSettings.IsOpen; },
		.Can = [&session] { return session.Project() != nullptr; },
		.IsOn = [this] { return m_ProjectSettings.IsOpen; }};
	all[ActionId::Exit] = {.Name = "Exit",
		.Look = Icon::Close,
		.Run = [&]
		{
			if (shared.IsPlaying())
				shared.Run("Play.Stop");
			WhenSaved([&] { m_HasEnded = true; });
		}};

	all[ActionId::Undo] = {.Name = "Undo",
		.Look = Icon::Undo,
		.Keys = ImGuiMod_Ctrl | ImGuiKey_Z,
		.Repeats = true,
		.Run =
			[&]
		{
			// A tool in use has steps of its own, and so has a pose without a key.
			if (tools.Undo() || m_Animation.Undo())
				return;
			if (const auto step = shared.Run("Edit.Undo"))
				shared.Say("Undone: " + step->Find("Label")->AsString());
		},
		.Can = [&]
		{ return shared.IsEditing() && (tools.CanUndo() || m_Animation.CanUndo() || session.GetHistory().CanUndo()); }};
	all[ActionId::Redo] = {.Name = "Redo",
		.Look = Icon::Redo,
		.Keys = ImGuiMod_Ctrl | ImGuiKey_Y,
		.OtherKeys = ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z,
		.Repeats = true,
		.Run =
			[&]
		{
			if (tools.Redo())
				return;
			if (const auto step = shared.Run("Edit.Redo"))
				shared.Say("Redone: " + step->Find("Label")->AsString());
		},
		.Can = [&] { return shared.IsEditing() && (tools.CanRedo() || session.GetHistory().CanRedo()); }};
	all[ActionId::Create] = {.Name = "Create",
		.Look = Icon::CreateNew,
		.Keys = ImGuiMod_Shift | ImGuiKey_A,
		.Note = "Adds a light, a camera, a shape or anything else to the scene",
		.IsForScene = true,
		.Run = [] { OpenCreateMenu(); },
		.Can = isEditing};
	all[ActionId::Rename] = {.Name = "Rename",
		.Look = Icon::Rename,
		.Keys = ImGuiKey_F2,
		.IsForScene = true,
		.Run =
			[&]
		{
			const World& world = session.Shown();
			const std::vector<EntityId> selected = shared.Selected();
			const bool isOnScreen = !selected.empty() && InterfaceParts(world).Contains(
															 world.Find(selected.back())); // Each has its own list.
			shared.Show(isOnScreen ? PanelId::GameInterface : PanelId::Outliner);
			shared.WantsToRename = true;
		},
		.Can = hasSelection};
	all[ActionId::Duplicate] = {.Name = "Duplicate",
		.Look = Icon::Duplicate,
		.Keys = ImGuiMod_Ctrl | ImGuiKey_D,
		.IsForScene = true,
		.Run =
			[&]
		{
			if (const auto made =
					shared.Run("Entity.Duplicate", Json::MakeObject({{"Entities", ToJson(shared.Selected())}})))
				shared.Run("Selection.Set", Json::MakeObject({{"Entities", *made->Find("Entities")}}));
		},
		.Can = hasSelection};
	all[ActionId::Delete] = {.Name = "Delete",
		.Look = Icon::Trash,
		.Keys = ImGuiKey_Delete,
		.IsForScene = true,
		.Run =
			[&]
		{
			if (tools.HoldsSomething())
				shared.Say(std::format("Accept or cancel {} first", tools.Text().Name), LogLevel::Warning);
			else
				shared.Run("Entity.Delete", Json::MakeObject({{"Entities", ToJson(shared.Selected())}}));
		},
		.Can = [&tools, hasSelection] { return hasSelection() || tools.HoldsSomething(); }};
	all[ActionId::SelectAll] = {.Name = "Select All",
		.Look = Icon::Select,
		.Keys = ImGuiMod_Ctrl | ImGuiKey_A,
		.IsForScene = true,
		.Run = [&]
		{
			std::vector<EntityId> ids;
			for (const World::OutlineEntry& entry : session.Shown().Outline())
				ids.push_back(session.Shown().IdOf(entry.At));
			shared.Select(std::move(ids));
		}};
	all[ActionId::SelectNothing] = {.Name = "Deselect All",
		.Keys = ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_A,
		.IsForScene = true,
		.Run = [&] { shared.Select({}); }};
	const auto hide = [&](const std::vector<EntityId>& ids, bool isHidden)
	{ shared.Run("View.Hide", Json::MakeObject({{"Entities", ToJson(ids)}, {"IsHidden", isHidden}})); };
	all[ActionId::Hide] = {.Name = "Hide or Show",
		.Look = Icon::Eye,
		.Keys = ImGuiKey_H,
		.Note = "Only in the editor. The game still shows it",
		.IsForScene = true,
		.Run =
			[&, hide]
		{
			const std::vector<EntityId> ids = shared.Selected();
			hide(ids, std::ranges::none_of(ids, [&](EntityId id) { return session.Hidden().contains(id); }));
		},
		.Can = hasSelection};
	all[ActionId::ShowAll] = {.Name = "Show All",
		.Look = Icon::Eye,
		.Keys = ImGuiMod_Alt | ImGuiKey_H,
		.Note = "Shows everything that was hidden",
		.IsForScene = true,
		.Run =
			[&, hide]
		{
			std::vector<EntityId> ids;
			for (const EntityId id : session.Hidden())
				if (session.Scene().Find(id) != Entity::None)
					ids.push_back(id);
			hide(ids, false);
		},
		.Can = [&] { return shared.IsEditing() && !session.Hidden().empty(); }};

	const auto mode = [&](ActionId id, const char* name, Icon look, ImGuiKey key, EditMode which, const char* note)
	{
		all[id] = {.Name = name,
			.Look = look,
			.Keys = ImGuiMod_Shift | key,
			.Note = note,
			.Run = [&, which] { SetMode(which); },
			.Can = isEditing,
			.IsOn = [&, which] { return shared.Settings().Mode == which; }};
	};
	mode(ActionId::SelectionMode, "Selection Mode", Icon::SelectionMode, ImGuiKey_1, EditMode::Selection,
		"Click items to select, move and change them");
	mode(ActionId::ModellingMode, "Modeling Mode", Icon::ModellingMode, ImGuiKey_5, EditMode::Modelling,
		"Tools for making shapes and meshes");
	mode(ActionId::TilesMode, "Tile Mode", Icon::Tiles, ImGuiKey_4, EditMode::Tiles, "Paint 2D levels with tiles");
	mode(ActionId::TerrainMode, "Terrain Mode", Icon::Terrain, ImGuiKey_2, EditMode::Terrain,
		"Sculpt and paint terrain");
	all[ActionId::TerrainMode].Can = [&] { return shared.IsEditing() && shared.TerrainPainter().CanBeUsed(); };

	const auto tool = [&](ActionId id, const char* name, Icon look, ImGuiKey key, GizmoTool which, const char* note)
	{
		all[id] = {.Name = name,
			.Look = look,
			.Keys = key,
			.Note = note,
			.IsForScene = true,
			.Run = select(which),
			.Can = // Elsewhere their keys and their place are taken.
			[&shared] { return shared.ModeNow() != EditMode::Tiles && shared.ModeNow() != EditMode::Terrain; },
			.IsOn = isSelected(which)};
	};
	tool(ActionId::SelectTool, "Select", Icon::Select, ImGuiKey_Q, GizmoTool::Select, "Click an item to select it");
	tool(ActionId::MoveTool, "Move", Icon::Move, ImGuiKey_W, GizmoTool::Move,
		"Drag an arrow, or a square between two arrows");
	tool(ActionId::RotateTool, "Rotate", Icon::Rotate, ImGuiKey_E, GizmoTool::Rotate, "Drag a ring");
	tool(ActionId::ScaleTool, "Scale", Icon::Scale, ImGuiKey_R, GizmoTool::Scale,
		"Drag a cube, or the one in the center to scale evenly");
	all[ActionId::SwitchAxes] = {.Name = "Global or Local Axes",
		.Look = Icon::Globe,
		.Keys = ImGuiMod_Ctrl | ImGuiKey_GraveAccent,
		.Note = "The direction of the gizmo's handles",
		.IsForScene = true,
		.Run = [&]
		{
			GizmoAxes& axes = shared.Settings().Axes;
			axes = axes == GizmoAxes::Global ? GizmoAxes::Local : GizmoAxes::Global;
		}};
	all[ActionId::Snap] = {.Name = "Snapping",
		.Look = Icon::Magnet,
		.Note = "Moves in fixed steps. Hold Ctrl while dragging to switch it temporarily",
		.IsForScene = true,
		.Run =
			[&]
		{
			GizmoSnapping& snapping = shared.Settings().Snapping;
			const bool isOn = snapping.MovesInSteps || snapping.RotatesInSteps || snapping.ScalesInSteps;
			snapping.MovesInSteps = snapping.RotatesInSteps = snapping.ScalesInSteps = !isOn;
		},
		.IsOn =
			[&]
		{
			const GizmoSnapping& snapping = shared.Settings().Snapping;
			return snapping.MovesInSteps || snapping.RotatesInSteps || snapping.ScalesInSteps;
		}};
	all[ActionId::FrameSelected] = {.Name = "Frame Selected",
		.Look = Icon::Target,
		.Keys = ImGuiKey_F,
		.Note = "Moves the camera to show the whole selection",
		.IsForScene = true,
		.Run = [&] { m_Viewport->Frame(shared, shared.Selected()); },
		.Can = [&] { return !shared.Selected().empty(); }};
	all[ActionId::FrameAll] = {.Name = "Frame All",
		.Look = Icon::FrameAll,
		.Keys = ImGuiMod_Shift | ImGuiKey_F,
		.Note = "Moves the camera to show the whole scene",
		.IsForScene = true,
		.Run = [&] { m_Viewport->Frame(shared, {}); }};
	all[ActionId::Orthographic] = {.Name = "Orthographic",
		.Look = Icon::Orthographic,
		.Keys = ImGuiKey_Keypad5,
		.Note = "No perspective: distant objects look as large as near ones",
		.IsForScene = true,
		.Run = [&] { session.View().IsOrthographic = !session.View().IsOrthographic; },
		.IsOn = [&] { return session.View().IsOrthographic; }};
	all[ActionId::Handles] = {.Name = "Icons, Gizmos and Outlines",
		.Look = Icon::Show,
		.Keys = ImGuiKey_G,
		.IsForScene = true,
		.Run = [&] { shared.Settings().Overlays.Handles = !shared.Settings().Overlays.Handles; },
		.IsOn = [&] { return shared.Settings().Overlays.Handles; }};

	const auto play = [&](PlayMode mode)
	{
		if (shared.IsPlaying())
		{
			shared.Run(session.IsPaused() ? "Play.Resume" : "Play.Stop");
			return;
		}
		shared.Played = mode;
		tools.Begin(ToolId::None); // What is ready is there in the game.
		if (shared.Run("Play.Start", Json::MakeObject({{"Seed", 0}})))
		{
			shared.Show(PanelId::Viewport);
			shared.HasGameInput = mode == PlayMode::Viewport;
			shared.Frame.WantsGameWindow = mode == PlayMode::Window;
		}
	};
	all[ActionId::Play] = {.Name = "Play",
		.Look = Icon::Play,
		.Keys = ImGuiMod_Alt | ImGuiKey_P,
		.Note = "Press again to stop",
		.Run = [&, play] { play(shared.Settings().Play); }};
	all[ActionId::Simulate] = {.Name = "Simulate",
		.Look = Icon::Eye,
		.Keys = ImGuiMod_Alt | ImGuiKey_S,
		.Note = "Runs the game without a player, so you can fly around in it",
		.Run = [play] { play(PlayMode::Simulate); },
		.Can = isEditing};
	all[ActionId::Pause] = {.Name = "Pause",
		.Look = Icon::Pause,
		.Keys = ImGuiKey_Pause,
		.Run = [&] { shared.Run(session.IsPaused() ? "Play.Resume" : "Play.Pause"); },
		.Can = [&] { return shared.IsPlaying(); },
		.IsOn = [&] { return session.IsPaused(); }};
	all[ActionId::Step] = {.Name = "Step One Frame",
		.Look = Icon::Step,
		.Keys = ImGuiKey_F10,
		.Note = "Then pauses again",
		.Repeats = true,
		.Run = [&] { shared.Run("Play.Step"); },
		.Can = [&] { return shared.IsPlaying(); }};
	all[ActionId::Stop] = {.Name = "Stop",
		.Look = Icon::Stop,
		.Keys = ImGuiKey_Escape,
		.Note = "Restores the scene to how it was before playing",
		.Run = [&] { shared.Run("Play.Stop"); },
		.Can = [&] { return shared.IsPlaying(); }};
	all[ActionId::PlaySounds] = {.Name = "Play with Sound",
		.Look = Icon::Sound,
		.Note = "Off: a game that runs in the editor is silent",
		.Run =
			[&]
		{
			shared.Settings().MutesGames = !shared.Settings().MutesGames;
			// At once, because a game that is played next may bring the editor down. If it fails, the window tries
			// again with all the other settings, and tells why.
			std::ignore = shared.Edited.SavePreferences();
		},
		.IsOn = [&] { return !shared.Settings().MutesGames; }};
}

void Shell::AddPanelActions()
{
	ActionTable& all = m_Workspace.Actions;
	const auto panel = [&](PanelId id, ImGuiKeyChord keys, const char* note)
	{
		const PanelText& text = TextOf(id);
		all[text.Shown] = {.Name = text.Name,
			.Look = text.Look,
			.Keys = keys,
			.Note = note,
			.Run =
				[this, id]
			{
				bool& isOpen = m_Workspace.IsOpen[static_cast<size_t>(id)];
				if (isOpen && IsSeen(id))
					isOpen = false;
				else
					m_Workspace.Show(id);
			},
			.IsOn = [this, id] { return m_Workspace.IsOpen[static_cast<size_t>(id)] && !m_Pages.IsAway(id); }};
	};
	panel(PanelId::Viewport, 0, "The scene");
	panel(PanelId::Modelling, 0, "The tools of the Modeling Mode");
	all[ActionId::Modelling].Can = [this] { return m_Workspace.ModeNow() == EditMode::Modelling; };
	panel(PanelId::Tiles, 0, "Which tiles to paint in the Tile Mode, and on which map");
	all[ActionId::Tiles].Can = [this] { return m_Workspace.ModeNow() == EditMode::Tiles; };
	panel(PanelId::Terrain, 0, "The tools and the layers of the Terrain Mode");
	all[ActionId::Terrain].Can = [this] { return m_Workspace.ModeNow() == EditMode::Terrain; };
	panel(PanelId::Outliner, 0, "All items in the scene, as a tree");
	panel(PanelId::Details, ImGuiKey_F4, "The properties of the selection");
	panel(PanelId::Lighting, ImGuiMod_Ctrl | ImGuiKey_L, "Sun, sky, weather and image settings");
	panel(PanelId::Browser, ImGuiMod_Ctrl | ImGuiKey_Space, "The project's files");
	panel(PanelId::Log, 0, "Messages from the editor and the game");
	panel(PanelId::History, 0, "The changes you made. Click one to go back to it");
	panel(PanelId::ShaderEditor, ImGuiMod_Shift | ImGuiKey_F3, "Materials made of nodes");
	panel(PanelId::Timeline, ImGuiMod_Shift | ImGuiKey_F12, "The keys and curves of an animation");
	panel(PanelId::AnimationGraph, 0, "How a character's clips are blended, as nodes");
	panel(PanelId::StateMachine, 0, "A character's states, and the transitions between them");
	panel(PanelId::GameInterface, ImGuiMod_Shift | ImGuiKey_F4,
		"Menus, bars and texts of the game, designed on a canvas");
	panel(PanelId::Effects, ImGuiMod_Shift | ImGuiKey_F5, "Fire, smoke, sparks: effects made of particles");

	const auto resize = [this](float times)
	{
		float& size = m_Workspace.Settings().InterfaceSize;
		size = times == 0 ? 1 : std::clamp(std::round(size * times * 20) / 20, 0.5f, 3.0f);
	};
	all[ActionId::Larger] = {.Name = "Zoom In",
		.Look = Icon::Plus,
		.Keys = ImGuiMod_Ctrl | ImGuiKey_Equal,
		.OtherKeys = ImGuiMod_Ctrl | ImGuiKey_KeypadAdd,
		.Repeats = true,
		.Run = [resize] { resize(1.1f); }};
	all[ActionId::Smaller] = {.Name = "Zoom Out",
		.Look = Icon::Minus,
		.Keys = ImGuiMod_Ctrl | ImGuiKey_Minus,
		.OtherKeys = ImGuiMod_Ctrl | ImGuiKey_KeypadSubtract,
		.Repeats = true,
		.Run = [resize] { resize(1 / 1.1f); }};
	all[ActionId::PlainSize] = {
		.Name = "Reset Zoom", .Look = Icon::Reset, .Keys = ImGuiMod_Ctrl | ImGuiKey_0, .Run = [resize] { resize(0); }};
	all[ActionId::ResetLayout] = {.Name = "Reset Layout",
		.Look = Icon::Reset,
		.Note = "Puts all panels back in their default positions",
		.Run = [this] { m_WantsDefaultLayout = true; }};
	all[ActionId::Keys] = {.Name = "Keys and Mouse",
		.Look = Icon::Keys,
		.Keys = ImGuiKey_F1,
		.Run = [this] { m_IsKeysWindowOpen = !m_IsKeysWindowOpen; },
		.IsOn = [this] { return m_IsKeysWindowOpen; }};
	all[ActionId::About] = {.Name = "About", .Look = Icon::Info, .Run = [this] { m_IsAboutOpen = true; }};
}

void Shell::UpdateActions()
{
	const ImGuiIO& io = ImGui::GetIO();
	Workspace& shared = m_Workspace;
	const bool hadInput = shared.HasGameInput;
	if (!shared.IsPlaying() || shared.Played != PlayMode::Viewport || !shared.Frame.IsActive)
		shared.HasGameInput = false;
	if (hadInput && !shared.HasGameInput && shared.Edited.Game())
		shared.Edited.Game()->ReleaseInput();
	if (shared.HasGameInput)
	{
		// The way out of the game is all that is left to the editor. The game's own menus come first.
		if ((ImGui::IsKeyPressed(ImGuiKey_Escape, false) && !std::exchange(m_IsEscapeForGame, false)) ||
			ImGui::IsKeyChordPressed(ImGuiMod_Shift | ImGuiKey_F1))
		{
			shared.HasGameInput = false;
			shared.Edited.Game()->ReleaseInput();
		}
		// The right one is AltGr on many keyboards, which writes letters.
		else if (ImGui::IsKeyChordPressed(ImGuiMod_Alt | ImGuiKey_P) &&
				 !(ImGui::IsKeyDown(ImGuiKey_RightAlt) && shared.Edited.Game()->Interface().Focused() != Entity::None))
			shared.Run("Play.Stop");
		return;
	}
	m_IsEscapeForGame = false;
	const bool isPopupOpen = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
	// The key is used up then, or the panel below would also let go of what is selected there.
	if (isPopupOpen && !io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_Escape, false) && CloseMenus())
		ImGui::SetKeyOwner(ImGuiKey_Escape, ImGui::GetID("menus"), ImGuiInputFlags_LockThisFrame);
	// While something is dragged Esc ends that, and nothing else.
	if (io.WantTextInput || shared.IsFlying || isPopupOpen || ImGui::GetDragDropPayload())
		return;
	if (shared.ModelTools().UseKeys() || ImGui::IsMouseDown(0) || ImGui::IsMouseReleased(0) ||
		shared.TilePainter().UseKeys() || shared.TerrainPainter().UseKeys())
		return;
	shared.Actions.ReadKeys(m_KeysAreForScene);
}

bool Shell::DoesGameHoldPointer() const
{
	return m_Workspace.HasGameInput && m_Workspace.IsPlaying() && !m_Workspace.Edited.IsPaused() &&
		   m_Workspace.Edited.Game()->HoldsPointer();
}

void Shell::SetMode(EditMode mode)
{
	Workspace& shared = m_Workspace;
	shared.ModelTools().Begin(ToolId::None);
	shared.Settings().Mode = mode;
	if (mode == EditMode::Modelling)
		shared.IsOpen[static_cast<size_t>(PanelId::Modelling)] = true;
	if (mode == EditMode::Tiles)
		shared.IsOpen[static_cast<size_t>(PanelId::Tiles)] = true;
	if (mode == EditMode::Terrain)
		shared.IsOpen[static_cast<size_t>(PanelId::Terrain)] = true;
}

// --- the frame ---

void Shell::Draw()
{
	Workspace& shared = m_Workspace;
	TakeIconsFrom(&shared.Edited.ForWindow());
	shared.IsAwake = false;
	shared.LongestRest = std::numeric_limits<double>::infinity();
	shared.Frame.WantsPointer = false;
	if (!m_IsLayoutLoaded)
	{
		m_IsLayoutLoaded = true;
		const std::string& layout = shared.Settings().Layout;
		if (!layout.empty())
			ImGui::LoadIniSettingsFromMemory(layout.data(), layout.size());
	}
	if (std::exchange(shared.Frame.WasAskedToClose, false))
		shared.Actions.Run(ActionId::Exit);
	shared.ModelTools().Update();
	shared.TilePainter().Update();
	shared.TerrainPainter().Update();
	UpdateActions();
	if (DoesGameHoldPointer())
		shared.Frame.WantsPointer = true;
	for (const auto& panel : m_Panels)
		panel->Update(shared);

	const ImGuiViewport* screen = ImGui::GetMainViewport();
	ImGui::SetNextWindowPos(screen->Pos);
	ImGui::SetNextWindowSize(screen->Size);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(0, 0));
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, // The height of the menus.
		ImVec2(Pixels(8), std::floor((Pixels(TitleHeight) - ImGui::GetTextLineHeight()) / 2)));
	ImGui::PushStyleColor(ImGuiCol_WindowBg, s_Colors.Shell);
	ImGui::Begin("##shell", nullptr,
		ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
			ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavFocus |
			ImGuiWindowFlags_MenuBar | ImGuiWindowFlags_NoScrollWithMouse);
	ImGui::PopStyleColor();
	ImGui::PopStyleVar(4);
	ImGui::PushClipRect(screen->Pos, {screen->Pos.x + screen->Size.x, screen->Pos.y + screen->Size.y}, false);
	DrawTitle();
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
	DrawToolbar();
	DrawStatusBar();
	ImGui::PopStyleVar();
	ImGui::PopClipRect();

	const float above = Pixels(TitleHeight) + BarHeight() + Pixels(2);
	const ImVec2 room(screen->Size.x, std::max(Pixels(60), screen->Size.y - above - Pixels(StatusHeight)));
	ImGui::SetCursorScreenPos({screen->Pos.x, screen->Pos.y + above});
	const ImGuiID space = ImGui::GetID("panels");
	if (std::exchange(m_WantsDefaultLayout, false) || !ImGui::DockBuilderGetNode(space))
		DefaultLayout(space, room);
	PlaceModePanels();
	ImGui::DockSpace(space, room, ImGuiDockNodeFlags_NoCloseButton | ImGuiDockNodeFlags_NoWindowMenuButton);
	ImGui::End();

	DrawPanels();
	m_PluginPanels.Draw();
	DrawCreateMenu(shared);
	DrawKeysWindow();
	m_ProjectSettings.Draw(shared);
	DrawAbout();
	DrawQuestions();
	FollowUse();
	FollowProject();
	if (ImGui::GetIO().WantSaveIniSettings)
		KeepLayout();
	shared.Edited.Baking().Hold(ImGui::IsAnyMouseDown());
	if (shared.Edited.Baking().IsRunning() && !shared.Edited.Baking().IsWaiting()) // It goes on with each picture.
		shared.StayAwake();
	if (shared.IsPlaying() && !shared.Edited.IsPaused())
		shared.StayAwake();
	if (shared.Frame.WantsPointer || ImGui::GetIO().WantTextInput || IsSettling())
		shared.StayAwake();
	// To the interface a held pointer stays where it was, and after a click on Play that is on Pause. No shot may press
	// it. This is the last thing in a picture, because the next one begins with finding what the mouse is on.
	ImGuiConfigFlags& flags = ImGui::GetIO().ConfigFlags;
	flags = DoesGameHoldPointer() ? flags | ImGuiConfigFlags_NoMouse : flags & ~ImGuiConfigFlags_NoMouse;
}

void Shell::DefaultLayout(ImGuiID space, ImVec2 size)
{
	m_Workspace.Settings().ClosedPanels.clear();
	ImGui::DockBuilderRemoveNode(space);
	ImGui::DockBuilderAddNode(space, ImGuiDockNodeFlags_DockSpace);
	ImGui::DockBuilderSetNodeSize(space, size);
	const float right = std::clamp(Pixels(388) / std::max(1.0f, size.x), 0.2f, 0.42f),
				below = std::clamp(Pixels(292) / std::max(1.0f, size.y), 0.22f, 0.42f);
	ImGuiID middle = space, side = 0, bottom = 0, lowerSide = 0, left = 0;
	ImGui::DockBuilderSplitNode(middle, ImGuiDir_Right, right, &side, &middle);
	ImGui::DockBuilderSplitNode(middle, ImGuiDir_Down, below, &bottom, &middle);
	ImGui::DockBuilderSplitNode(side, ImGuiDir_Down, 0.66f, &lowerSide, &side);
	// As long as it is not seen, the viewport has its room.
	ImGui::DockBuilderSplitNode(middle, ImGuiDir_Left, ShareOfModePanels(size.x * (1 - right)), &left, &middle);
	const auto dock = [&](PanelId panel, ImGuiID node)
	{
		ImGui::DockBuilderDockWindow(PanelName(TextOf(panel).Name).c_str(), node);
		m_Workspace.IsOpen[static_cast<size_t>(panel)] = true;
	};
	dock(PanelId::Viewport, middle);
	dock(PanelId::Modelling, left);
	dock(PanelId::Tiles, left);
	dock(PanelId::Terrain, left);
	dock(PanelId::Outliner, side);
	dock(PanelId::Details, lowerSide);
	dock(PanelId::Lighting, lowerSide);
	m_PluginPanels.DockAll(lowerSide, bottom);
	dock(PanelId::Browser, bottom);
	dock(PanelId::Log, bottom);
	dock(PanelId::History, bottom);
	dock(PanelId::ShaderEditor, bottom);
	dock(PanelId::Timeline, bottom);
	dock(PanelId::AnimationGraph, bottom);
	dock(PanelId::StateMachine, bottom);
	dock(PanelId::GameInterface, bottom);
	dock(PanelId::Effects, bottom);
	m_Pages.Reset();
	ImGui::DockBuilderFinish(space);
	// Each new window takes the front of its place, so once they are there the first ones are brought back.
	m_ToFrontLater = {{PanelId::Browser}, {PanelId::Details}, {PanelId::Viewport}};
	m_Settling = 2;
}

// Layouts from before there was such a panel have no place for it: then it gets that of another mode, whose panel is
// never seen at the same time, or one at the left of the viewport.
void Shell::PlaceModePanels()
{
	constexpr PanelId panels[] = {PanelId::Modelling, PanelId::Tiles, PanelId::Terrain};
	const auto nameOf = [](PanelId panel) { return PanelName(TextOf(panel).Name); };
	const auto settingsOf = [&](PanelId panel)
	{ return ImGui::FindWindowSettingsByID(ImHashStr(nameOf(panel).c_str())); };
	const auto nodeOf = [&](PanelId panel) // At the start there are no windows yet, only what the layout says of them.
	{
		const ImGuiWindow* window = WindowOf(panel);
		const ImGuiWindowSettings* settings = window ? nullptr : settingsOf(panel);
		const ImGuiID id = window ? window->DockId : settings ? settings->DockId : 0;
		return id ? ImGui::DockBuilderGetNode(id) : nullptr;
	};
	for (const PanelId panel : panels)
	{
		if (!IsPanelThere(panel) || WindowOf(panel) || settingsOf(panel))
			continue;
		ImGuiID place = 0;
		for (const PanelId other : panels)
			if (const ImGuiDockNode* node = nodeOf(other))
				place = node->ID;
		if (const ImGuiDockNode* view = place ? nullptr : nodeOf(PanelId::Viewport))
			ImGui::DockBuilderSplitNode(view->ID, ImGuiDir_Left, ShareOfModePanels(view->Size.x), &place, nullptr);
		if (place)
			ImGui::DockBuilderDockWindow(nameOf(panel).c_str(), place);
	}
}

bool Shell::IsPanelThere(PanelId panel) const
{
	const EditMode mode = m_Workspace.ModeNow();
	return m_Workspace.IsOpen[static_cast<size_t>(panel)] &&
		   (panel != PanelId::Modelling || mode == EditMode::Modelling) &&
		   (panel != PanelId::Tiles || mode == EditMode::Tiles) &&
		   (panel != PanelId::Terrain || mode == EditMode::Terrain);
}

void Shell::KeepLayout()
{
	if (!m_IsLayoutLoaded) // Nothing was drawn yet.
		return;
	size_t size = 0;
	const char* text = ImGui::SaveIniSettingsToMemory(&size);
	m_Workspace.Settings().Layout.assign(text, size);
	// ImGui remembers where a panel was docked even after it was closed.
	auto& closed = m_Workspace.Settings().ClosedPanels;
	for (size_t i = 0; i < s_PanelCount; i++)
	{
		const char* name = s_PanelTexts[i].Name;
		if (m_Workspace.IsOpen[i])
			std::erase(closed, name);
		else if (std::ranges::find(closed, name) == closed.end())
			closed.emplace_back(name);
	}
	ImGui::GetIO().WantSaveIniSettings = false;
}

void Shell::DrawPanels()
{
	Workspace& shared = m_Workspace;
	m_Pages.Update();
	if (std::optional<PanelKey> returned = m_Pages.TakeReturned())
	{
		m_ToFrontLater = {std::move(*returned)};
		m_Settling = 2;
	}
	if (m_Settling > 0)
		m_Settling--;
	else if (!shared.ToFront && shared.PluginToFront.empty() && !m_ToFrontLater.empty())
	{
		const PanelKey first = std::move(m_ToFrontLater.front());
		m_ToFrontLater.erase(m_ToFrontLater.begin());
		if (first.OfPlugin.empty())
			shared.ToFront = first.Own;
		else
			shared.PluginToFront = first.OfPlugin;
	}
	const std::optional<PanelId> toFront = std::exchange(shared.ToFront, {});
	for (size_t i = 0; i < s_PanelCount; i++)
	{
		if (!IsPanelThere(static_cast<PanelId>(i)) || m_Pages.IsAway(static_cast<PanelId>(i)))
			continue;
		const PanelText& text = s_PanelTexts[i];
		const bool isViewport = static_cast<PanelId>(i) == PanelId::Viewport;
		ImGui::SetNextWindowSize({Pixels(420), Pixels(480)}, ImGuiCond_FirstUseEver);
		if (toFront == static_cast<PanelId>(i))
			ImGui::SetNextWindowFocus();
		if (isViewport)
		{
			ImGuiWindowClass alone; // It needs no tab as long as there is nothing else in its place.
			alone.DockNodeFlagsOverrideSet = ImGuiDockNodeFlags_AutoHideTabBar;
			ImGui::SetNextWindowClass(&alone);
		}
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
		const bool hasOwnMouse = isViewport || static_cast<PanelId>(i) >= PanelId::ShaderEditor;
		const ImGuiWindowFlags flags = hasOwnMouse ? ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
														 ImGuiWindowFlags_NoNavInputs
												   : ImGuiWindowFlags_None;
		const bool isSeen =
			ImGui::Begin(PanelName(text.Name).c_str(), &shared.IsOpen[i], flags | ImGuiWindowFlags_NoCollapse);
		ImGui::PopStyleVar();
		PanelIcon(text.Look);
		if (isSeen)
			m_Panels[i]->Draw(shared);
		if (ImGui::GetCurrentWindowRead()->DC.IsSetPos)
			ImGui::Dummy({0, 0}); // Dear ImGui wants something where the cursor was put last.
		ImGui::End();
	}
}

// Whose keys count: those of the panel that was used last. A menu or a button of the frame is no other place.
void Shell::FollowUse()
{
	const ImGuiContext& context = *ImGui::GetCurrentContext();
	const ImGuiWindow* window = context.NavWindow ? context.NavWindow->RootWindow : nullptr;
	if (!window)
		return;
	for (size_t i = 0; i < s_PanelCount; i++)
		if (window == WindowOf(static_cast<PanelId>(i)))
			m_Workspace.InUse = static_cast<PanelId>(i);
	// Del in there must not reach what is selected in a panel.
	if (window == ImGui::FindWindowByName(ProjectSettingsWindow::Name().c_str()) || m_PluginPanels.IsOne(window))
		m_Workspace.InUse = PanelId::Count;
	// Neither is that what Del is about while Details shows a file.
	m_KeysAreForScene = m_Workspace.InUse < PanelId::Browser &&
						!(m_Workspace.InUse == PanelId::Details && m_Workspace.IsAssetInDetails);
}

// --- the title row ---

void Shell::DrawTitle()
{
	ImGuiWindow* window = ImGui::GetCurrentWindow();
	ImDrawList* list = window->DrawList;
	Workspace& shared = m_Workspace;
	WindowFrame& frame = shared.Frame;
	const float height = Pixels(TitleHeight), left = window->Pos.x, top = window->Pos.y, right = left + window->Size.x;
	frame.TitleHoles.clear();
	frame.TitleHeight = frame.HasOwnTitle ? height : 0;
	frame.MaximizeButton = {};
	list->AddRectFilled({left, top}, {right, top + height}, s_Colors.Panel);
	list->AddRectFilled({left, top + height - 1}, {right, top + height}, s_Colors.Shell);
	const float end = frame.HasOwnTitle ? right - 3 * Pixels(46) : right;
	if (frame.HasOwnTitle)
		DrawTitleButtons(end);

	const float begin = left + Pixels(4);
	float after = begin;
	ImGui::SetCursorScreenPos({begin, top});
	ImGui::PushStyleVar(
		ImGuiStyleVar_FramePadding, ImVec2(Pixels(8), std::floor((height - ImGui::GetTextLineHeight()) / 2)));
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(Pixels(16), 0));
	if (ImGui::BeginMenuBar())
	{
		window->DC.CursorPos.x = begin + Pixels(6);
		ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(Pixels(8), Pixels(4)));
		DrawMenus();
		ImGui::PopStyleVar();
		after = window->DC.CursorPos.x;
		ImGui::EndMenuBar();
	}
	ImGui::PopStyleVar(2);
	frame.TitleHoles.push_back({begin, top, after, top + height});
	if (ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
		frame.TitleHoles.push_back({left, top, right, top + height}); // A click closes it.

	// The project's name, over the play controls. The scene's is in the toolbar.
	const std::string project = shared.Edited.Project() ? shared.Edited.Project()->Name : ProductName;
	frame.Title = std::format("{}{} - {}", shared.Edited.IsModified() ? "*" : "", NameOfScene(), project);
	const float middle = m_PlayMiddle > 0 ? m_PlayMiddle : (left + right) / 2, width = TextWidth(project),
				x = std::max(after + Pixels(10), std::floor(middle - width / 2));
	if (x + width < end - Pixels(8))
		TextIn(list, {x, top}, {end, top + height}, project, s_Colors.Text);
}

void Shell::DrawTitleButtons(float left)
{
	ImGuiWindow* window = ImGui::GetCurrentWindow();
	ImDrawList* list = window->DrawList;
	WindowFrame& frame = m_Workspace.Frame;
	const float width = Pixels(46), height = Pixels(TitleHeight), top = window->Pos.y;
	constexpr const char* ids[] = {"##minimize", "##maximize", "##close"};
	bool* const wishes[] = {&frame.WantsToMinimize, &frame.WantsToMaximize, &frame.WasAskedToClose};
	for (int i = 0; i < 3; i++)
	{
		const ImVec2 low(left + float(i) * width, top), high(low.x + width, top + height);
		ImGui::SetCursorScreenPos(low);
		if (ImGui::InvisibleButton(ids[i], {width, height}))
			*wishes[i] = true;
		const bool isHovered = ImGui::IsItemHovered(), isClose = i == 2;
		if (isHovered)
			list->AddRectFilled(low, high, isClose ? IM_COL32(196, 43, 28, 255) : IM_COL32(255, 255, 255, 24));
		const ImU32 ink = isHovered && isClose ? IM_COL32_WHITE : frame.IsActive ? s_Colors.Text : s_Colors.Dim;
		const float size = Pixels(10), line = std::max(1.0f, std::floor(ThemeScale())),
					x = std::floor(low.x + (width - size) / 2) + 0.5f,
					y = std::floor(low.y + (height - size) / 2) + 0.5f;
		if (i == 0)
			list->AddLine({x, y + size / 2}, {x + size, y + size / 2}, ink, line);
		if (i == 1 && !frame.IsMaximized)
			list->AddRect({x - 0.5f, y - 0.5f}, {x + size, y + size}, ink, Pixels(1), line);
		if (i == 1 && frame.IsMaximized)
		{
			const float off = std::floor(size * 0.22f);
			list->AddRect({x - 0.5f, y + off}, {x + size - off, y + size + 0.5f}, ink, Pixels(1), line);
			for (const ImVec2 point : {ImVec2(x + off, y + off - 1), ImVec2(x + off, y), ImVec2(x + size, y),
					 ImVec2(x + size, y + size - off), ImVec2(x + size - off + 1, y + size - off)})
				list->PathLineTo(point);
			list->PathStroke(ink, line);
		}
		if (isClose)
		{
			list->AddLine({x, y}, {x + size, y + size}, ink, line);
			list->AddLine({x + size, y}, {x, y + size}, ink, line);
		}
		if (i == 1)
			frame.MaximizeButton = {low.x, low.y, high.x, high.y};
		else
			frame.TitleHoles.push_back({low.x, low.y, high.x, high.y});
	}
}

void Shell::DrawMenus()
{
	Workspace& shared = m_Workspace;
	const ActionTable& actions = shared.Actions;
	const auto items = [&](std::initializer_list<ActionId> ids)
	{
		for (const ActionId id : ids)
			actions.MenuItem(id);
	};
	if (BeginMenu("File"))
	{
		items({ActionId::NewScene, ActionId::NewFlatScene});
		if (BeginMenu("Open Scene", Icon::World, shared.IsEditing() && shared.Edited.Project()))
		{
			const std::string open =
				shared.Edited.ScenePath().empty() ? "" : shared.Edited.NameFile(shared.Edited.ScenePath());
			const std::vector<std::string> scenes = FindScenes(shared.Edited.ProjectFolder());
			for (const std::string& scene : scenes)
				if (MenuItem(scene.c_str(), Icon::None, nullptr, scene == open) && scene != open)
					OpenScene(scene);
			if (scenes.empty())
				ImGui::TextDisabled("No scenes yet");
			EndMenu();
		}
		ImGui::Separator();
		items({ActionId::NewProject, ActionId::OpenProject, ActionId::ProjectList});
		if (BeginMenu("Open Recent", Icon::Clock, shared.IsEditing() && !shared.Settings().Projects.empty()))
		{
			for (const KnownProject& project : shared.Settings().Projects)
				if (MenuItem(std::format("{}##{}", project.Name, project.Folder).c_str(), Icon::None, nullptr,
						shared.Edited.Project() && &project == shared.Known()))
				{
					OpenProject(PathFromUtf8(project.Folder));
					break;
				}
			EndMenu();
		}
		ImGui::Separator();
		items({ActionId::Save, ActionId::SaveAs});
		ImGui::Separator();
		items({ActionId::Export});
		ImGui::Separator();
		items({ActionId::Exit});
		EndMenu();
	}
	if (BeginMenu("Edit"))
	{
		const History& history = shared.Edited.GetHistory();
		const auto named = [&](const char* what, bool isThere, size_t step)
		{ return isThere ? std::format("{} {}###{}", what, history.Steps()[step].Label, what) : std::string(what); };
		actions.MenuItem(ActionId::Undo, named("Undo", history.CanUndo(), history.Position() - 1).c_str());
		actions.MenuItem(ActionId::Redo, named("Redo", history.CanRedo(), history.Position()).c_str());
		ImGui::Separator();
		if (BeginMenu("Create###create", Icon::CreateNew, actions.Can(ActionId::Create)))
		{
			CreateItems(shared);
			EndMenu();
		}
		ImGui::Separator();
		items({ActionId::Rename, ActionId::Duplicate, ActionId::Delete, ActionId::Hide, ActionId::ShowAll});
		if (const std::function<void()> chosen = PrefabMenu(shared))
			chosen();
		ImGui::Separator();
		items({ActionId::SelectAll, ActionId::SelectNothing});
		ImGui::Separator();
		items({ActionId::ProjectSettings});
		EndMenu();
	}
	if (BeginMenu("Window"))
	{
		for (const PanelText& panel : s_PanelTexts)
			actions.MenuItem(panel.Shown);
		m_PluginPanels.DrawMenuItems();
		ImGui::Separator();
		if (BeginMenu("Interface Size", Icon::Scale))
		{
			ImGui::PushItemFlag(ImGuiItemFlags_AutoClosePopups, false);
			items({ActionId::Larger, ActionId::Smaller, ActionId::PlainSize});
			ImGui::PopItemFlag();
			ImGui::Separator();
			ImGui::TextDisabled("     %.0f %%", static_cast<double>(shared.Settings().InterfaceSize * 100));
			EndMenu();
		}
		items({ActionId::ResetLayout});
		EndMenu();
	}
	if (BeginMenu("Tools"))
	{
		items({ActionId::SelectTool, ActionId::MoveTool, ActionId::RotateTool, ActionId::ScaleTool});
		ImGui::Separator();
		items({ActionId::SwitchAxes, ActionId::Snap});
		ImGui::Separator();
		items({ActionId::Handles, ActionId::Orthographic, ActionId::FrameSelected, ActionId::FrameAll});
		EndMenu();
	}
	if (BeginMenu("Game"))
	{
		items({ActionId::Play, ActionId::Simulate, ActionId::Pause, ActionId::Step, ActionId::Stop});
		ImGui::Separator();
		items({ActionId::PlaySounds});
		EndMenu();
	}
	if (BeginMenu("Help"))
	{
		items({ActionId::Keys, ActionId::About});
		EndMenu();
	}
}

// --- the toolbar ---

void Shell::DrawToolbar()
{
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	Workspace& shared = m_Workspace;
	const ImVec2 at(window->Pos.x, window->Pos.y + Pixels(TitleHeight));
	const float width = window->Size.x, height = BarHeight(), y = at.y + std::floor((height - FieldHeight()) / 2);
	window->DrawList->AddRectFilled(at, {at.x + width, at.y + height}, s_Colors.Panel);
	ImGui::PushClipRect(at, {at.x + width, at.y + height}, true);
	ImGui::SetCursorScreenPos({at.x + Pixels(10), y});
	shared.Actions.Button(ActionId::Save);
	ToolGap();
	DrawModeMenu(y, width >= Pixels(700));
	ImGui::SameLine(0, Pixels(6));
	if (Button("Create###create button", Icon::CreateNew,
			{.IsEnabled = shared.Actions.Can(ActionId::Create), .IsFlat = false, .Opens = true},
			shared.Actions[ActionId::Create].Note, shared.Actions.KeysOf(ActionId::Create).c_str()))
		OpenCreateMenu(ImVec2(ImGui::GetItemRectMin().x, ImGui::GetItemRectMax().y + Pixels(4)));
	const float left = ImGui::GetItemRectMax().x + Pixels(16);
	// Over the middle buttons of the viewport.
	const float middle = m_Viewport->MiddleOfBar() > 0 ? m_Viewport->MiddleOfBar() : at.x + width / 2;
	const float end = DrawPlayControls(left, middle, y);

	// The scene stands at the right end of the viewport, over its navigation gizmo.
	const ImGuiWindow* view = WindowOf(PanelId::Viewport);
	const bool isDocked = view && view->DockNode && !ImGui::DockNodeGetRootNode(view->DockNode)->IsFloatingNode();
	const float from = end + Pixels(16), most = at.x + width - Pixels(8);
	const float right =
		isDocked
			? std::min(most, std::max(view->DockNode->Pos.x + view->DockNode->Size.x - Pixels(8), from + Pixels(150)))
			: most;
	DrawSceneMenu(from, right, y);
	ImGui::PopClipRect();
}

// What the window is set up for, which decides what the mouse does in the viewport.
void Shell::DrawModeMenu(float y, bool hasName)
{
	Workspace& shared = m_Workspace;
	const ActionTable& actions = shared.Actions;
	constexpr ActionId modes[] = {
		ActionId::SelectionMode, ActionId::TerrainMode, ActionId::TilesMode, ActionId::ModellingMode};
	const Action& now = actions[*std::ranges::find_if(modes, [&](ActionId id) { return actions.IsOn(id); })];
	if (Button(std::format("{}###mode", hasName ? now.Name : "").c_str(), now.Look,
			{.IsEnabled = shared.IsEditing(),
				.IsFlat = false,
				.Opens = true,
				.Width = Pixels(hasName ? 172.0f : 44.0f)},
			std::format("{}\n{}", now.Name, now.Note)))
		ImGui::OpenPopup("modes");
	const ImVec2 low = ImGui::GetItemRectMin();
	if (BeginPopupMenu("modes", {low.x, y + FieldHeight() + Pixels(4)}))
	{
		MenuHeading("Editor Mode");
		for (const ActionId id : modes)
		{
			const bool can = actions.Can(id);
			std::string note = actions[id].Note;
			if (id == ActionId::TerrainMode && !can)
				note += "\nNot available in a 2D game, where the scene's Physics Rules are set to Flat";
			ImGui::BeginDisabled(!can);
			if (ChoiceRow(actions[id].Name, actions[id].Look, actions.IsOn(id), note, Pixels(230),
					actions.KeysOf(id).c_str()))
			{
				actions.Run(id);
				ImGui::CloseCurrentPopup();
			}
			ImGui::EndDisabled();
		}
		EndPopupMenu();
	}
}

float Shell::DrawPlayControls(float left, float middle, float y)
{
	Workspace& shared = m_Workspace;
	const ActionTable& actions = shared.Actions;
	const float cell = Pixels(34), narrow = Pixels(24), gap = Pixels(1), width = 3 * cell + narrow + 3 * gap;
	float x = std::max(left, std::floor(middle - width / 2));
	m_PlayMiddle = x + width / 2;
	// Each in a box of its own, all of them one body.
	const auto box = [&](const char* id, Icon icon, float wide, bool isEnabled, ImU32 color, std::string_view hint,
						 ActionId keys, ImDrawFlags corners)
	{
		ImGui::SetCursorScreenPos({x, y});
		ImGui::GetWindowDrawList()->AddRectFilled(
			{x, y}, {x + wide, y + FieldHeight()}, s_Colors.Button, Pixels(4), corners);
		x += wide + gap;
		return Button(id, icon,
			{.IsEnabled = isEnabled,
				.Width = wide,
				.IconSize = 17,
				.IconColor = isEnabled ? color : 0,
				.Corners = corners},
			hint, keys == ActionId::Count ? "" : actions.KeysOf(keys).c_str());
	};
	const bool isRunning = shared.IsPlaying() && !shared.Edited.IsPaused();
	if (isRunning)
	{
		if (box("##Pause", Icon::Pause, cell, true, 0, "Pause", ActionId::Pause, ImDrawFlags_RoundLeft))
			actions.Run(ActionId::Pause);
	}
	else if (box("##Play", Icon::Play, cell, true, s_Colors.Good,
				 shared.IsPlaying()                             ? "Resume"
				 : shared.Settings().Play == PlayMode::Viewport ? "Play the scene in the viewport"
				 : shared.Settings().Play == PlayMode::Window   ? "Play the scene in a separate window"
																: "Simulate: runs the game while you fly around in it",
				 ActionId::Play, ImDrawFlags_RoundLeft))
		actions.Run(ActionId::Play);
	if (box("##Step", Icon::Step, cell, actions.Can(ActionId::Step), 0, "Run one frame, then pause", ActionId::Step,
			ImDrawFlags_RoundNone))
		actions.Run(ActionId::Step);
	if (box("##Stop", Icon::Stop, cell, actions.Can(ActionId::Stop), s_Colors.Bad, "Stop", ActionId::Stop,
			ImDrawFlags_RoundNone))
		actions.Run(ActionId::Stop);
	if (box("##play modes", Icon::Dots, narrow, true, 0, "Play options", ActionId::Count, ImDrawFlags_RoundRight))
		ImGui::OpenPopup("play modes");
	const float end = ImGui::GetItemRectMax().x;
	if (BeginPopupMenu("play modes", {end - narrow, y + FieldHeight() + Pixels(4)}))
	{
		MenuHeading("Modes");
		const auto mode = [&](PlayMode which, const char* name, Icon icon, const char* hint)
		{
			ImGui::BeginDisabled(shared.IsPlaying());
			if (ChoiceRow(name, icon, shared.Settings().Play == which, hint, Pixels(230)))
			{
				shared.Settings().Play = which;
				actions.Run(ActionId::Play);
				ImGui::CloseCurrentPopup();
			}
			ImGui::EndDisabled();
		};
		mode(PlayMode::Viewport, "Play in Viewport", Icon::Perspective,
			"Inside the editor. The game captures the keyboard and the mouse; press Esc to release them");
		mode(PlayMode::Window, "New Window", Icon::Screen,
			"In a window of the size in the Project Settings, as players see it. Press Esc to stop");
		mode(PlayMode::Simulate, "Simulate", Icon::Eye, actions[ActionId::Simulate].Note);
		ImGui::Separator();
		if (ChoiceRow("With Sound", Icon::Sound, actions.IsOn(ActionId::PlaySounds), actions[ActionId::PlaySounds].Note,
				Pixels(230)))
			actions.Run(ActionId::PlaySounds);
		ImGui::Separator();
		DrawBadNetwork();
		EndPopupMenu();
	}
	return end;
}

void Shell::DrawBadNetwork()
{
	Workspace& shared = m_Workspace;
	MenuHeading("Network Emulation");
	NetworkConditions conditions = shared.Settings().BadNetwork;
	bool isChanged = false;
	const auto row =
		[&](const char* name, float NetworkConditions::* part, double scale, const NumberLook& look, const char* note)
	{
		const float left = ImGui::GetCursorPosX();
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted(name);
		ImGui::SameLine(left + Pixels(120));
		double value = conditions.*part * scale;
		const Edit edit = NumberField(std::format("##network {}", name).c_str(), value, look, Pixels(110));
		Hint(note);
		if (!edit.IsChanged && !edit.IsTakenBack)
			return;
		conditions.*part = static_cast<float>(value / scale);
		isChanged = true;
	};
	const NumberLook time{.Low = 0, .High = 1000, .Step = 1, .HasBar = false, .Unit = "ms", .IsWhole = true};
	row("Latency", &NetworkConditions::Delay, 1, time, "How long each message to other players is delayed");
	row("Jitter", &NetworkConditions::Jitter, 1, time, "The maximum extra delay, chosen at random for each message");
	row("Packet Loss", &NetworkConditions::Loss, 100, {.Low = 0, .High = 90, .Step = 1, .HasBar = false, .Unit = "%"},
		"How many messages are lost. Reliable messages arrive later instead");
	if (isChanged)
		shared.Run("Network.SetConditions", ToJson(conditions));
}

std::string Shell::NameOfScene() const
{
	const std::filesystem::path& path = m_Workspace.Edited.ScenePath();
	return path.empty() ? "Untitled" : PathToUtf8(path.stem());
}

void Shell::DrawSceneMenu(float left, float right, float y)
{
	Workspace& shared = m_Workspace;
	const float width = std::min(right - left, Pixels(250));
	if (width < Pixels(70))
		return;
	ImGui::SetCursorScreenPos({std::floor(right - width), y});
	const bool isModified = shared.Edited.IsModified(), isPrefab = shared.Edited.OpenPrefab() != AssetId();
	if (Button(std::format("{}###scene", NameOfScene()).c_str(), isPrefab ? Icon::Prefab : Icon::World,
			{.IsFlat = false, .Opens = true, .Width = width, .IconColor = isPrefab ? s_Colors.Prefab : 0},
			std::format(
				"The {} that is open{}", isPrefab ? "prefab" : "scene", isModified ? "\nIt has unsaved changes" : "")))
		ImGui::OpenPopup("scenes");
	const ImVec2 low = ImGui::GetItemRectMin(), high = ImGui::GetItemRectMax();
	if (isModified)
		ImGui::GetWindowDrawList()->AddCircleFilled(
			{high.x - Pixels(30), std::floor((low.y + high.y) / 2)}, Pixels(3.5f), s_Colors.AccentHot);
	ImGui::SetNextWindowSizeConstraints({width, 0}, {FLT_MAX, Pixels(520)});
	if (!BeginPopupMenu("scenes", {low.x, high.y + Pixels(4)}))
		return;
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(Pixels(8), Pixels(1)));
	const std::string open = shared.Edited.ScenePath().empty() ? "" : shared.Edited.NameFile(shared.Edited.ScenePath());
	const std::vector<std::string> scenes =
		shared.Edited.Project() ? FindScenes(shared.Edited.ProjectFolder()) : std::vector<std::string>();
	ImGui::BeginDisabled(shared.IsPlaying());
	for (const std::string& scene : scenes)
	{
		if (!ChoiceRow(scene.c_str(), Icon::World, scene == open))
			continue;
		ImGui::CloseCurrentPopup();
		if (scene != open)
			OpenScene(scene);
	}
	ImGui::EndDisabled();
	if (!scenes.empty())
		ImGui::Separator();
	for (const ActionId id : {ActionId::NewScene, ActionId::NewFlatScene})
	{
		const Action& action = shared.Actions[id];
		ImGui::BeginDisabled(!shared.Actions.Can(id));
		if (ChoiceRow(action.Name, action.Look, false, action.Note, 0, shared.Actions.KeysOf(id).c_str()))
		{
			ImGui::CloseCurrentPopup();
			shared.Actions.Run(id);
		}
		ImGui::EndDisabled();
	}
	ImGui::PopStyleVar();
	EndPopupMenu();
}

// --- the status bar ---

void Shell::DrawStatusBar()
{
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	ImDrawList* list = window->DrawList;
	Workspace& shared = m_Workspace;
	const float height = Pixels(StatusHeight), top = window->Pos.y + window->Size.y - height, bottom = top + height;
	list->AddRectFilled({window->Pos.x, top}, {window->Pos.x + window->Size.x, bottom}, s_Colors.Panel);
	float left = window->Pos.x + Pixels(6), right = window->Pos.x + window->Size.x - Pixels(10);

	m_Pages.DrawButtons(left, right - Pixels(110), top, height); // There it says whether all is saved.
	left += Pixels(8);
	// What the log warns of.
	const LogPanel& log = static_cast<const LogPanel&>(*m_Panels[static_cast<size_t>(PanelId::Log)]);
	if (const LogEntry* worst = log.Worst())
	{
		const bool isError = worst->Level == LogLevel::Error;
		ImGui::SetCursorScreenPos({left, top + std::floor((height - FieldHeight()) / 2)});
		if (Button("##worst", isError ? Icon::Error : Icon::Warning,
				{.Width = Pixels(28), .IconColor = isError ? s_Colors.Bad : s_Colors.Warning}, worst->Message))
			shared.Show(PanelId::Log);
		left = ImGui::GetItemRectMax().x + Pixels(8);
	}

	// At the right: saved or not, and what is selected.
	const auto end = [&](Icon icon, std::string_view text, ImU32 color, float most)
	{
		const float width = std::min(most, TextWidth(text)), glyph = icon == Icon::None ? 0 : Pixels(20);
		if (right - width - glyph < left)
			return;
		TextIn(list, {right - width, top}, {right + 1, bottom}, text, color);
		DrawIcon(list, icon, {right - width - glyph, top + std::floor((height - Pixels(15)) / 2)}, Pixels(15), color);
		right -= width + glyph + Pixels(20);
	};
	const bool isModified = shared.Edited.IsModified() || shared.Edited.IsProjectModified();
	end(isModified ? Icon::Save : Icon::Check, isModified ? "Not saved" : "All saved",
		isModified ? s_Colors.AccentText : s_Colors.Dim, Pixels(120));
	const std::vector<EntityId> selected = shared.Selected();
	const World& world = shared.Edited.Shown();
	if (selected.size() == 1)
	{
		const Entity entity = world.Find(selected[0]);
		end(IconOfEntity(world, entity), world.NameOf(entity), s_Colors.Text, Pixels(260));
	}
	else if (!selected.empty())
		end(Icon::Select, std::format("{} selected", selected.size()), s_Colors.Text, Pixels(120));

	// Between them the last remark, for a while.
	constexpr double Stay = 6, Going = 1;
	const Workspace::Remark& remark = shared.LastRemark;
	const double since = ImGui::GetTime() - remark.At;
	if (since > Stay)
	{
		// Without one, what the mouse and the keys do for the tool that is in use.
		const char* help = shared.TilePainter().IsInUse()      ? shared.TilePainter().Help()
						   : shared.TerrainPainter().IsInUse() ? shared.TerrainPainter().Help()
															   : shared.ModelTools().Help();
		if (*help && shared.IsEditing())
			TextIn(list, {left, top}, {right, bottom}, help, s_Colors.Dim);
		return;
	}
	const ImU32 color = remark.Level == LogLevel::Error     ? s_Colors.Bad
						: remark.Level == LogLevel::Warning ? s_Colors.Warning
															: s_Colors.Text;
	TextIn(list, {left, top}, {right, bottom}, remark.Text, Fade(color, static_cast<float>((Stay - since) / Going)));
	shared.StayAwake(); // Until it is gone.
}

} // namespace Engine::Editor::Ui
