// What the window asks about scenes and projects, and its two windows of help.
#include "Editor/Desktop.h"
#include "Editor/Window/Shell.h"
#include "Editor/Window/Start/Fulfil.h"
#include "Editor/Window/ViewportPanel.h"
#include "Editor/Window/Widgets.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Product.h"

#include <imgui_stdlib.h>

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine::Editor::Ui
{

// --- saving ---

void Shell::WhenSaved(std::function<void()> run, Leaves leaves)
{
	const Result<void> hasGrounds = m_Workspace.Edited.SaveGrounds();
	m_Problem = hasGrounds ? "" : hasGrounds.GetError().Describe();
	const bool isProjectLost = leaves == Leaves::Project && m_Workspace.Edited.IsProjectModified();
	if (hasGrounds && !m_Workspace.Edited.IsModified() && !isProjectLost && !m_Workspace.ModelTools().IsReady())
	{
		run();
		return;
	}
	m_WhenAnswered = std::move(run);
	m_AsksAboutSaving = true;
}

void Shell::Save(std::function<void()> then)
{
	Workspace& shared = m_Workspace;
	// Also one in which nothing has changed, or with nothing in it yet, if there is nothing else that could be meant.
	const bool wantsScene =
		shared.Edited.IsModified() || !(shared.Edited.IsProjectModified() || shared.Edited.HasUnsavedGrounds());
	const bool needsName = wantsScene && shared.Edited.ScenePath().empty();
	// What cannot be written keeps nothing else from being saved. The terrains are the last, because the scene is saved
	// with them.
	const bool isProjectSaved = !shared.Edited.IsProjectModified() || shared.Run("Project.Save");
	if (needsName)
	{
		m_AfterSaving = std::move(then);
		AskForSceneName();
		return;
	}
	if (wantsScene && !shared.Run("Scene.Save"))
		return;
	if (const Result<void> good = shared.Edited.SaveGrounds(); !good)
	{
		shared.Say(good.GetError().Describe(), LogLevel::Error);
		return;
	}
	if (!isProjectSaved)
		return;
	// Later ones are made when it is closed. This one is for a project that never gets that far.
	const std::filesystem::path picture =
		PictureOfProject(shared.Edited.ProjectPictures(), PathToUtf8(shared.Edited.ProjectFolder()));
	if (std::error_code code; !picture.empty() && !std::filesystem::exists(picture, code))
		KeepPicture(shared.Edited);
	const Modeller& tools = shared.ModelTools();
	shared.Say(
		tools.IsReady() ? std::format("Saved without the {}, which is not accepted yet", tools.Text().Name) : "Saved");
	if (then)
		then();
}

void Shell::DrawUnsavedQuestion()
{
	if (std::exchange(m_AsksAboutSaving, false))
		ImGui::OpenPopup("unsaved");
	if (!BeginQuestion("unsaved", "Save Changes?"))
		return;
	const Session& session = m_Workspace.Edited;
	if (session.IsModified())
		ImGui::TextUnformatted(
			std::format("The {} {} has unsaved changes.", session.OpenPrefab() ? "prefab" : "scene", NameOfScene())
				.c_str());
	if (session.IsProjectModified())
		ImGui::TextUnformatted("The project's settings have unsaved changes.");
	ProblemLine(m_Problem);
	const Modeller& tools = m_Workspace.ModelTools();
	if (tools.IsReady())
		ImGui::TextUnformatted(std::format("{} is not accepted yet. Saving accepts it.", tools.Text().Name).c_str());
	constexpr const char* answers[] = {"Save", "Don't Save", "Cancel"};
	const int answer = Answers(answers);
	if (answer >= 0)
		ImGui::CloseCurrentPopup();
	EndQuestion();
	if (answer < 0)
		return;
	std::function<void()> run = std::exchange(m_WhenAnswered, {});
	if (answer == 0)
	{
		m_Workspace.ModelTools().Accept();
		if (m_Workspace.ModelTools().IsReady()) // It could not be accepted, and why has been said.
			return;
		Save(std::move(run));
	}
	else if (answer == 1 && run)
		run();
}

void Shell::AskForSceneName()
{
	const Session& session = m_Workspace.Edited;
	if (!session.ScenePath().empty())
		m_SceneName = session.NameFile(session.ScenePath());
	else
		m_SceneName = session.Project() ? "Scenes/Main.scene" : PathToUtf8(DocumentsFolder() / "Main.scene");
	m_AsksForName = true;
	m_Problem.clear();
}

void Shell::DrawSaveAs()
{
	if (std::exchange(m_AsksForName, false))
		ImGui::OpenPopup("save as");
	Session& session = m_Workspace.Edited;
	const bool isPrefab = session.OpenPrefab() != AssetId();
	if (!BeginQuestion("save as", isPrefab ? "Save the prefab as" : "Save the scene as", 460))
		return;
	if (ImGui::IsWindowAppearing())
		ImGui::SetKeyboardFocusHere();
	QuestionField(session.Project() ? "In the project's folder" : "The full path", m_SceneName,
		isPrefab ? "Prefabs/Lamp.prefab" : "Scenes/Main.scene");
	std::string path = m_SceneName;
	if (!path.empty() && !path.ends_with(".scene") && !path.ends_with(".prefab"))
		path += isPrefab ? ".prefab" : ".scene";
	const Result<std::filesystem::path> whole = session.FindFile(path);
	std::error_code code;
	const bool isOther = whole && *whole != session.ScenePath() && std::filesystem::exists(*whole, code);
	if (isOther)
	{
		ImGui::PushStyleColor(ImGuiCol_Text, s_Colors.Warning);
		ImGui::TextUnformatted("There is already a file with this name. It will be replaced.");
		ImGui::PopStyleColor();
	}
	ProblemLine(m_Problem);
	const char* const answers[] = {isOther ? "Replace" : "Save", "Cancel"};
	const int answer = Answers(answers, !path.empty());
	if (answer == 0)
	{
		const Result<Json> saved =
			session.Run("Scene.Save", Json::MakeObject({{"Path", path}, {"Overwrite", isOther}}));
		m_Problem = saved ? "" : saved.GetError().Describe();
	}
	// Also if only a terrain in it could not be: Save says so then.
	const bool isSaved =
		answer == 0 && (m_Problem.empty() || (whole && session.ScenePath() == *whole && !session.IsModified()));
	if (isSaved || answer == 1)
		ImGui::CloseCurrentPopup();
	EndQuestion();
	if (isSaved) // It has its file now, and what else there is to save follows.
		Save(std::exchange(m_AfterSaving, {}));
}

// --- projects ---

void Shell::OpenScene(const std::string& path, std::vector<Workspace::AskedCommand> then)
{
	WhenSaved(
		[this, path, then = std::move(then)]
		{
			Session& session = m_Workspace.Edited;
			const bool isBack = session.OpenPrefab() && m_SceneSeen.Path == path;
			if (!m_Workspace.Run("Scene.Open", Json::MakeObject({{"Path", path}, {"DiscardChanges", true}})))
				return;
			if (isBack) // From a prefab, to what one was at before.
				session.View() = m_SceneSeen.From;
			else
				m_WantsToFrame = true;
			if (then.empty())
				return;
			m_Workspace.Asked.insert(m_Workspace.Asked.end(), then.begin(), then.end());
			m_Workspace.StayAwake();
		},
		Leaves::Scene);
}

void Shell::BeginWith(size_t problems)
{
	m_WantsToFrame = true;
	if (problems > 0)
		m_Workspace.Say(ProblemsText(problems), LogLevel::Warning);
}

void Shell::Follow(const ProjectWish& wish)
{
	WhenSaved([this, wish] { m_Opened = {wish, 0}; });
}

void Shell::DrawOpening()
{
	if (!m_Opened)
		return;
	m_Workspace.StayAwake();
	if (m_Opened->second++ < s_PicturesOfWait)
	{
		const ProjectWish& wish = m_Opened->first;
		DrawWait(std::format("{} {}...", wish.What == ProjectWish::Kind::Create ? "Creating" : "Opening",
			wish.Name.empty() ? PathToUtf8(wish.Folder.filename()) : wish.Name));
		return;
	}
	const ProjectWish wish = std::exchange(m_Opened, {})->first;
	const Result<size_t> done = Fulfil(m_Workspace.Edited, wish);
	if (done)
	{
		BeginWith(*done);
		return;
	}
	// Said where it was asked, with everything as it was.
	m_AsksForProject = true;
	m_Projects.Say(done.GetError().Describe());
}

// Whoever opened it, the window or an agent.
void Shell::OpenProject(const std::filesystem::path& folder)
{
	m_Projects.Reset();
	Follow({.What = ProjectWish::Kind::Open, .Folder = folder});
}

void Shell::FollowProject()
{
	KnownProject* known = m_Workspace.Known();
	const Session& session = m_Workspace.Edited;
	if (!session.ScenePath().empty() && !session.OpenPrefab())
	{
		m_SceneSeen = {session.NameFile(session.ScenePath()), session.View()};
		if (known)
			known->LastScene = m_SceneSeen.Path;
	}
	if (known)
		known->Name = session.Project()->Name;
	if (!m_Workspace.SceneToOpen.empty())
		OpenScene(std::exchange(m_Workspace.SceneToOpen, {}), std::exchange(m_Workspace.AfterScene, {}));
	if (std::exchange(m_WantsToFrame, false))
		m_Viewport->Frame(m_Workspace, {});
}

void Shell::ShowProjects(bool isForNew)
{
	m_Projects.Reset(isForNew);
	m_AsksForProject = true;
}

void Shell::DrawProjectsMenu()
{
	if (m_AsksForProject && !IsSettling())
	{
		m_AsksForProject = false;
		ImGui::OpenPopup("projects menu");
	}
	const ImGuiViewport* screen = ImGui::GetMainViewport();
	// As large as on the desktop, unless the window is too small for that.
	const float scale = std::min({Pixels(1000) / 1000, (screen->Size.x - Pixels(24)) / s_ProjectsMenuSize.x,
		(screen->Size.y - Pixels(24)) / s_ProjectsMenuSize.y});
	const ImVec2 size(std::floor(s_ProjectsMenuSize.x * scale), std::floor(s_ProjectsMenuSize.y * scale));
	ImGui::SetNextWindowPos({std::floor(screen->Pos.x + (screen->Size.x - size.x) / 2),
		std::floor(screen->Pos.y + (screen->Size.y - size.y) / 2)});
	ImGui::SetNextWindowSize(size);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(1, 1));
	ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 0);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0);
	const bool isOpen = ImGui::BeginPopupModal("projects menu", nullptr,
		ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
	ImGui::PopStyleVar(4);
	if (!isOpen)
		return;
	const ProjectWish wish = m_Projects.Draw();
	if (m_Projects.IsWaiting())
		m_Workspace.StayAwake();
	if (wish.What != ProjectWish::Kind::None)
		ImGui::CloseCurrentPopup();
	ImGui::EndPopup();
	if (wish.What == ProjectWish::Kind::Open || wish.What == ProjectWish::Kind::Create)
		Follow(wish);
}

