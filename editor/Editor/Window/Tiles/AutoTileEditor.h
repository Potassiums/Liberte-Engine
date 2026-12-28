#pragma once
// The auto tiles of a sheet, in the panel of the Tile Mode: one of them is taken to paint with, one is made of the
// tiles that are chosen in the sheet, and where each of its tiles goes on is marked right on the sheet.
#include "Editor/Window/SettingRows.h"
#include "Editor/Window/Tiles/SheetView.h"

#include <vector>

namespace Engine::Editor::Ui
{

class AutoTileEditor
{
public:
	void DrawButtons(Workspace& workspace, AssetId sheet); // Beside those that flip and turn.
	void DrawStrip(Workspace& workspace, AssetId sheet);   // All there are. Takes no room without any.
	void DrawRows(Workspace& workspace);                   // Of the one that is edited.
	// Between the view's Begin and its End, while the tools say that an auto tile is edited.
	void EditOver(Workspace& workspace, AssetId sheet, const SheetView& view);

private:
	enum class Act : uint8_t
	{
		None,
		Mark, // Where it goes on.
		Choose,
		Add,
		Remove,
	};
	struct Spot // On the sheet.
	{
		int Frame = 0;
		int Side = 0; // As in TileSide, or Center.
	};
	static constexpr int Center = -1;

	static void Write(Workspace& workspace, AssetId sheet, const std::vector<AutoTile>& tiles, const char* label);
	void Make(Workspace& workspace, AssetId sheet); // Of the tiles in the brush.
	void Add(Workspace& workspace, AssetId sheet, const std::string& name, const std::vector<int>& frames);
	void Remove(Workspace& workspace, AssetId sheet, const std::string& name);
	void DrawMenu(Workspace& workspace, AssetId sheet);
	void DrawRowsOf(Workspace& workspace, AssetId sheet, const std::string& before);
	void DrawIsland(Workspace& workspace, AssetId sheet, int autoTile, ImVec2 at, float size) const;

	static std::optional<Spot> SpotAt(const SheetView& view, vec2 pixel);
	AutoTile* Edited(const std::string& name); // Among those that are tried.
	void Begin(const SheetView& view, const std::string& name, const Spot& spot);
	void GoOver(const SheetView& view, const std::string& name, vec2 from, vec2 to);
	void Finish(Workspace& workspace, AssetId sheet, const std::string& name);
	void DrawMarks(const SheetView& view, const AutoTile& tile) const;

	SettingRows m_Rows;
	std::pair<AssetId, std::string> m_RowsOf; // The sheet and the auto tile.
	int m_LastDrawn = 0;                      // The number of the window's picture in which there were rows.
	Act m_Act = Act::None;
	bool m_Joins = false;           // What the marks are set to that the pointer goes over.
	vec2 m_Last{0};                 // Where it was, in pixels of the picture.
	int m_First = 0;                // The frame a drag began on.
	std::vector<int> m_Going;       // Frames that are added when the button is let go.
	std::vector<int> m_Chosen;      // Whose rows are shown.
	std::vector<AutoTile> m_Tried;  // As they will be, while something is dragged.
	std::optional<double> m_Weight; // While it is dragged.
};

} // namespace Engine::Editor::Ui
