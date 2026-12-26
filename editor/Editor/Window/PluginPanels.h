#pragma once
// The panels of plugins in the editor's window. They have no number as the engine's own have, because they come and go
// with their plugins: here everything about them goes by their ids. Their places are in the layout like all others.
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
	explicit PluginPanels(Workspace& workspace)
		: m_Workspace(workspace)
	{
	}

	// All that are open, and then what they asked for.
	void Draw();
	void DrawPictures(nvrhi::ICommandList* commands); // Before the interface that has them in it.
	void DrawMenuItems();
	// Opens all of them in this place, as in a layout that has just been made.
	void DockAll(ImGuiID place);
	bool IsOne(const ImGuiWindow* window) const;

private:
	struct Place
	{
		explicit Place(Workspace& workspace)
			: Parts(workspace)
		{
		}
		uint64_t Number = 0;    // Of the panel that was drawn last.
		std::string Problem;    // Then it is shown in its place, and nobody asks the panel again by themself.
		bool IsInFront = false; // The last time that it was there.
		PanelParts Parts;
	};

	void DrawPanel(const PluginPanel& panel, bool isWanted);
	void DrawProblem(Place& place);
	void RunAsked();
	bool IsOpen(const std::string& id) const;
	void SetOpen(const std::string& id, bool isOpen);

	Workspace& m_Workspace;
	std::map<std::string, Place> m_Places; // By their ids. Kept while a plugin is away, because it may come back.
	std::string m_ToFront;                 // An id.
	bool m_IsRunning = false;              // A step that the next command may become a part of.
};

} // namespace Engine::Editor::Ui
