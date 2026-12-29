#include "Editor/Window/PluginPanels.h"

#include "Editor/Plugin/WindowRegistry.h"
#include "Editor/Window/Panel.h"

#include <imgui_internal.h>

#include <algorithm>
#include <set>

namespace Engine::Editor::Ui
{

namespace
{

std::string WindowNameOf(const PluginPanel& panel)
{
	return PanelName(panel.Label, panel.Id);
}

// Beside Details, or where else there is a dock at the side. Null: they are all somewhere on their own.
const ImGuiDockNode* PlaceOfNew()
{
	for (const PanelId panel : {PanelId::Details, PanelId::Lighting, PanelId::Outliner})
		if (const ImGuiDockNode* place = PlaceOf(panel))
			return place;
	return nullptr;
}

} // namespace

void PluginPanels::Draw()
{
	OpenAsset();
	const std::string toFront = std::exchange(m_Workspace.PluginToFront, {});
	for (const PluginPanel& panel : m_Workspace.Edited.ForWindow().Panels())
		DrawPanel(panel, panel.Id == toFront);
	RunAsked();
}

// Before the panels of its page are drawn for the first time with it.
void PluginPanels::OpenAsset()
{
	if (!m_Workspace.ToOpen || !m_Workspace.ToOpen->IsShown)
		return;
	const Workspace::Opening opening = *std::exchange(m_Workspace.ToOpen, {});
	for (const PluginPanel& panel : m_Workspace.Edited.ForWindow().Panels())
	{
		if (panel.Page != opening.Page || !panel.Open)
			continue;
		const Result<void> good = m_Workspace.Edited.CallPlugin([&] { return panel.Open(opening.Asset); });
		if (Place& place = m_Places.try_emplace(panel.Id, m_Workspace).first->second; !good)
		{
			place.Number = panel.Number;
			place.Problem = Sentence(good.GetError().Describe());
		}
	}
}

void PluginPanels::DrawPanel(const PluginPanel& panel, bool isWanted)
{
	Place& place = m_Places.try_emplace(panel.Id, m_Workspace).first->second;
	place.IsOnPage = !panel.Page.empty();
	if (std::exchange(place.Number, panel.Number) != panel.Number)
		place.Problem.clear(); // Its plugin was loaded anew, maybe without the mistake.
	if (!m_Workspace.IsPluginPanelOpen(panel.Id) || m_Pages.IsAway(panel))
		return;
	const std::string name = WindowNameOf(panel);
	if (!IsKnown(name)) // One that lies on a page got its place there.
		if (const ImGuiDockNode* beside = PlaceOfNew())
			ImGui::DockBuilderDockWindow(name.c_str(), beside->ID);

	ImGui::SetNextWindowSize({Pixels(420), Pixels(480)}, ImGuiCond_FirstUseEver);
	if (isWanted)
		ImGui::SetNextWindowFocus();
	// One that comes with its plugin stays behind the panel that is being looked at. Loaded anew it is where it was.
	const ImGuiWindowFlags behind =
		isWanted || place.IsInFront ? ImGuiWindowFlags_None : ImGuiWindowFlags_NoFocusOnAppearing;
	bool isOpen = true;
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
	const bool isSeen = ImGui::Begin(name.c_str(), &isOpen, behind | ImGuiWindowFlags_NoCollapse);
	ImGui::PopStyleVar();
	PanelIcon(IconOf(panel.Icon));
	place.IsInFront = isSeen;
	if (isSeen && !place.Problem.empty())
	{
		if (DrawProblem(place.Problem))
			place.Problem.clear();
	}
	else if (isSeen)
	{
		const Result<void> good = place.Parts.Draw(panel.Id, panel.Host, PanelParts::Room::Panel,
			[&] { return m_Workspace.Edited.CallPlugin([&] { return panel.Draw(place.Parts); }); });
		if (!good)
		{
			place.Problem = Sentence(good.GetError().Describe());
			m_Workspace.StayAwake();
		}
	}
	if (ImGui::GetCurrentWindowRead()->DC.IsSetPos)
		ImGui::Dummy({0, 0}); // As for every other panel.
	ImGui::End();
	if (!isOpen)
		m_Workspace.OpenPluginPanel(panel.Id, false);
}

namespace
{

// What follows one of these is meant for the scene that it opens.
bool OpensScene(std::string_view command)
{
	return command == "Scene.Open" || command == "Scene.New" || command == "Project.Open" ||
		   command == "Project.Create";
}

} // namespace

void PluginPanels::RunAsked()
{
	std::vector<Workspace::AskedCommand> all = std::exchange(m_Workspace.Asked, {});
	for (auto at = all.begin(); at != all.end(); ++at)
	{
		const Workspace::AskedCommand& asked = *at;
		// The window asks first what to do with unsaved changes, as it does wherever somebody opens a scene in it.
		if (const Json* path = asked.Arguments.Find("Path"); asked.Command == "Scene.Open" && path &&
															 path->IsString() && !path->AsString().empty() &&
															 !asked.Arguments.Find("DiscardChanges"))
		{
			m_Workspace.SceneToOpen = path->AsString();
			m_Workspace.AfterScene.assign(at + 1, all.end());
			break;
		}
		const bool isGood =
			m_Workspace.Run(asked.Command, asked.Arguments, {.MergeKey = asked.Part + " " + m_Workspace.DragKey()})
				.has_value();
		m_IsRunning = true;
		if (!isGood && OpensScene(asked.Command))
			break;
	}
	// The place from before is not enough: from there a part may calculate a number that is a little different.
	if (const std::optional<Workspace::GivenUpDrag> drag = std::exchange(m_Workspace.GivenUp, {}))
		m_Workspace.Edited.GiveUpStep(drag->Part + " " + m_Workspace.DragKey(), drag->After);
	// A press also finishes what was typed elsewhere, in the same picture. What the press itself leads to is another
	// step.
	if (m_IsRunning && (!ImGui::IsMouseDown(0) || ImGui::IsMouseClicked(0)))
	{
		m_IsRunning = false;
		m_Workspace.EndDrag();
	}
}

void PluginPanels::DrawPictures(nvrhi::ICommandList* commands)
{
	for (auto& [id, place] : m_Places)
		place.Parts.Pictures().Upload(commands);
}

void PluginPanels::DrawMenuItems()
{
	for (const PluginPanel& panel : m_Workspace.Edited.ForWindow().Panels())
	{
		const bool isOpen = m_Workspace.IsPluginPanelOpen(panel.Id) && !m_Pages.IsAway(panel);
		if (MenuItem((panel.Label + "###" + panel.Id).c_str(), IconOf(panel.Icon), nullptr, isOpen))
		{
			if (isOpen && IsSeen(WindowNameOf(panel)))
				m_Workspace.OpenPluginPanel(panel.Id, false);
			else
				m_Workspace.ShowPluginPanel(panel.Id);
		}
		Hint(panel.Note);
	}
}

void PluginPanels::DockAll(ImGuiID beside, ImGuiID below)
{
	m_Workspace.Settings().ClosedPanels.clear();
	std::map<std::string, ImGuiID> places;
	for (const PluginPanel& panel : m_Workspace.Edited.ForWindow().Panels())
		places[panel.Id] = panel.Page.empty() ? beside : below;
	// Also those whose plugin is away: the place that the layout has for them is gone as well.
	for (const auto& [id, known] : m_Places)
		places.try_emplace(id, known.IsOnPage ? below : beside);
	for (const auto& [id, place] : places)
		ImGui::DockBuilderDockWindow(("###" + id).c_str(), place);
	// Of the others nothing is known but their names. They get a place when their plugins are there again.
	std::set<std::string> unknown;
	ImGuiContext& context = *ImGui::GetCurrentContext();
	for (ImGuiWindowSettings* saved = context.SettingsWindows.begin(); saved;
		saved = context.SettingsWindows.next_chunk(saved))
		if (const std::string_view name = saved->GetName(); name.find('/') != std::string_view::npos &&
															name.find('#') == std::string_view::npos &&
															!places.contains(std::string(name)))
			unknown.emplace(name); // The engine's own have no such name.
	for (const std::string& id : unknown)
		ImGui::ClearWindowSettings(("###" + id).c_str());
}

bool PluginPanels::IsOne(const ImGuiWindow* window) const
{
	return std::ranges::any_of(m_Workspace.Edited.ForWindow().Panels(),
		[&](const PluginPanel& panel) { return ImGui::FindWindowByName(WindowNameOf(panel).c_str()) == window; });
}

} // namespace Engine::Editor::Ui
