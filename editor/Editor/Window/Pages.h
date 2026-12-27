#pragma once
// The buttons at the left end of the status bar: what lies below the viewport is the General page with the Content
// Browser, the Shader Editor, the Animation page, the Interface page, or a page that a plugin brought. All of them lie
// in the same dock, so that it stays as high as the user made it, and the panels of the pages that are not shown are
// left out. What somebody has put elsewhere is no part of this and stays.
#include "Editor/Window/Workspace.h"

#include <map>

struct ImGuiDockNode;

namespace Engine::Editor
{
struct PluginPanel;
}

namespace Engine::Editor::Ui
{

// One of the engine's own, or one of a plugin's.
struct PageKey
{
	WindowPage Own = WindowPage::General;
	std::string OfPlugin = {}; // Its id. Empty: it is Own.

	auto operator<=>(const PageKey&) const = default;
};
struct PanelKey
{
	PanelId Own = PanelId::Count;
	std::string OfPlugin = {}; // Likewise.

	bool operator==(const PanelKey&) const = default;
};

class Pages
{
public:
	explicit Pages(Workspace& workspace)
		: m_Workspace(workspace)
	{
	}

	// Before the panels are drawn. Goes to where the panel that is wanted lies, and away from a page without any.
	void Update();
	// It is open, but belongs to a page that is not shown.
	bool IsAway(PanelId panel) const;
	bool IsAway(const PluginPanel& panel) const;
	PageKey Now() const;
	// `left`: after them. Where they would reach beyond `right` they show their icons only.
	void DrawButtons(float& left, float right, float top, float height);
	void TurnTo(const PageKey& page);
	void Reset(); // The layout is made anew. What was in front before counts no longer.
	// Once: which panel has to be brought to the front again, now that it is there.
	std::optional<PanelKey> TakeReturned() { return std::exchange(m_Returned, {}); }

private:
	struct Member // A panel that lies on a page.
	{
		PanelKey Panel;
		PageKey Page;
		std::string Window; // Its name for Dear ImGui.
		bool IsOpen = false;
	};
	void BringToFront(const PageKey& page); // What was in front there when it was left.
	std::vector<Member> Members() const;
	bool IsAway(const Member& member) const;
	void ShareOneDock(const std::vector<Member>& members); // In a layout from when each page had one of its own.
	// For panels that a layout does not know yet, because it is older than they are.
	void MakePlaces(const std::vector<Member>& members);

	Workspace& m_Workspace;
	std::optional<PageKey> m_Shown;        // In the last picture. At first as the settings have it from the last time.
	std::map<PageKey, PanelKey> m_InFront; // Of each page, when it was left.
	std::optional<PanelKey> m_Returned;
	bool m_IsDockShared = false;
	std::optional<PageKey> m_HeldOver; // Something that is dragged is held over its button,
	float m_HeldFor = 0;               // for so many seconds.
};

} // namespace Engine::Editor::Ui
