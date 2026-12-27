#pragma once
// One of the places the window is made of. Each is a window of Dear ImGui that can be moved, put beside others or
// closed.
#include "Editor/Window/Workspace.h"

struct ImGuiDockNode;
struct ImGuiWindow;

namespace Engine::Editor::Ui
{

struct PanelText
{
	const char* Name;
	Icon Look;
	ActionId Shown;
};
const PanelText& TextOf(PanelId panel);
ImGuiWindow* WindowOf(PanelId panel); // Null: it was never open.
bool IsSeen(PanelId panel);           // Open, and in front in its place.
// The dock it lies in, also if it is not drawn just now or was not drawn yet. Null: it is on its own.
const ImGuiDockNode* PlaceOf(PanelId panel);
// The same for any window by its name, as PanelName gives it.
bool IsSeen(const std::string& window);
const ImGuiDockNode* PlaceOf(const std::string& window);
bool IsKnown(const std::string& window); // It is there, or the layout says where it is to be.

class Panel
{
public:
	virtual ~Panel() = default;
	// Between Begin and End of its window, whose padding is zero. Only while it can be seen.
	virtual void Draw(Workspace& workspace) = 0;
	// In every picture, also while it is closed or behind another one.
	virtual void Update(Workspace&) {}
};

} // namespace Engine::Editor::Ui
