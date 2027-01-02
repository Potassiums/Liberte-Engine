#include "Editor/Window/Pages.h"

#include "Editor/Plugin/WindowRegistry.h"
#include "Editor/Window/Panel.h"
#include "Editor/Window/PanelParts.h"
#include "Editor/Window/Widgets.h"

#include <imgui_internal.h>

#include <algorithm>
#include <format>

namespace Engine::Editor::Ui
{

namespace
{

constexpr float s_TurnSeconds = 0.5f; // Shorter ones are on the way to somewhere else.

struct OwnPage
{
	WindowPage Page;
	const char* Name;
	Icon Look;
	const char* Note;
};
constexpr OwnPage s_Pages[] = {
	{WindowPage::General, "General", Icon::Browser, "The project's files, the log and the history"},
	{WindowPage::Shader, "Shader Editor", Icon::Nodes, "Create materials with nodes"},
	{WindowPage::Animation, "Animation", Icon::Animation, "Edit animation clips and the graphs that play them"},
	{WindowPage::Interface, "Interface", Icon::Screen, "Design menus, bars and text for the game's screen"},
	{WindowPage::Effects, "VFX", Icon::Effect, "Create particle effects: fire, smoke, sparks"},
};

std::optional<WindowPage> PageOf(PanelId panel)
{
	switch (panel)
	{
	case PanelId::Browser:
	case PanelId::Log:
	case PanelId::History:
		return WindowPage::General;
	case PanelId::ShaderEditor:
		return WindowPage::Shader;
	case PanelId::Timeline:
	case PanelId::AnimationGraph:
	case PanelId::StateMachine:
		return WindowPage::Animation;
	case PanelId::GameInterface:
		return WindowPage::Interface;
	case PanelId::Effects:
		return WindowPage::Effects;
	default:
		return {};
	}
}

// What lies below the viewport and has this in it. Null: it is somewhere else. Where the ways of the two from the top
// of the tree part, it is one above the other.
const ImGuiDockNode* RowBelowViewport(const ImGuiDockNode* own)
{
	const ImGuiDockNode* view = PlaceOf(PanelId::Viewport);
	for (; own && own->ParentNode; own = own->ParentNode)
		for (const ImGuiDockNode* other = view; other && other->ParentNode; other = other->ParentNode)
			if (own != other && own->ParentNode == other->ParentNode)
				return own->ParentNode->SplitAxis == ImGuiAxis_Y && own->ParentNode->ChildNodes[1] == own ? own
																										  : nullptr;
	return nullptr;
}

bool IsBelowViewport(const std::string& window)
{
	return RowBelowViewport(PlaceOf(window)) != nullptr;
}

// Under the same split from the viewport: then both are as high as that place, however it is divided.
bool IsInSameRow(const ImGuiDockNode* a, const ImGuiDockNode* b)
{
	return RowBelowViewport(a) == RowBelowViewport(b);
}

} // namespace

PageKey Pages::Now() const
{
	const Preferences& settings = m_Workspace.Settings();
	if (!settings.PluginPage.empty() && m_Workspace.Edited.ForWindow().FindPage(settings.PluginPage))
		return {.OfPlugin = settings.PluginPage};
	return {.Own = settings.Page};
}

std::vector<Pages::Member> Pages::Members() const
{
	std::vector<Member> all;
	for (size_t i = 0; i < s_PanelCount; i++)
		if (const std::optional<WindowPage> page = PageOf(static_cast<PanelId>(i)))
			all.push_back({.Panel = {static_cast<PanelId>(i)},
				.Page = {*page},
				.Window = PanelName(TextOf(static_cast<PanelId>(i)).Name),
				.IsOpen = m_Workspace.IsOpen[i]});
	for (const PluginPanel& panel : m_Workspace.Edited.ForWindow().Panels())
		if (!panel.Page.empty())
			all.push_back({.Panel = {.OfPlugin = panel.Id},
				.Page = {.OfPlugin = panel.Page},
				.Window = PanelName(panel.Label, panel.Id),
				.IsOpen = m_Workspace.IsPluginPanelOpen(panel.Id)});
	return all;
}

bool Pages::IsElsewhere(const PageKey& page, const std::string& window) const
{
	return page != Now() && IsBelowViewport(window);
}

bool Pages::IsAway(const PageKey& page, const std::string& window) const
{
	return page != m_Left && IsElsewhere(page, window);
}

bool Pages::IsAway(PanelId panel) const
{
	const std::optional<WindowPage> page = PageOf(panel);
	return page && IsAway(PageKey{*page}, PanelName(TextOf(panel).Name));
}

bool Pages::IsAway(const PluginPanel& panel) const
{
	return !panel.Page.empty() && IsAway(PageKey{.OfPlugin = panel.Page}, PanelName(panel.Label, panel.Id));
}

void Pages::TurnTo(const PageKey& page)
{
	m_Workspace.Settings().Page = page.Own; // General for one of a plugin: that is where it leads when the plugin goes.
	m_Workspace.Settings().PluginPage = page.OfPlugin;
	BringToFront(page);
}

void Pages::Reset()
{
	m_Workspace.Settings().Page = WindowPage::General;
	m_Workspace.Settings().PluginPage.clear();
	m_Shown = PageKey();
	m_InFront.clear();
	m_Returned.clear();
	m_Left.reset();
	m_IsReplaced = false;
}

void Pages::Leave()
{
	if (!std::exchange(m_IsReplaced, false))
		return; // The button is pressed before the docks are laid out, and the new windows only come after that.
	const std::optional<PageKey> left = std::exchange(m_Left, {});
	m_Workspace.StayAwake();
	for (const Member& member : Members())
		if (member.Page == *left && IsElsewhere(member.Page, member.Window))
			if (ImGuiWindow* window = ImGui::FindWindowByName(member.Window.c_str()))
				window->DockTabWantClose = true; // It keeps its place for when it comes back.
}

bool Pages::Finish()
{
	m_IsReplaced = m_Left.has_value();
	const std::string returned = std::exchange(m_Returned, {});
	if (returned.empty())
		return false;
	// Each window that appears takes the front, and the tabs are made by who has it at the end of the picture.
	if (ImGuiWindow* window = ImGui::FindWindowByName(returned.c_str()))
		ImGui::FocusWindow(window);
	return true;
}

void Pages::BringToFront(const PageKey& page)
{
	m_Workspace.StayAwake();
	const PageKey before = std::exchange(m_Shown, page).value_or(page);
	if (page != before)
	{
		m_Left = before;
		m_IsReplaced = false;
	}
	const std::vector<Member> members = Members();
	const Member* first = nullptr;
	const Member* last = nullptr;
	bool isOneOpen = false;
	for (const Member& member : members)
	{
		if (member.Page == before && page != before && IsSeen(member.Window))
			m_InFront[before] = member.Panel;
		isOneOpen |= member.Page == page && member.IsOpen;
	}
	const auto remembered = m_InFront.find(page);
	for (const Member& member : members)
	{
		if (member.Page != page || (isOneOpen && !member.IsOpen))
			continue;
		if (!isOneOpen && member.Panel.OfPlugin.empty())
			m_Workspace.IsOpen[static_cast<size_t>(member.Panel.Own)] = true;
		else if (!isOneOpen)
			m_Workspace.OpenPluginPanel(member.Panel.OfPlugin);
		if (!first)
			first = &member;
		if (remembered != m_InFront.end() && remembered->second == member.Panel)
			last = &member;
	}
	if (last || first)
		m_Returned = (last ? last : first)->Window;
}

void Pages::Update()
{
	std::vector<Member> members = Members();
	// Once: where the user puts them from now on is where they want them.
	if (!std::exchange(m_IsDockShared, true))
		ShareOneDock(members);
	MakePlaces(members);
	if (const Preferences& settings = m_Workspace.Settings(); !m_Shown)
		m_Shown = settings.PluginPage.empty() ? PageKey{settings.Page} : PageKey{.OfPlugin = settings.PluginPage};
	if (*m_Shown != Now()) // A plugin has taken its page along, or has brought it back.
		BringToFront(Now());
	if (std::optional<Workspace::Opening>& opening = m_Workspace.ToOpen)
	{
		if (m_Workspace.Edited.ForWindow().FindPage(opening->Page))
		{
			TurnTo({.OfPlugin = opening->Page});
			opening->IsShown = true;
		}
		else
			opening.reset(); // Its plugin has gone meanwhile.
		members = Members();
	}
	std::optional<PanelKey> wanted;
	if (m_Workspace.ToFront)
		wanted = {.Own = *m_Workspace.ToFront};
	else if (!m_Workspace.PluginToFront.empty())
		wanted = {.OfPlugin = m_Workspace.PluginToFront};
	const auto member = std::ranges::find_if(members, [&](const Member& one) { return one.Panel == wanted; });
	const PageKey now = Now();
	if (member != members.end() && IsElsewhere(member->Page, member->Window))
	{
		TurnTo(member->Page);
		m_Workspace.ToFront.reset();
		m_Workspace.PluginToFront.clear();
		m_Returned = member->Window;
	}
	else if (now != PageKey() &&
			 std::ranges::none_of(members, [&](const Member& one) { return one.Page == now && one.IsOpen; }))
		TurnTo({});
}

void Pages::ShareOneDock(const std::vector<Member>& members)
{
	const auto own = std::ranges::find_if(
		members, [](const Member& one) { return one.Page == PageKey() && one.IsOpen && IsBelowViewport(one.Window); });
	if (own == members.end())
		return;
	const ImGuiDockNode* shared = PlaceOf(own->Window);
	for (const Member& member : members)
		if (member.Page != PageKey() && IsBelowViewport(member.Window) && !IsInSameRow(PlaceOf(member.Window), shared))
			ImGui::DockBuilderDockWindow(member.Window.c_str(), shared->ID);
}

void Pages::MakePlaces(const std::vector<Member>& members)
{
	for (const Member& member : members)
	{
		if (member.Page == PageKey() || IsKnown(member.Window))
			continue;
		// Where the others lie, or else in the lower half of the viewport.
		const auto other = std::ranges::find_if(members, [](const Member& one) { return IsBelowViewport(one.Window); });
		ImGuiID below = other == members.end() ? 0 : PlaceOf(other->Window)->ID;
		if (!below)
		{
			const ImGuiDockNode* view = PlaceOf(PanelId::Viewport);
			if (!view || view->Windows.empty()) // It is not there itself yet.
				return;
			ImGui::DockBuilderSplitNode(view->ID, ImGuiDir_Down, 0.5f, &below, nullptr);
		}
		ImGui::DockBuilderDockWindow(member.Window.c_str(), below);
	}
}

void Pages::DrawButtons(float& left, float right, float top, float height)
{
	const WindowRegistry& fromPlugins = m_Workspace.Edited.ForWindow();
	float width = 0;
	for (const OwnPage& page : s_Pages)
		width += ButtonWidth(page.Look, page.Name) + Pixels(4);
	for (const PluginPage& page : fromPlugins.Pages())
		width += fromPlugins.FindPage(page.Id) ? ButtonWidth(IconOf(page.Icon), page.Label) + Pixels(4) : 0;
	const bool areNamed = left + width <= right;
	// Whoever drags something, such as a texture out of the Content Browser, gets to another page by waiting on its
	// button. Not with a panel: those are not put onto pages.
	const ImGuiPayload* dragged = ImGui::GetDragDropPayload();
	const bool canTurn = dragged && !dragged->IsDataType(IMGUI_PAYLOAD_TYPE_WINDOW);
	const PageKey now = Now();
	std::optional<PageKey> over, pressed;
	const auto draw = [&](const PageKey& page, std::string_view name, std::string_view id, Icon icon, std::string note)
	{
		ImGui::SetCursorScreenPos({left, top + std::floor((height - FieldHeight()) / 2)});
		if (!areNamed)
			note = note.empty() ? std::string(name) : std::format("{}\n{}", name, note);
		if (Button(std::format("{}###page {}", areNamed ? name : "", id).c_str(), icon, {.IsOn = page == now}, note))
			pressed = page;
		if (canTurn && ImGui::IsMouseHoveringRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax()))
			over = page;
		left = ImGui::GetItemRectMax().x + Pixels(4);
	};
	for (const OwnPage& page : s_Pages)
		draw({page.Page}, page.Name, page.Name, page.Look, page.Note);
	for (const PluginPage& page : fromPlugins.Pages())
		if (fromPlugins.FindPage(page.Id))
			draw({.OfPlugin = page.Id}, page.Label, page.Id, IconOf(page.Icon), page.Note);
	m_HeldFor = over && over == m_HeldOver ? m_HeldFor + ImGui::GetIO().DeltaTime : 0;
	m_HeldOver = over;
	if (pressed)
		TurnTo(*pressed);
	else if (over && m_HeldFor > s_TurnSeconds && over != now)
		TurnTo(*over);
}

} // namespace Engine::Editor::Ui
