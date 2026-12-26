#pragma once
// The panels that plugins add to the editor's window. The window looks here in every picture for what there is, so
// nobody has to tell it that a plugin came or went.
#include "Editor/PluginApi/PanelView.h"
#include "Engine/Core/Result.h"

namespace Engine::Editor
{

struct PluginPanel
{
	std::string Id; // "<plugin>/<Panel>"
	std::string Label;
	std::string Note;
	std::string Owner; // The plugin's id.
	ViewIcon Icon = ViewIcon::Panel;
	uint64_t Number = 0; // Another one each time it is added, also when its plugin is only loaded anew.
	std::function<EditorHost&()> Host;
	std::function<Result<void>(PanelView& view)> Draw; // Through the plugin's guard.
};

class PanelRegistry
{
public:
	Result<void> AddOf(std::string_view owner, const PanelText& text, std::function<EditorHost&()> host,
		std::function<Result<void>(PanelView& view)> draw);
	void RemoveOwner(std::string_view owner);
	const std::vector<PluginPanel>& All() const { return m_Panels; } // As they were added.

private:
	std::vector<PluginPanel> m_Panels;
	uint64_t m_LastNumber = 0;
};

} // namespace Engine::Editor
