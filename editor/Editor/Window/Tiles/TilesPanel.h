#pragma once
// The panel of the Tile Mode: which map is painted, with which sheet, and the sheet itself to choose tiles from.
#include "Editor/Window/Panel.h"
#include "Editor/Window/SettingRows.h"
#include "Editor/Window/Tiles/AutoTileEditor.h"
#include "Editor/Window/Tiles/LayerList.h"
#include "Editor/Window/Tiles/SheetView.h"

namespace Engine::Editor::Ui
{

class TilesPanel final : public Panel
{
public:
	void Draw(Workspace& workspace) override;

private:
	void DrawCutting(Workspace& workspace, AssetId sheet); // How large a tile is.
	void DrawTurning(Workspace& workspace, AssetId sheet);
	void ChooseTiles(Workspace& workspace); // With the mouse, over the sheet.
	void DrawSheet(Workspace& workspace, AssetId sheet);
	void DrawChosen(const Workspace& workspace) const;

	LayerList m_Layers;
	SettingRows m_Rows;
	SheetView m_Sheet;
	AutoTileEditor m_AutoTiles;
	std::optional<vec2> m_Cell;       // While its size is dragged: a picture is read anew only when that is done.
	std::optional<ivec2> m_FirstCell; // Of the sheet, while several tiles are chosen with one drag.
};

} // namespace Engine::Editor::Ui
