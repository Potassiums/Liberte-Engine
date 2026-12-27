#pragma once
// The panels of plugins in the editor's window. They have no number as the engine's own have, because they come and go
// with their plugins: here everything about them goes by their ids. Their places are in the layout like all others.
#include "Editor/Window/Pages.h"
#include "Editor/Window/PanelParts.h"

#include <map>

struct ImGuiWindow;

namespace Engine::Editor
{
struct PluginPanel;
}

namespace Engine::Editor::Ui
{

class PluginPanels
{
public:
	PluginPanels(Workspace& workspace, Pages& pages)
		: m_Workspace(workspace),
		  m_Pages(pages)
	{
	}

	// All that are open, and then runs what these and all other parts of plugins have asked for.
	void Draw();
	void DrawPictures(nvrhi::ICommandList* commands); // Before the interface that has them in it.
	void DrawMenuItems();
	// Opens all of them in these places, as in a layout that has just been made. `below`: for those that lie on a page.
	void DockAll(ImGuiID beside, ImGuiID below);
	bool IsOne(const ImGuiWindow* window) const;

private:
	struct Place
	{
		explicit Place(Workspace& workspace)
			: Parts(workspace)
		{
		}
		uint64_t Number = 0; // Of the panel that was drawn last.
		bool IsOnPage = false;
		std::string Problem;    // Then it is shown in its place, and nobody asks the panel again by themself.
		bool IsInFront = false; // The last time that it was there.
		PanelParts Parts;
	};

	void DrawPanel(const PluginPanel& panel, bool isWanted);
	void OpenAsset();
	void RunAsked();

	Workspace& m_Workspace;
	Pages& m_Pages;
	std::map<std::string, Place> m_Places; // By their ids. Kept while a plugin is away, because it may come back.
	bool m_IsRunning = false;              // A step that the next command may become a part of.
};

} // namespace Engine::Editor::Ui
