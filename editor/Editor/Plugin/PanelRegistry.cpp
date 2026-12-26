#include "Editor/Plugin/PanelRegistry.h"

#include <algorithm>
#include <format>

namespace Engine::Editor
{

Result<void> PanelRegistry::AddOf(std::string_view owner, const PanelText& text, std::function<EditorHost&()> host,
	std::function<Result<void>(PanelView&)> draw)
{
	std::string id = std::format("{}/{}", owner, text.Id);
	if (!IsGoodName(text.Id))
		return Error{std::format("'{}' is no name for a panel: it takes letters and digits, a letter first", text.Id)};
	if (text.Label.empty())
		return Error{std::format("the panel {} needs a Label", id)};
	if (std::ranges::find(m_Panels, id, &PluginPanel::Id) != m_Panels.end())
		return Error{std::format("there already is a panel '{}'", id)};
	m_Panels.push_back({.Id = std::move(id),
		.Label = std::string(text.Label),
		.Note = std::string(text.Note),
		.Owner = std::string(owner),
		.Icon = text.Icon,
		.Number = ++m_LastNumber,
		.Host = std::move(host),
		.Draw = std::move(draw)});
	return {};
}

void PanelRegistry::RemoveOwner(std::string_view owner)
{
	std::erase_if(m_Panels, [&](const PluginPanel& panel) { return panel.Owner == owner; });
}

} // namespace Engine::Editor
