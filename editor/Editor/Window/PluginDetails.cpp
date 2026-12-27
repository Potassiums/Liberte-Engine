#include "Editor/Window/PluginDetails.h"

#include "Editor/Window/Widgets.h"
#include "Engine/Plugin/WorldPort.h"

#include <algorithm>

namespace Engine::Editor::Ui
{

void PluginDetails::DrawBelow(Workspace& workspace, const ComponentType& component, std::span<const EntityId> entities)
{
	// Given on as a view, which changes nothing.
	const WorldPort world(const_cast<World&>(workspace.Edited.Shown()));
	for (const PluginDetailsPart& part : workspace.Edited.ForWindow().DetailsParts())
		if (part.Component == component.Name)
			Draw(workspace, part, {.World = world, .Entities = entities});
}

void PluginDetails::DrawBelow(Workspace& workspace, const AssetEntry& asset)
{
	const WorldPort world(const_cast<World&>(workspace.Edited.Shown()));
	for (const PluginDetailsPart& part : workspace.Edited.ForWindow().DetailsParts())
		if (part.AssetKind == asset.Kind)
			Draw(workspace, part, {.World = world, .Asset = asset.Id});
}

bool PluginDetails::HasAnyFor(const Workspace& workspace, const ComponentType& component)
{
	return std::ranges::any_of(workspace.Edited.ForWindow().DetailsParts(),
		[&](const PluginDetailsPart& part) { return part.Component == component.Name; });
}

bool PluginDetails::HasAnyFor(const Workspace& workspace, const AssetEntry& asset)
{
	return std::ranges::any_of(workspace.Edited.ForWindow().DetailsParts(),
		[&](const PluginDetailsPart& part) { return part.AssetKind == asset.Kind; });
}

void PluginDetails::Draw(Workspace& workspace, const PluginDetailsPart& part, const DetailsSubject& subject)
{
	Place& place = m_Places.try_emplace(part.Id, workspace).first->second;
	if (std::exchange(place.Number, part.Number) != part.Number)
		place.Problem.clear(); // Its plugin was loaded anew, maybe without the mistake.
	ImGui::PushID(part.Id.c_str());
	if (!place.Problem.empty())
	{
		if (DrawProblem(place.Problem))
			place.Problem.clear();
		ImGui::Dummy({1, Pixels(6)});
	}
	else if (const Result<void> good = place.Parts.Draw(part.Id, part.Host, PanelParts::Room::Rows,
				 [&] { return workspace.Edited.CallPlugin([&] { return part.Draw(place.Parts, subject); }, true); });
		!good)
	{
		place.Problem = Sentence(good.GetError().Describe());
		workspace.StayAwake();
	}
	ImGui::PopID();
}

void PluginDetails::DrawPictures(nvrhi::ICommandList* commands)
{
	for (auto& [id, place] : m_Places)
		place.Parts.Pictures().Upload(commands);
}

} // namespace Engine::Editor::Ui
