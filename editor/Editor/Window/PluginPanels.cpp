#include "Editor/Window/PluginPanels.h"

#include "Editor/Plugin/PanelRegistry.h"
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
	const std::string toFront = std::exchange(m_ToFront, {});
	for (const PluginPanel& panel : m_Workspace.Edited.Panels().All())
		DrawPanel(panel, panel.Id == toFront);
	RunAsked();
}

void PluginPanels::DrawPanel(const PluginPanel& panel, bool isWanted)
{
	Place& place = m_Places.try_emplace(panel.Id, m_Workspace).first->second;
	if (std::exchange(place.Number, panel.Number) != panel.Number)
		place.Problem.clear(); // Its plugin was loaded anew, maybe without the mistake.
	if (!IsOpen(panel.Id))
		return;
	const std::string name = WindowNameOf(panel);
	if (!ImGui::FindWindowByName(name.c_str()) && !ImGui::FindWindowSettingsByID(ImHashStr(name.c_str())))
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
		DrawProblem(place);
	else if (isSeen)
	{
		place.Parts.Begin(panel);
		const Result<void> good = m_Workspace.Edited.CallPlugin([&] { return panel.Draw(place.Parts); });
		place.Parts.End();
		if (!good)
		{
			place.Problem = Sentence(good.GetError().Describe());
			place.Parts.TakeAsked(); // It was not done with thinking.
			m_Workspace.StayAwake();
		}
	}
	if (ImGui::GetCurrentWindowRead()->DC.IsSetPos)
		ImGui::Dummy({0, 0}); // As for every other panel.
	ImGui::End();
	if (!isOpen)
		SetOpen(panel.Id, false);
}

void PluginPanels::DrawProblem(Place& place)
{
	const float edge = Pixels(10);
	ImGui::SetCursorPos({edge, ImGui::GetCursorPosY() + edge});
	DrawWords(place.Problem, s_Colors.Warning, ImGui::GetContentRegionAvail().x - edge);
	if (Button("Try Again", Icon::Refresh, {.IsFlat = false}))
		place.Problem.clear();
}

// Only now, because a command may change what is drawn or take the plugin out that asked for it.
void PluginPanels::RunAsked()
{
	for (auto& [id, place] : m_Places)
		for (const AskedCommand& asked : place.Parts.TakeAsked())
		{
			m_Workspace.Run(asked.Command, asked.Arguments, {.MergeKey = id + " " + m_Workspace.DragKey()});
			m_IsRunning = true;
		}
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
	for (const PluginPanel& panel : m_Workspace.Edited.Panels().All())
	{
		const bool isOpen = IsOpen(panel.Id);
		if (MenuItem((panel.Label + "###" + panel.Id).c_str(), IconOf(panel.Icon), nullptr, isOpen))
		{
			const ImGuiWindow* window = ImGui::FindWindowByName(WindowNameOf(panel).c_str());
			const bool isSeen = isOpen && window && window->WasActive && !window->Hidden;
			SetOpen(panel.Id, !isSeen);
		}
		Hint(panel.Note);
	}
}

void PluginPanels::DockAll(ImGuiID place)
{
	m_Workspace.Settings().ClosedPanels.clear();
	std::set<std::string> ids;
	for (const PluginPanel& panel : m_Workspace.Edited.Panels().All())
		ids.insert(panel.Id);
	// Also those whose plugin is away: the place that the layout has for them is gone as well.
	for (const auto& [id, known] : m_Places)
		ids.insert(id);
	ImGuiContext& context = *ImGui::GetCurrentContext();
	for (ImGuiWindowSettings* saved = context.SettingsWindows.begin(); saved;
		saved = context.SettingsWindows.next_chunk(saved))
		if (const std::string_view name = saved->GetName();
			name.find('/') != std::string_view::npos && name.find('#') == std::string_view::npos)
			ids.emplace(name); // The engine's own have no such name.
	for (const std::string& id : ids)
		ImGui::DockBuilderDockWindow(("###" + id).c_str(), place);
}

bool PluginPanels::IsOne(const ImGuiWindow* window) const
{
	return std::ranges::any_of(m_Workspace.Edited.Panels().All(),
		[&](const PluginPanel& panel) { return ImGui::FindWindowByName(WindowNameOf(panel).c_str()) == window; });
}

bool PluginPanels::IsOpen(const std::string& id) const
{
	const std::vector<std::string>& closed = m_Workspace.Settings().ClosedPanels;
	return std::ranges::find(closed, id) == closed.end();
}

// One that is opened comes to the front.
void PluginPanels::SetOpen(const std::string& id, bool isOpen)
{
	std::vector<std::string>& closed = m_Workspace.Settings().ClosedPanels;
	std::erase(closed, id);
	if (isOpen)
		m_ToFront = id;
	else
		closed.push_back(id);
}

} // namespace Engine::Editor::Ui
