#pragma once
// The Tile Mode: what the mouse paints on a map of tiles in the viewport, and with what. Whatever it does goes through
// the commands that an agent uses as well, and each stroke is one step to undo.
#include "Editor/Tiles/TileBrush.h"
#include "Editor/View/ViewCamera.h"
#include "Editor/Window/Workspace.h"

#include <optional>

namespace Engine::Editor::Ui
{

enum class TileToolId : uint8_t
{
	Brush,
	Rectangle,
	Fill,
	Eraser,
	Picker,
	Count
};
inline constexpr size_t s_TileToolCount = static_cast<size_t>(TileToolId::Count);

struct TileToolText
{
	const char* Name;
	Icon Look;
	ImGuiKey Key;
	const char* Note;
};
const TileToolText& TextOf(TileToolId tool);

class TileTools
{
public:
	explicit TileTools(Workspace& workspace)
		: m_Workspace(workspace)
	{
	}

	bool IsInUse() const; // Its mode is chosen, and nothing is played.
	void Update();        // Once in every picture, before anything is drawn.
	bool UseKeys();       // True: none are left for the rest of the window.
	const char* Help() const;

	TileToolId Tool() const { return m_Tool; }
	void Choose(TileToolId tool) { m_Tool = tool; }
	const TileBrush& Brush() const { return m_Brush; }
	void Take(TileBrush brush); // Into the hand, to paint with.
	// The auto tile in the hand, by its name in the sheet. Empty: the brush is.
	const std::string& AutoTile() const { return m_AutoTile; }
	void TakeAutoTile(std::string name);
	// Its tiles are chosen and changed over the sheet in the panel.
	bool EditsAutoTile() const { return m_EditsAutoTile && !m_AutoTile.empty(); }
	void EditAutoTile(bool edits) { m_EditsAutoTile = edits; }
	void FlipX() { m_Brush.FlipX(); }
	void FlipY() { m_Brush.FlipY(); }
	void Turn(int quarters = 1); // Counter-clockwise.

	// All maps of the scene, in the outliner's order, and the one that is painted. Null: the first stroke makes one.
	std::vector<EntityId> Maps() const;
	EntityId Map() const;
	void Use(EntityId map); // Null: a new one.
	// The picture with the tiles, of that map or for the one that is made.
	AssetId Sheet() const;
	void SetSheet(AssetId sheet);

	struct Look // Of the viewport.
	{
		ViewPicture Seen;
		ImVec2 Low, High;
		bool IsOver = false;           // The mouse is over it, and not over a button.
		bool IsFree = false;           // It does nothing else there.
		std::optional<ImVec2> Pressed; // Where a stroke begins in this picture.
	};
	void Use(const Look& look);
	void DrawOver(const Look& look) const;

private:
	struct Plane // Of the map's cells, in the world.
	{
		mat4 WorldFromMap{1.0f};
		vec2 Cell{1.0f};
		vec3 At(vec2 cell) const { return vec3(WorldFromMap * vec4(cell * Cell, 0, 1)); }
	};
	struct Stroke
	{
		TileToolId Tool;
		bool Erases;
		ivec2 First, Last; // Cells the pointer was in.
		uint64_t Before;   // The state of the history.
	};

	const AutoTileRules& Rules() const { return m_Workspace.Edited.Shapes().SheetOf(Sheet()).AutoTiles; }
	TileBrush Hand() const;        // What is painted with: the brush, or one cell of the auto tile.
	const TileMap& MapNow() const; // An empty one if there is none.
	Plane PlaneNow() const;
	std::optional<ivec2> CellAt(const Look& look, ImVec2 pointer) const;
	bool Erases() const; // With what is held and chosen now.
	TileToolId ToolNow() const;
	TileBrush BrushOf(TileToolId tool) const; // The eraser takes one cell after the other.

	void Begin(ivec2 cell);
	void GoOn();
	void Finish();
	void TakeBack();
	void EndStroke(); // What is dragged next has nothing to do with it.
	void FillArea(ivec2 cell, bool erases);
	void FillRectangle(ivec2 from, ivec2 to, bool erases);
	void Pick(ivec2 from, ivec2 to);

	bool HasMap(const char* label); // Makes one if there is none.
	// Both are false if it was refused, which has been said then.
	bool Put(const CellTiles& tiles, const char* label);
	bool PutOne(const char* command, Json arguments, int tile, const char* label);

	void DrawCells(ImDrawList* list, const Look& look, const Plane& plane) const;
	void DrawBrush(ImDrawList* list, const Look& look, const Plane& plane) const;

	Workspace& m_Workspace;
	TileToolId m_Tool = TileToolId::Brush;
	TileBrush m_Brush;
	std::string m_AutoTile;
	bool m_EditsAutoTile = false;
	EntityId m_Map; // That was painted last.
	AssetId m_Sheet;
	bool m_WantsNew = false;
	uint64_t m_Revision = 0; // Of the assets, when the brush and the sheet were looked at.
	AssetId m_Looked;
	std::optional<ivec2> m_Pointed;
	std::optional<Stroke> m_Stroke;
};

} // namespace Engine::Editor::Ui
