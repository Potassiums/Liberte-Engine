#include "Editor/Window/Tiles/AutoTileEditor.h"

#include "Editor/Window/ItemBook.h"
#include "Editor/Window/Tiles/SheetPictures.h"
#include "Editor/Window/Tiles/TileTools.h"
#include "Editor/Window/Widgets.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <functional>
#include <limits>

namespace Engine::Editor::Ui
{

namespace
{

constexpr float ChipHeight = 30; // Points.
constexpr float ChipGap = 4;
constexpr int MostChipRows = 3; // Of more the strip is scrolled.
constexpr float RowPoints = 28; // Of SettingRows.

template <class Range, class Value, class Projection = std::identity>
bool Has(const Range& range, const Value& value, Projection projection = {})
{
	return std::ranges::find(range, value, projection) != std::ranges::end(range);
}

const AutoTile* FindAutoTile(const std::vector<AutoTile>& tiles, const std::string& name)
{
	const auto found = std::ranges::find(tiles, name, &AutoTile::Name);
	return found == tiles.end() ? nullptr : &*found;
}

std::string FreeAutoTileName(const std::vector<AutoTile>& tiles)
{
	std::string name = "Auto Tile";
	for (int i = 2; FindAutoTile(tiles, name); i++)
		name = std::format("Auto Tile {}", i);
	return name;
}

// A corner is only seen between two sides, so it brings them along, and goes with them.
uint8_t WithMark(uint8_t sides, int side, bool joins)
{
	if (!joins)
		return DropLooseCorners(static_cast<uint8_t>(sides & ~(1 << side)));
	const auto add = [&](int one) { sides |= static_cast<uint8_t>(1 << one); };
	add(side);
	using namespace TileSide;
	if (side == UpLeft || side == UpRight)
		add(Up);
	if (side == DownLeft || side == DownRight)
		add(Down);
	if (side == UpLeft || side == DownLeft)
		add(Left);
	if (side == UpRight || side == DownRight)
		add(Right);
	return sides;
}

uint8_t SidesOf(const AutoTileFrame& frame)
{
	return DropLooseCorners(ReadSides(frame.Around).value_or(TileSide::All));
}

} // namespace

// --- what is changed ---

void AutoTileEditor::Write(Workspace& workspace, AssetId sheet, const std::vector<AutoTile>& tiles, const char* label)
{
	workspace.Run("Asset.Set",
		Json::MakeObject(
			{{"Asset", sheet.ToText()}, {"Values", Json::MakeObject({{"Sheet.AutoTiles", ToJson(tiles)}})}}),
		{.Label = label});
}

void AutoTileEditor::Add(Workspace& workspace, AssetId sheet, const std::string& name, const std::vector<int>& frames)
{
	const std::optional<Json> made = workspace.Run("Sheet.AddAutoTile",
		Json::MakeObject({{"Texture", sheet.ToText()}, {"Name", name}, {"Frames", ToJson(frames)}}));
	if (!made)
		return;
	TileTools& tools = workspace.TilePainter();
	tools.TakeAutoTile(name);
	if (made->Find("IsSure")->AsBool())
		return;
	tools.EditAutoTile(true);
	workspace.Say("Not every edge could be recognized. Check the marks on the tiles");
}

void AutoTileEditor::Make(Workspace& workspace, AssetId sheet)
{
	std::vector<int> frames;
	for (const int tile : workspace.TilePainter().Brush().Tiles)
		if (tile != Tile::Nothing)
			frames.push_back(Tile::Unpack(tile).Frame);
	std::ranges::sort(frames);
	Add(workspace, sheet, FreeAutoTileName(workspace.Edited.Shapes().SheetOf(sheet).Sheet.AutoTiles), frames);
}

void AutoTileEditor::Remove(Workspace& workspace, AssetId sheet, const std::string& name)
{
	std::vector<AutoTile> tiles = workspace.Edited.Shapes().SheetOf(sheet).Sheet.AutoTiles;
	std::erase_if(tiles, [&](const AutoTile& tile) { return tile.Name == name; });
	for (AutoTile& tile : tiles)
	{
		std::erase(tile.JoinsWith, name);
		for (AutoTileFrame& frame : tile.Frames)
			if (frame.Against == name)
				frame.Against.clear();
	}
	Write(workspace, sheet, tiles, "Remove an auto tile");
}

// --- the buttons and the strip ---

void AutoTileEditor::DrawButtons(Workspace& workspace, AssetId sheet)
{
	TileTools& tools = workspace.TilePainter();
	const bool canChange = workspace.IsEditing() && !workspace.Edited.Shapes().SheetOf(sheet).IsPlain();
	if (!tools.AutoTile().empty())
	{
		if (Button("##edit auto tile", Icon::Rename, {.IsOn = tools.EditsAutoTile(), .IsEnabled = canChange},
				"Edit the auto tile\nMark where its tiles continue, add and remove tiles"))
			tools.EditAutoTile(!tools.EditsAutoTile());
		return;
	}
	if (Button("Auto Tile###make auto tile", Icon::AutoTile, {.IsEnabled = canChange && !tools.Brush().IsEmpty()},
			"Create an auto tile from the selected tiles\nIts edges and corners are chosen automatically while you "
			"paint"))
		Make(workspace, sheet);
}

// A small area of it, as it would be painted.
void AutoTileEditor::DrawIsland(Workspace& workspace, AssetId sheet, int autoTile, ImVec2 at, float size) const
{
	const SheetShape& shape = workspace.Edited.Shapes().SheetOf(sheet);
	const ImTextureID picture = workspace.Sheets().Find(sheet, true);
	if (picture == ImTextureID_Invalid)
	{
		DrawIcon(ImGui::GetWindowDrawList(), Icon::AutoTile, at, size, s_Colors.Dim);
		return;
	}
	const int tile = AutoTileRules::Choice(autoTile);
	const CellTile cells[] = {{{0, 0}, tile}, {{1, 0}, tile}, {{0, 1}, tile}, {{1, 1}, tile}};
	const vec2 all(shape.Picture);
	const float half = std::floor(size / 2);
	for (const auto& [cell, number] : shape.AutoTiles.Choose(TileMap(), cells))
		if (const std::optional<SpriteFrame> frame = shape.Sheet.FrameAt(number, shape.Picture))
		{
			const ImVec2 low(at.x + float(cell.x) * half, at.y + float(1 - cell.y) * half);
			const vec2 from = frame->At / all, to = (frame->At + frame->Size) / all;
			ImGui::GetWindowDrawList()->AddImage(
				ImTextureRef(picture), low, {low.x + half, low.y + half}, {from.x, from.y}, {to.x, to.y});
		}
}

void AutoTileEditor::DrawStrip(Workspace& workspace, AssetId sheet)
{
	TileTools& tools = workspace.TilePainter();
	const std::vector<AutoTile> tiles =
		workspace.Edited.Shapes().SheetOf(sheet).Sheet.AutoTiles; // The menu changes them.
	if (tiles.empty())
		return;
	const float height = Pixels(ChipHeight), gap = Pixels(ChipGap), island = height - Pixels(6), side = Pixels(8);
	const float room = ImGui::GetContentRegionAvail().x - 2 * side;
	std::vector<ImVec2> places;
	std::vector<float> widths;
	ImVec2 next(0, 0);
	for (const AutoTile& tile : tiles)
	{
		const float width = std::min(island + TextWidth(tile.Name) + Pixels(20), room);
		if (next.x > 0 && next.x + width > room)
			next = {0, next.y + height + gap};
		places.push_back(next);
		widths.push_back(width);
		next.x += width + gap;
	}
	const float rows = (next.y + height + gap) / (height + gap);
	ImGui::BeginChild(
		"auto tiles", {0, std::min(rows, float(MostChipRows)) * (height + gap) + gap}, 0, ImGuiWindowFlags_NoNavInputs);
	const ImVec2 corner = ImGui::GetCursorScreenPos();
	ImDrawList* list = ImGui::GetWindowDrawList();
	bool opensMenu = false;
	for (size_t i = 0; i < tiles.size(); i++)
	{
		const std::string& name = tiles[i].Name;
		const ImVec2 low(corner.x + side + places[i].x, corner.y + places[i].y),
			high(low.x + widths[i], low.y + height);
		ImGui::SetCursorScreenPos(low);
		ImGui::PushID(static_cast<int>(i));
		if (ImGui::InvisibleButton("auto tile", {widths[i], height}))
			tools.TakeAutoTile(name);
		NameItem(ImGui::GetItemID(), std::format("auto tile {}", name).c_str());
		const bool isOn = tools.AutoTile() == name, isHovered = ImGui::IsItemHovered();
		if (isHovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && workspace.IsEditing())
			tools.EditAutoTile(true);
		if (ImGui::IsItemClicked(ImGuiMouseButton_Right))
		{
			tools.TakeAutoTile(name);
			opensMenu = true;
		}
		ImGui::PopID();
		list->AddRectFilled(low, high,
			isOn        ? s_Colors.Selected
			: isHovered ? s_Colors.ButtonHot
						: s_Colors.Button,
			Pixels(4));
		if (isOn)
			list->AddRect(low, high, s_Colors.AccentHot, Pixels(4), Pixels(1.5f));
		DrawIsland(workspace, sheet, static_cast<int>(i), {low.x + Pixels(4), low.y + Pixels(3)}, island);
		TextIn(list, {low.x + island + Pixels(10), low.y}, {high.x - Pixels(4), high.y}, name,
			isOn || isHovered ? s_Colors.Bright : s_Colors.Text);
	}
	ImGui::SetCursorScreenPos({corner.x, corner.y + rows * (height + gap)});
	ImGui::Dummy({1, 0});
	if (opensMenu)
		ImGui::OpenPopup("auto tile menu");
	DrawMenu(workspace, sheet);
	ImGui::EndChild();
}

void AutoTileEditor::DrawMenu(Workspace& workspace, AssetId sheet)
{
	if (!BeginContextMenu("auto tile menu"))
		return;
	TileTools& tools = workspace.TilePainter();
	if (MenuItem("Edit", Icon::Rename, nullptr, tools.EditsAutoTile(), workspace.IsEditing()))
		tools.EditAutoTile(!tools.EditsAutoTile());
	if (MenuItem("Remove", Icon::Trash, nullptr, false, workspace.IsEditing()))
		Remove(workspace, sheet, tools.AutoTile());
	EndPopupMenu();
}

// --- the rows of the one that is edited ---

void AutoTileEditor::DrawRows(Workspace& workspace)
{
	const TileTools& tools = workspace.TilePainter();
	const auto now = [&] { return std::pair(tools.Sheet(), tools.AutoTile()); };
	// A click on another auto tile or another layer ends what is being typed here, and only then does it count. So the
	// rows change one picture later, or it would go to that other one.
	const bool isNew = std::exchange(m_LastDrawn, ImGui::GetFrameCount()) < ImGui::GetFrameCount() - 1;
	if (isNew)
		m_Weight.reset(); // It was being dragged, and nobody saw the mouse being released.
	if (isNew || !FindAutoTile(workspace.Edited.Shapes().SheetOf(m_RowsOf.first).Sheet.AutoTiles, m_RowsOf.second))
		m_RowsOf = now();
	DrawRowsOf(workspace, m_RowsOf.first, m_RowsOf.second);
	if (now() != m_RowsOf)
		workspace.StayAwake();
	m_RowsOf = now();
}

void AutoTileEditor::DrawRowsOf(Workspace& workspace, AssetId sheet, const std::string& before)
{
	TileTools& tools = workspace.TilePainter();
	std::vector<AutoTile> tiles = workspace.Edited.Shapes().SheetOf(sheet).Sheet.AutoTiles;
	const auto found = std::ranges::find(tiles, before, &AutoTile::Name);
	if (found == tiles.end())
		return;
	AutoTile& tile = *found;
	std::erase_if(m_Chosen, [&](int frame) { return !Has(tile.Frames, frame, &AutoTileFrame::Frame); });
	const size_t others = tiles.size() - 1;
	ImGui::BeginChild("auto tile rows",
		{0, Pixels(RowPoints) * float(2 + (others ? 1 : 0) + std::min<size_t>(others, 4))}, 0,
		ImGuiWindowFlags_NoNavInputs);
	m_Rows.Begin(workspace);

	std::string name = tile.Name;
	if (const Edit edit = m_Rows.Text("Name", name); edit.IsDone && name != before && !name.empty())
	{
		if (FindAutoTile(tiles, name))
			workspace.Say(std::format("There is already an auto tile named \"{}\"", name), LogLevel::Warning);
		else
		{
			tile.Name = name;
			for (AutoTile& other : tiles)
			{
				std::ranges::replace(other.JoinsWith, before, name);
				for (AutoTileFrame& frame : other.Frames)
					if (frame.Against == before)
						frame.Against = name;
			}
			Write(workspace, sheet, tiles, "Rename an auto tile");
			if (tools.AutoTile() == before)
				tools.TakeAutoTile(name);
		}
	}

	const auto chosen =
		std::ranges::find_if(tile.Frames, [&](const AutoTileFrame& frame) { return Has(m_Chosen, frame.Frame); });
	const bool isAnyChosen = chosen != tile.Frames.end();
	const auto change = [&](auto&& set, const char* label)
	{
		for (AutoTileFrame& frame : tile.Frames)
			if (Has(m_Chosen, frame.Frame))
				set(frame);
		Write(workspace, sheet, tiles, label);
	};
	double weight = m_Weight.value_or(isAnyChosen ? double(chosen->Weight) : 1);
	const Edit edit = m_Rows.Number("Weight", weight,
		{.Low = 0,
			.High = 10,
			.Typed = std::pair(0.0, 1000.0),
			.Note = "How often the selected tile is used if several fit. 0: only by hand",
			.Standard = 1.0,
			.IsEnabled = isAnyChosen});
	m_Weight = edit && !edit.IsDone && !edit.IsTakenBack ? std::optional(weight) : edit ? std::nullopt : m_Weight;
	if (edit.IsDone && isAnyChosen)
		change([&](AutoTileFrame& frame) { frame.Weight = static_cast<float>(weight); }, "Weight of a tile");

	if (others)
	{
		std::vector<std::string> names{"Anything"};
		for (const AutoTile& other : tiles)
			if (other.Name != before)
				names.push_back(other.Name);
		std::vector<RowChoice> choices;
		for (const std::string& one : names)
			choices.push_back({one.c_str(), ""});
		const auto beyond = isAnyChosen ? std::ranges::find(names, chosen->Against) : names.end();
		int index = beyond == names.end() ? 0 : static_cast<int>(beyond - names.begin());
		if (m_Rows.Choice("Next To", index, choices,
				{.Note = "What the selected tiles show beyond their edges", .Standard = 0, .IsEnabled = isAnyChosen}))
			change([&](AutoTileFrame& frame) { frame.Against = index > 0 ? names[static_cast<size_t>(index)] : ""; },
				"What a tile is next to");
		for (size_t i = 1; i < names.size(); i++)
		{
			AutoTile& other = *std::ranges::find(tiles, names[i], &AutoTile::Name);
			bool joins = Has(tile.JoinsWith, other.Name) || Has(other.JoinsWith, before);
			if (!m_Rows.Switch(
					("Joins " + names[i]).c_str(), joins, {.Note = "No edge between the two", .Standard = 0}))
				continue;
			std::erase(tile.JoinsWith, other.Name);
			std::erase(other.JoinsWith, before);
			if (joins)
				tile.JoinsWith.push_back(other.Name);
			Write(workspace, sheet, tiles, "Join auto tiles");
		}
	}
	m_Rows.End();
	ImGui::EndChild();
}

// --- over the sheet ---

std::optional<AutoTileEditor::Spot> AutoTileEditor::SpotAt(const SheetView& view, vec2 pixel)
{
	const std::optional<int> number = view.FrameAt(pixel);
	const std::optional<SpriteFrame> frame =
		number ? view.Shape().Sheet.FrameAt(*number, view.Shape().Picture) : std::nullopt;
	if (!frame)
		return {};
	const ivec2 third = glm::clamp(ivec2(glm::floor((pixel - frame->At) / frame->Size * 3.0f)), ivec2(0), ivec2(2));
	const int place = third.y * 3 + third.x;
	return Spot{*number, place == 4 ? Center : place > 4 ? place - 1 : place};
}

AutoTile* AutoTileEditor::Edited(const std::string& name)
{
	const auto found = std::ranges::find(m_Tried, name, &AutoTile::Name);
	return found == m_Tried.end() ? nullptr : &*found;
}

void AutoTileEditor::Begin(const SheetView& view, const std::string& name, const Spot& spot)
{
	m_Tried = view.Shape().Sheet.AutoTiles;
	const AutoTile* tile = Edited(name);
	if (!tile)
		return;
	const auto frame = std::ranges::find(tile->Frames, spot.Frame, &AutoTileFrame::Frame);
	const bool isIn = frame != tile->Frames.end();
	const ImGuiIO& io = ImGui::GetIO();
	m_First = spot.Frame;
	m_Going.clear();
	if (io.KeyShift)
		m_Act = Act::Remove;
	else if (!isIn)
	{
		m_Act = Act::Add;
		m_Going = {spot.Frame};
	}
	else if (spot.Side == Center)
	{
		m_Act = Act::Choose;
		if (io.KeyCtrl && std::erase(m_Chosen, spot.Frame))
			m_Act = Act::None;
		else if (!io.KeyCtrl)
			m_Chosen.clear();
	}
	else
	{
		m_Act = Act::Mark;
		m_Joins = (SidesOf(*frame) >> spot.Side & 1) == 0;
	}
}

// All that lies between two places of the pointer, or a fast one would leave marks out.
void AutoTileEditor::GoOver(const SheetView& view, const std::string& name, vec2 from, vec2 to)
{
	AutoTile* tile = Edited(name);
	if (!tile)
		return;
	const int steps = std::clamp(static_cast<int>(glm::distance(from, to) * view.Zoom() / Pixels(3)), 1, 2000);
	for (int i = 0; i <= steps; i++)
	{
		const std::optional<Spot> spot = SpotAt(view, glm::mix(from, to, float(i) / float(steps)));
		if (!spot)
			continue;
		const auto frame = std::ranges::find(tile->Frames, spot->Frame, &AutoTileFrame::Frame);
		const bool isIn = frame != tile->Frames.end();
		if (m_Act == Act::Mark && isIn && spot->Side != Center)
			frame->Around = WriteSides(WithMark(SidesOf(*frame), spot->Side, m_Joins));
		else if (m_Act == Act::Remove && isIn)
			tile->Frames.erase(frame);
		else if (m_Act == Act::Choose && isIn && !Has(m_Chosen, spot->Frame))
			m_Chosen.push_back(spot->Frame);
		else if (m_Act == Act::Add && !isIn && !Has(m_Going, spot->Frame))
			m_Going.push_back(spot->Frame);
	}
	// Of even cells a rectangle, as when tiles are chosen to paint with.
	const SpriteSheet& sheet = view.Shape().Sheet;
	const std::optional<Spot> last = SpotAt(view, to);
	if (m_Act != Act::Add || !sheet.Frames.empty() || !last)
		return;
	const int columns = static_cast<int>(sheet.Cells(view.Shape().Picture).x);
	const ivec2 a(m_First % columns, m_First / columns), b(last->Frame % columns, last->Frame / columns);
	m_Going.clear();
	for (int y = std::min(a.y, b.y); y <= std::max(a.y, b.y); y++)
		for (int x = std::min(a.x, b.x); x <= std::max(a.x, b.x); x++)
			if (!Has(tile->Frames, y * columns + x, &AutoTileFrame::Frame))
				m_Going.push_back(y * columns + x);
}

void AutoTileEditor::Finish(Workspace& workspace, AssetId sheet, const std::string& name)
{
	const Act act = std::exchange(m_Act, Act::None);
	const std::vector<AutoTile> tried = std::exchange(m_Tried, {});
	const std::vector<int> going = std::exchange(m_Going, {});
	if (act == Act::Add)
		Add(workspace, sheet, name, going);
	else if ((act == Act::Mark || act == Act::Remove) &&
			 tried != workspace.Edited.Shapes().SheetOf(sheet).Sheet.AutoTiles)
		Write(workspace, sheet, tried, act == Act::Mark ? "Edges of an auto tile" : "Remove tiles from an auto tile");
}

void AutoTileEditor::EditOver(Workspace& workspace, AssetId sheet, const SheetView& view)
{
	const std::string name = workspace.TilePainter().AutoTile();
	const ImGuiIO& io = ImGui::GetIO();
	const vec2 pixel = view.ToPixels(io.MousePos);
	if (m_Act != Act::None)
	{
		workspace.StayAwake();
		if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
		{
			m_Act = Act::None;
			m_Tried.clear();
			m_Going.clear();
		}
		else
		{
			GoOver(view, name, std::exchange(m_Last, pixel), pixel);
			if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
				Finish(workspace, sheet, name);
		}
	}
	else if (view.IsPressed())
	{
		if (const std::optional<Spot> spot = SpotAt(view, pixel))
		{
			Begin(view, name, *spot);
			m_Last = pixel;
			GoOver(view, name, pixel, pixel);
		}
		else
			m_Chosen.clear();
	}
	else if (!m_Chosen.empty() && view.IsUnderMouse() && !io.WantTextInput &&
			 ImGui::IsKeyPressed(ImGuiKey_Delete, false))
	{
		std::vector<AutoTile> tiles = view.Shape().Sheet.AutoTiles;
		const auto tile = std::ranges::find(tiles, name, &AutoTile::Name);
		if (tile != tiles.end())
			std::erase_if(tile->Frames, [&](const AutoTileFrame& frame) { return Has(m_Chosen, frame.Frame); });
		m_Chosen.clear();
		Write(workspace, sheet, tiles, "Remove tiles from an auto tile");
	}
	const std::vector<AutoTile>& tiles = m_Act != Act::None ? m_Tried : view.Shape().Sheet.AutoTiles;
	if (const AutoTile* tile = FindAutoTile(tiles, name))
		DrawMarks(view, *tile);
}

void AutoTileEditor::DrawMarks(const SheetView& view, const AutoTile& tile) const
{
	const SheetShape& shape = view.Shape();
	ImDrawList* list = ImGui::GetWindowDrawList();
	const auto placeOf = [&](const SpriteFrame& frame, int column, int row, int count)
	{
		const vec2 part = frame.Size / 3.0f;
		const ImVec2 low = view.ToScreen(frame.At + vec2(column, row) * part),
					 high = view.ToScreen(frame.At + vec2(column + count, row + count) * part);
		return ImRect(std::round(low.x), std::round(low.y), std::round(high.x), std::round(high.y));
	};
	for (const AutoTileFrame& one : tile.Frames)
	{
		const std::optional<SpriteFrame> frame = shape.Sheet.FrameAt(one.Frame, shape.Picture);
		if (!frame)
			continue;
		const uint8_t sides = SidesOf(one);
		const float gap = placeOf(*frame, 0, 0, 1).GetWidth() > Pixels(6) ? 1.0f : 0.0f;
		for (int place = 0; place < 9; place++)
		{
			const int side = place > 4 ? place - 1 : place;
			const bool isCenter = place == 4, joins = isCenter || (sides >> side & 1) != 0;
			ImRect at = placeOf(*frame, place % 3, place / 3, 1);
			at.Expand(-gap);
			if (joins)
				list->AddRectFilled(at.Min, at.Max, Fade(s_Colors.Accent, isCenter ? 0.75f : 0.55f));
			else
			{
				if (!one.Against.empty())
					list->AddRectFilled(at.Min, at.Max, Fade(s_Colors.Warning, 0.35f));
				list->AddRect(at.Min, at.Max, IM_COL32(0, 0, 0, 90));
			}
		}
		if (Has(m_Chosen, one.Frame))
		{
			ImRect all = placeOf(*frame, 0, 0, 3);
			list->AddRect(all.Min, all.Max, IM_COL32(0, 0, 0, 160), 0, Pixels(3));
			list->AddRect(all.Min, all.Max, s_Colors.Bright, 0, Pixels(1.5f));
		}
	}
	for (const int number : m_Going)
		if (const std::optional<SpriteFrame> frame = shape.Sheet.FrameAt(number, shape.Picture))
		{
			const ImRect all = placeOf(*frame, 0, 0, 3);
			list->AddRectFilled(all.Min, all.Max, Fade(s_Colors.Accent, 0.3f));
		}
	const std::optional<Spot> spot =
		m_Act == Act::None && view.IsUnderMouse() ? SpotAt(view, view.ToPixels(ImGui::GetIO().MousePos)) : std::nullopt;
	const std::optional<SpriteFrame> under = spot ? shape.Sheet.FrameAt(spot->Frame, shape.Picture) : std::nullopt;
	if (!under)
		return;
	const bool isIn = Has(tile.Frames, spot->Frame, &AutoTileFrame::Frame);
	const int place = spot->Side == Center ? 4 : spot->Side > 3 ? spot->Side + 1 : spot->Side;
	const bool isWhole = !isIn || ImGui::GetIO().KeyShift;
	const ImRect at = isWhole ? placeOf(*under, 0, 0, 3) : placeOf(*under, place % 3, place / 3, 1);
	list->AddRect(at.Min, at.Max, isIn && isWhole ? s_Colors.Bad : s_Colors.Bright, 0, Pixels(1.5f));
}

} // namespace Engine::Editor::Ui
