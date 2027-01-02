#pragma once
// What to do with an asset that cannot be changed itself: a copy in the project can, and that or another asset takes
// its place everywhere.
#include "Editor/Window/SettingRows.h"
#include "Engine/Assets/Gltf.h"

#include <span>

namespace Engine::Editor::Ui
{

// In a context menu, for these assets. They do nothing before it was drawn: `later` is told what.
void ReplacingItems(Workspace& workspace, const std::vector<AssetId>& assets,
	const std::function<void(std::function<void()> run)>& later);

// In Details, over the whole width from here on.
class ReplacingRows
{
public:
	// False: there is nothing to draw for a file of the project that nothing replaces.
	bool Draw(Workspace& workspace, const AssetEntry& entry);

private:
	SettingRows m_Rows;
};

// Which materials the parts of a model are drawn with, by their names in the file.
class ModelMaterials
{
public:
	void ReadParts(const AssetDatabase& assets, AssetId model);
	bool HasMesh() const { return m_HasMesh; }
	void Draw(Workspace& workspace, AssetId model, ModelSettings settings);

private:
	std::vector<std::string> m_Names;
	bool m_HasMesh = false;
	SettingRows m_Rows;
};

} // namespace Engine::Editor::Ui
