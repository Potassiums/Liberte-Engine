#pragma once
// What plugins add to Details: their rows below those of a component or of an asset.
#include "Editor/PluginApi/DetailsPart.h"
#include "Editor/Window/PanelParts.h"

#include <map>

namespace Engine::Editor::Ui
{

class PluginDetails
{
public:
	// Both draw nothing where no plugin has anything for it.
	void DrawBelow(Workspace& workspace, const ComponentType& component, std::span<const EntityId> entities);
	void DrawBelow(Workspace& workspace, const AssetEntry& asset);
	static bool HasAnyFor(const Workspace& workspace, const ComponentType& component);
	static bool HasAnyFor(const Workspace& workspace, const AssetEntry& asset);
	void DrawPictures(nvrhi::ICommandList* commands); // Before the interface that has them in it.

private:
	struct Place
	{
		explicit Place(Workspace& workspace)
			: Parts(workspace)
		{
		}
		uint64_t Number = 0;
		std::string Problem; // Then it is shown in its place, until somebody wants the part to try again.
		PanelParts Parts;
	};
	void Draw(Workspace& workspace, const PluginDetailsPart& part, const DetailsSubject& subject);

	std::map<std::string, Place> m_Places; // By the ids of the parts.
};

} // namespace Engine::Editor::Ui
