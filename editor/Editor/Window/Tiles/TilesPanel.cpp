#include "Editor/Window/Tiles/TilesPanel.h"

#include "Editor/Window/Tiles/TileTools.h"
#include "Editor/Window/Widgets.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <unordered_set>

namespace Engine::Editor::Ui
{

namespace
{

constexpr float RowPoints = 28; // Of SettingRows.

} // namespace

void TilesPanel::DrawMaps(Workspace& workspace)
{
	TileTools& tools = workspace.TilePainter();
	const World& world = workspace.Edited.Shown();
	const std::vector<EntityId> maps = tools.Maps();
	std::vector<std::string> names;
	for (const EntityId map : maps)
		names.push_back(world.NameOf(world.Find(map)));
	std::vector<RowChoice> choices;
	for (const std::string& name : names)
		choices.push_back({name.c_str(), ""});
	choices.push_back({"New Map", "It is made with the first tile that is painted"});
	size_t index = static_cast<size_t>(std::ranges::find(maps, tools.Map()) - maps.begin());
	if (m_Rows.Choice("Map", index, choices))
		tools.Use(index < maps.size() ? maps[index] : EntityId());
}

void TilesPanel::DrawCutting(Workspace& workspace, AssetId sheet)
{
	const SheetShape& shape = workspace.Edited.Shapes().SheetOf(sheet);
	const bool isCut = shape.Sheet.CellSize.x > 0 && shape.Sheet.CellSize.y > 0;
	const vec2 now = isCut ? shape.Sheet.CellSize : vec2(shape.Picture), picture(shape.Picture);
	vec2 size = m_Cell.value_or(now);
	bool isDone = false, isTakenBack = false;
	constexpr const char* names[] = {"Tile Width", "Tile Height"};
	for (int axis = 0; axis < 2; axis++)
	{
		int pixels = static_cast<int>(size[axis]);
		const Edit edit = m_Rows.Whole(names[axis], pixels, {.Low = 1, .High = double(picture[axis]), .Unit = "px"});
		if (edit.IsChanged)
			size[axis] = static_cast<float>(pixels);
		if (edit.IsChanged && !isCut && axis == 0)
			size.y = std::min(size.x, picture.y); // Most tiles are square.
		if (edit)
			m_Cell = size;
		isDone |= edit.IsDone;
		isTakenBack |= edit.IsTakenBack;
	}
	if (isTakenBack)
		m_Cell.reset();
	if (!isDone || !m_Cell)
		return;
	Json values = Json::MakeObject({{"Sheet.CellSize", ToJson(*m_Cell)}});
	if (!isCut) // So that a tile is a metre wide, as the grid and the player are measured.
		values.Set("Sheet.PixelsPerMetre", m_Cell->x);
	if (*m_Cell != now)
		workspace.Run("Asset.Set", Json::MakeObject({{"Asset", sheet.ToText()}, {"Values", std::move(values)}}),
			{.Label = "Size of the tiles"});
	m_Cell.reset();
}

void TilesPanel::DrawTurning(Workspace& workspace, AssetId sheet)
{
	TileTools& tools = workspace.TilePainter();
	const float left = ImGui::GetCurrentWindow()->InnerRect.Min.x + Pixels(8), top = ImGui::GetCursorScreenPos().y;
	const ButtonLook look{.IsEnabled = tools.AutoTile().empty()}; // Which chooses how its tiles lie.
	ImGui::SetCursorScreenPos({left, top + Pixels(4)});
	if (Button("##flip x", Icon::Mirror, look, "Flip sideways", "X"))
		tools.FlipX();
	ImGui::SameLine(0, Pixels(2));
	if (Button("##flip y", Icon::MirrorY, look, "Flip upside down", "Y"))
		tools.FlipY();
	ImGui::SameLine(0, Pixels(2));
	if (Button("##turn", Icon::Undo, look, "Turn to the left\nShift+Z: to the right", "Z"))
		tools.Turn();
	ImGui::SameLine(0, Pixels(10));
	m_AutoTiles.DrawButtons(workspace, sheet);
	ImGui::SetCursorScreenPos({left, top + FieldHeight() + Pixels(8)});
	ImGui::Dummy({1, 0});
}

// What is chosen, in the sheet: a frame around tiles that lie there as they are painted, else each of them.
void TilesPanel::DrawChosen(const Workspace& workspace) const
{
	const SheetShape& shape = m_Sheet.Shape();
	ImDrawList* list = ImGui::GetWindowDrawList();
	std::unordered_set<int> seen;
	const TileTools& tools = workspace.TilePainter();
	if (const int autoTile = shape.AutoTiles.Find(tools.AutoTile()); autoTile != AutoTileRules::None)
		for (const AutoTileFrame& frame : shape.Sheet.AutoTiles[static_cast<size_t>(autoTile)].Frames)
			seen.insert(frame.Frame);
	else
		for (const int tile : tools.Brush().Tiles)
			if (tile != Tile::Nothing)
				seen.insert(Tile::Unpack(tile).Frame);
	vec2 low(std::numeric_limits<float>::max()), high(0);
	float covered = 0;
	std::vector<SpriteFrame> frames;
	for (const int number : seen)
		if (const std::optional<SpriteFrame> frame = shape.Sheet.FrameAt(number, shape.Picture))
		{
			low = glm::min(low, frame->At);
			high = glm::max(high, frame->At + frame->Size);
			covered += (frame->Size.x + shape.Sheet.Spacing.x) * (frame->Size.y + shape.Sheet.Spacing.y);
			frames.push_back(*frame);
		}
	const auto mark = [&](vec2 from, vec2 to)
	{
		const ImVec2 a = m_Sheet.ToScreen(from), b = m_Sheet.ToScreen(to);
		list->AddRectFilled(a, b, Fade(s_Colors.Accent, 0.22f));
		list->AddRect({a.x - 1, a.y - 1}, {b.x + 1, b.y + 1}, IM_COL32(0, 0, 0, 160), 0, Pixels(3));
		list->AddRect({a.x - 1, a.y - 1}, {b.x + 1, b.y + 1}, s_Colors.AccentHot, 0, Pixels(1.5f));
	};
	const vec2 all = high - low + shape.Sheet.Spacing;
	if (!frames.empty() && std::abs(all.x * all.y - covered) < 0.5f)
		mark(low, high);
	else
		for (const SpriteFrame& frame : frames)
			mark(frame.At, frame.At + frame.Size);
}

void TilesPanel::ChooseTiles(Workspace& workspace)
{
	TileTools& tools = workspace.TilePainter();
	const SheetShape& shape = m_Sheet.Shape();
	const ImVec2 mouse = ImGui::GetIO().MousePos;
	const uvec2 cells = shape.Sheet.Cells(shape.Picture);
	const bool isGrid = shape.Sheet.Frames.empty();
	const auto cellAt = [&]() -> std::optional<ivec2>
	{
		const std::optional<int> frame = m_Sheet.FrameAt(m_Sheet.ToPixels(mouse));
		return frame && isGrid ? std::optional(ivec2(*frame % int(cells.x), *frame / int(cells.x))) : std::nullopt;
	};
	if (m_Sheet.IsPressed())
	{
		m_FirstCell = cellAt();
		if (const std::optional<int> frame = m_Sheet.FrameAt(m_Sheet.ToPixels(mouse)))
			tools.Take({.Size = ivec2(1), .Tiles = {*frame}});
	}
	if (m_FirstCell && ImGui::IsMouseDown(ImGuiMouseButton_Left))
	{
		// As far as the pointer is, also past the edge.
		const vec2 step = shape.Sheet.CellSize + shape.Sheet.Spacing;
		const ivec2 at = glm::clamp(
			ivec2(glm::floor((m_Sheet.ToPixels(mouse) - shape.Sheet.Margin) / step)), ivec2(0), ivec2(cells) - 1);
		const ivec2 low = glm::min(at, *m_FirstCell), size = glm::max(at, *m_FirstCell) - low + 1;
		TileBrush brush{.Size = size, .Tiles = {}};
		for (int y = size.y - 1; y >= 0; y--) // Its lowest row is the first.
			for (int x = 0; x < size.x; x++)
				brush.Tiles.push_back((low.y + y) * int(cells.x) + low.x + x);
		if (size != ivec2(1) || tools.Brush().Size != size)
			tools.Take(std::move(brush));
	}
	else
		m_FirstCell.reset();
	if (m_Sheet.IsUnderMouse())
		if (const std::optional<int> frame = m_Sheet.FrameAt(m_Sheet.ToPixels(mouse)))
		{
			const SpriteFrame look = *shape.Sheet.FrameAt(*frame, shape.Picture);
			ImGui::GetWindowDrawList()->AddRect(m_Sheet.ToScreen(look.At), m_Sheet.ToScreen(look.At + look.Size),
				Fade(s_Colors.Bright, 0.8f), 0, Pixels(1));
		}
	DrawChosen(workspace);
}

void TilesPanel::DrawSheet(Workspace& workspace, AssetId sheet)
{
	TileTools& tools = workspace.TilePainter();
	const ImVec2 room = ImGui::GetContentRegionAvail();
	SpriteSheet cuts = workspace.Edited.Shapes().SheetOf(sheet).Sheet;
	if (m_Cell)
		cuts.CellSize = *m_Cell;
	m_Sheet.Begin(workspace, sheet, room, m_Cell ? &cuts : nullptr);
	const SheetShape& shape = m_Sheet.Shape();
	if (shape.IsPlain())
		EmptyNote(Icon::Tiles, "No tiles yet", "Drop a picture with tiles here");
	else if (workspace.IsEditing())
	{
		if (tools.EditsAutoTile() && !m_Cell)
			m_AutoTiles.EditOver(workspace, sheet, m_Sheet);
		else
			ChooseTiles(workspace);
	}
	m_Sheet.End();
	if (!ImGui::BeginDragDropTarget())
		return;
	const ImGuiPayload* payload = ImGui::GetDragDropPayload();
	const AssetEntry* dragged = payload && payload->IsDataType(s_AssetPayload)
									? workspace.Edited.Assets().Find(*static_cast<const AssetId*>(payload->Data))
									: nullptr;
	if (dragged && dragged->Kind == Texture::s_AssetKind && ImGui::AcceptDragDropPayload(s_AssetPayload))
		tools.SetSheet(dragged->Id);
	ImGui::EndDragDropTarget();
}

void TilesPanel::Draw(Workspace& workspace)
{
	TileTools& tools = workspace.TilePainter();
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
	AssetId sheet = tools.Sheet();
	const SheetShape& shape = workspace.Edited.Shapes().SheetOf(sheet);
	const bool isCuttable = !shape.IsPlain() && shape.Sheet.Frames.empty();
	ImGui::BeginChild("rows", {0, Pixels(RowPoints) * (isCuttable ? 4.0f : 2.0f)}, 0, ImGuiWindowFlags_NoNavInputs);
	ImGui::BeginDisabled(!workspace.IsEditing());
	m_Rows.Begin(workspace);
	DrawMaps(workspace);
	if (m_Rows.Asset("Sheet", sheet, Texture::s_AssetKind, "None"))
	{
		m_Cell.reset();
		tools.SetSheet(sheet);
	}
	else if (isCuttable)
		DrawCutting(workspace, sheet);
	m_Rows.End();
	ImGui::EndDisabled();
	ImGui::EndChild();
	sheet = tools.Sheet();
	DrawTurning(workspace, sheet);
	m_AutoTiles.DrawStrip(workspace, sheet);
	if (tools.EditsAutoTile() && workspace.IsEditing())
		m_AutoTiles.DrawRows(workspace, sheet);
	DrawSheet(workspace, sheet);
	ImGui::PopStyleVar();
}

} // namespace Engine::Editor::Ui
