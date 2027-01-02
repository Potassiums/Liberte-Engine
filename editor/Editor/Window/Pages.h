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

	// Before the docks are laid out: the panels of the page that was left give up their tabs.
	void Leave();
	// Before the panels are drawn. Goes to where the panel that is wanted lies, and away from a page without any.
	void Update();
	// After all panels: gives the front of a page that was just turned to back to what was there. False: it was not.
	bool Finish();
	// It is open, but belongs to a page that is not shown.
	bool IsAway(PanelId panel) const;
	bool IsAway(const PluginPanel& panel) const;
	PageKey Now() const;
	// `left`: after them. Where they would reach beyond `right` they show their icons only.
	void DrawButtons(float& left, float right, float top, float height);
	void TurnTo(const PageKey& page);
	void Reset(); // The layout is made anew. What was in front before counts no longer.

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
	// It lies below the viewport and its page is not the one that was chosen.
	bool IsElsewhere(const PageKey& page, const std::string& window) const;
	// The same, but not yet in the picture in which its page is left.
	bool IsAway(const PageKey& page, const std::string& window) const;
	void ShareOneDock(const std::vector<Member>& members); // In a layout from when each page had one of its own.
	// For panels that a layout does not know yet, because it is older than they are.
	void MakePlaces(const std::vector<Member>& members);

	Workspace& m_Workspace;
	std::optional<PageKey> m_Shown;        // In the last picture. At first as the settings have it from the last time.
	std::map<PageKey, PanelKey> m_InFront; // Of each page, when it was left.
	std::string m_Returned;                // The window that comes to the front with its page.
	// Is drawn once more, behind it those of the new page for the first time: a window only has a tab in the picture
	// after that. Without it the dock would be empty for a moment.
	std::optional<PageKey> m_Left;
	bool m_IsReplaced = false; // That picture is over, and it can go.
	bool m_IsDockShared = false;
	std::optional<PageKey> m_HeldOver; // Something that is dragged is held over its button,
	float m_HeldFor = 0;               // for so many seconds.
};

} // namespace Engine::Editor::Ui