void Shell::DrawQuestions()
{
	DrawProjectsMenu();
	DrawSaveAs();
	DrawUnsavedQuestion();
	DrawOpening();
	m_Export.Draw(m_Workspace, [this](std::function<void()> then) { Save(std::move(then)); });
}

// --- help ---

void Shell::DrawKeysWindow()
{
	if (!m_IsKeysWindowOpen)
		return;
	const ImGuiViewport* screen = ImGui::GetMainViewport();
	ImGui::SetNextWindowPos(screen->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
	ImGui::SetNextWindowSize({Pixels(620), std::min(Pixels(680), screen->Size.y - Pixels(80))}, ImGuiCond_Appearing);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(Pixels(14), Pixels(12)));
	const bool isSeen = ImGui::Begin(PanelName("Keys and Mouse").c_str(), &m_IsKeysWindowOpen,
		ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings);
	ImGui::PopStyleVar();
	PanelIcon(Icon::Keys);
	if (!isSeen)
	{
		ImGui::End();
		return;
	}
	SearchField("search keys", "Search...", m_KeysSearch, ImGui::GetContentRegionAvail().x);
	ImGui::BeginChild("keys");
	const bool isSearching = m_KeysSearch.find_first_not_of(' ') != std::string::npos;
	const auto heading = [&](const char* text)
	{
		if (isSearching)
			return;
		ImGui::Dummy({1, Pixels(4)});
		PushFace(Face::Strong);
		ImGui::TextUnformatted(text);
		PopFace();
	};
	const auto line = [&](std::string_view keys, std::string_view what)
	{
		if (keys.empty() || (isSearching && !HasWords(std::format("{} {}", keys, what), m_KeysSearch)))
			return;
		const ImVec2 at = ImGui::GetCursorScreenPos();
		const float width = ImGui::GetContentRegionAvail().x, split = Pixels(220), height = Pixels(22);
		ImDrawList* list = ImGui::GetWindowDrawList();
		TextIn(list, at, {at.x + split - Pixels(10), at.y + height}, keys, s_Colors.Bright);
		TextIn(list, {at.x + split, at.y}, {at.x + width, at.y + height}, what, s_Colors.Text);
		ImGui::Dummy({width, Pixels(20)});
	};
	heading("In the viewport");
	line("Right button", "Hold to look around");
	line("Right button + W A S D", "Fly, with E and Q up and down");
	line("Right button + wheel", "Fly faster or slower");
	line("Middle button", "Hold to pan the view");
	line("Alt + left button", "Orbit around the selection");
	line("Wheel", "Zoom toward the mouse pointer");
	line("Click", "Select. Shift: add, Ctrl: add or remove");
	line("Drag the gizmo", "Move, rotate or scale. Esc: cancel");
	line("Ctrl while dragging", "Snap, or move freely if snapping is on");
	line("Shift while dragging", "Move more slowly");
	line("Axes at the top right", "Look from that side, or rotate the view");
	heading("In the Modeling Mode");
	line("Click", "Place the shape. Shift: continue with another one");
	line("Enter", "Accept: adds the result to the scene");
	line("Esc", "Cancel the current step. Again: discard the result");
	line("Ctrl+Z, Ctrl+Y", "Undo or redo the tool's own steps until you accept");
	heading("In the Terrain Mode");
	line("R  L  S  T  N  P  B", "Raise, Lower, Smooth, Flatten, Noise, Ramp, Paint");
	line("1  2  3  4", "Choose the layer to paint");
	line("[ and ], Ctrl + wheel", "Make the brush smaller or larger");
	line("Shift + drag", "Do the opposite, or smooth");
	line("Ctrl + click", "Pick the layer or the height under the pointer");
	line("Esc", "Cancel the current stroke, or leave the mode");
	heading("While the game is running");
	line("Esc", "Release the keyboard and the mouse. Again: stop");
	line("Click in the viewport", "Give them back to the game");
	heading("On the Interface page");
	line("V  S  R  P  T  B  I", "Select, Canvas, Panel, Image, Text, Button, Input Field");
	line("Click", "Select. Double-click: the item inside. Ctrl: the topmost item");
	line("Shift + click, drag around", "Select several");
	line("A, Alt+A", "Select all items next to it, deselect all");
	line("Enter, Shift+Enter or Backspace", "Select its contents, select its parent");
	line("Tab", "Select the next item. Shift: the previous one");
	line("Drag", "Move. Ctrl: no snapping, Shift: one axis, Space: keep parent");
	line("Alt + drag, Ctrl+D or Shift+D", "Duplicate. Click to place it");
	line("G", "Move with the mouse until you click");
	line("Handles", "Shift: proportional, Alt: centered. Beside a corner: rotate");
	line("Arrow keys", "Move by one unit. Shift: by ten. In a row or column: reorder");
	line("[ and ]", "Send backward, bring forward. Shift: all the way");
	line("Ctrl+G", "Group them in a new Box");
	line("Shift+A", "Add an item at the mouse pointer");
	line("Del or X", "Delete");
	line("Alt", "Hold to show the distances between items");
	line("F, Home", "Frame the selection, frame all Canvases");
	line("Right button", "Drag to pan. Click for a menu");
	heading("On the VFX page");
	line("Space", "Pause or play the effect");
	line("Home", "Restart the effect");
	line("Arrow keys", "Select the next emitter or module");
	line("Alt + arrow keys, or drag it", "Reorder. Alt while dragging: copy");
	line("Shift+A", "Add an emitter");
	line("Ctrl+X, Ctrl+C, Ctrl+V, Ctrl+D", "Cut, copy, paste or duplicate an emitter or a module");
	line("H, F2, Del", "Turn it on or off, rename the emitter, delete it");
	line("Esc", "Go from a module to its emitter, then to the effect");
	heading("In the Outliner");
	line("Drag", "Drop on an item to make it a child, or between two to reorder");
	line("Double-click", "Frame it in the viewport");
	line("F2", "Rename");
	line("Click an eye", "Hide it in the editor only. The game still shows it");
	heading("In the Content Browser");
	line("Double-click, Enter", "Open");
	line("Backspace", "Go to the parent folder");
	line("Drag", "Drop in the viewport, on a property or in a folder");
	line("Ctrl+X, Ctrl+C, Ctrl+V", "Cut, copy and paste files");
	line("Ctrl+D, F2, Del", "Duplicate, rename or delete files");
	line("Ctrl+Shift+N", "Create a folder");
	line("Ctrl + wheel", "Change the thumbnail size");
	heading("In fields");
	line("Drag sideways", "Change the number. Shift: finer, Ctrl: coarser, Esc: cancel");
	line("Click", "Type a value or a calculation such as 90/4");
	line("Right click", "Copy, paste or reset to default");
	heading("Everywhere");
	for (size_t i = 0; i < static_cast<size_t>(ActionId::Count); i++)
	{
		const ActionId id = static_cast<ActionId>(i);
		line(m_Workspace.Actions.KeysOf(id), m_Workspace.Actions[id].Name);
	}
	ImGui::EndChild();
	ImGui::End();
}

void Shell::DrawAbout()
{
	if (std::exchange(m_IsAboutOpen, false))
		ImGui::OpenPopup("about");
	if (!BeginQuestion("about", ProductName))
		return;
	ImGui::TextUnformatted("An engine and an editor for games in 2D and 3D.");
	ImGui::TextDisabled("%s", std::format("Version {}", ProductVersion).c_str());
	ImGui::TextDisabled("The window uses Dear ImGui %s and the font Inter.", IMGUI_VERSION);
	ImGui::TextDisabled("The emojis are Twemoji, by its authors, under CC BY 4.0.");
	constexpr const char* answers[] = {"Close"};
	if (Answers(answers) >= 0)
		ImGui::CloseCurrentPopup();
	EndQuestion();
}

} // namespace Engine::Editor::Ui
