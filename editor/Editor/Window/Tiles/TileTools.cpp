#include "Editor/Window/Tiles/TileTools.h"

#include "Editor/Commands/Answers.h"
#include "Editor/Window/ItemBook.h"
#include "Editor/Window/Tiles/SheetPictures.h"
#include "Editor/Window/Widgets.h"
#include "Engine/Assets/Texture.h"
#include "Engine/World/Transform.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <map>
#include <utility>

namespace Engine::Editor::Ui
{

namespace
{

constexpr TileToolText s_Texts[s_TileToolCount] = {
	{"Brush", Icon::Brush, ImGuiKey_B, "Paints with the tiles that are chosen"},
	{"Rectangle", Icon::Rectangle, ImGuiKey_R, "Fills a rectangle, from one corner to the other"},
	{"Fill", Icon::Bucket, ImGuiKey_G, "Everything with the same tile that hangs together"},
	{"Eraser", Icon::Eraser, ImGuiKey_E, "Takes tiles away. With another tool: hold Shift"},
	{"Picker", Icon::Pipette, ImGuiKey_I, "Takes tiles from the map to paint with, also several. Or hold Ctrl"},
};

constexpr float SmallestCell = 5;      // Points. Lines closer to each other would only be a haze.
constexpr int LinesAround = 12;        // Cells around the pointer whose lines are seen with a perspective.
constexpr int64_t MostShown = 1 << 12; // Cells of a brush that are shown before they are painted.

const char* LabelOf(TileToolId tool, bool erases)
{
	return erases ? "Erase tiles" : tool == TileToolId::Brush ? "Paint tiles" : "Fill tiles";
}

Json ToCell(ivec2 cell)
{
	return Json::MakeArray({cell.x, cell.y});
}

} // namespace

const TileToolText& TextOf(TileToolId tool)
{
	return s_Texts[static_cast<size_t>(tool)];
}

// --- what is painted, and with what ---

bool TileTools::IsInUse() const
{
	return m_Workspace.ModeNow() == EditMode::Tiles && m_Workspace.IsEditing();
}

const char* TileTools::Help() const
{
	if (!IsInUse())
		return "";
	if (EditsAutoTile())
		return "Drag over the marks: where the tile continues     Center: choose     Shift: remove from the auto tile";
	return "Ctrl: take tiles from the map     Shift: erase     X, Y: flip     Z: turn";
}

void TileTools::Take(TileBrush brush)
{
	if (m_Tool == TileToolId::Eraser || m_Tool == TileToolId::Picker)
		m_Tool = TileToolId::Brush;
	m_Brush = std::move(brush);
	m_AutoTile.clear();
}

void TileTools::TakeAutoTile(std::string name)
{
	if (m_Tool == TileToolId::Eraser || m_Tool == TileToolId::Picker)
		m_Tool = TileToolId::Brush;
	m_AutoTile = std::move(name);
}

TileBrush TileTools::Hand() const
{
	const int autoTile = m_AutoTile.empty() ? AutoTileRules::None : Rules().Find(m_AutoTile);
	return autoTile == AutoTileRules::None ? m_Brush
										   : TileBrush{.Size = ivec2(1), .Tiles = {AutoTileRules::Choice(autoTile)}};
}

const TileMap& TileTools::MapNow() const
{
	static const TileMap s_None;
	const World& world = m_Workspace.Edited.Scene();
	const EntityId map = Map();
	return map ? *world.TryGet<TileMap>(world.Find(map)) : s_None;
}

void TileTools::Turn(int quarters)
{
	for (int i = 0; i < quarters; i++)
		m_Brush.Turn();
}

std::vector<EntityId> TileTools::Maps() const
{
	const World& world = m_Workspace.Edited.Scene();
	std::vector<EntityId> maps;
	for (const World::OutlineEntry& entry : world.Outline())
		if (world.Has<TileMap>(entry.At))
			maps.push_back(world.IdOf(entry.At));
	return maps;
}

EntityId TileTools::Map() const
{
	if (m_WantsNew)
		return {};
	const World& world = m_Workspace.Edited.Scene();
	const auto isMap = [&](EntityId id)
	{
		const Entity entity = id ? world.Find(id) : Entity::None;
		return entity != Entity::None && world.Has<TileMap>(entity);
	};
	if (const std::vector<EntityId> selected = m_Workspace.Selected(); !selected.empty() && isMap(selected.back()))
		return selected.back();
	if (isMap(m_Map))
		return m_Map;
	const std::vector<EntityId> maps = Maps();
	return maps.empty() ? EntityId() : maps.front();
}

void TileTools::Use(EntityId map)
{
	m_WantsNew = !map;
	m_Map = map;
	// Also away from another one: what is selected would count.
	m_Workspace.Select(map ? std::vector{map} : std::vector<EntityId>());
}

AssetId TileTools::Sheet() const
{
	const World& world = m_Workspace.Edited.Scene();
	if (const EntityId map = Map())
		return world.TryGet<TileMap>(world.Find(map))->Texture;
	return m_Sheet;
}

void TileTools::SetSheet(AssetId sheet)
{
	const EntityId map = Map();
	m_Sheet = sheet;
	if (map)
		m_Workspace.Run("Component.Set",
			Json::MakeObject({{"Entities", Json::MakeArray({map.ToText()})}, {"Component", "TileMap"},
				{"Values", Json::MakeObject({{"Texture", ToJson(sheet)}})}}),
			{.Label = "Tiles of the map"});
}

void TileTools::Update()
{
	if (!IsInUse())
	{
		if (std::exchange(m_Stroke, {}))
			m_Workspace.EndDrag();
		m_Pointed.reset();
		return;
	}
	const World& world = m_Workspace.Edited.Scene();
	if (const std::vector<EntityId> selected = m_Workspace.Selected(); m_WantsNew && !selected.empty())
		if (const Entity entity = world.Find(selected.back()); entity != Entity::None && world.Has<TileMap>(entity))
			m_WantsNew = false;

	const AssetDatabase& assets = m_Workspace.Edited.Assets();
	const bool isOld = std::exchange(m_Revision, assets.Revision()) != assets.Revision();
	if (isOld && !m_Sheet)
		// The first picture that is cut into tiles, so that a project with one is ready to be painted in.
		for (const AssetEntry* entry : assets.All())
		{
			if (entry->Kind != Texture::s_AssetKind || entry->Path.empty())
				continue;
			const Result<AnyValue> values = assets.ReadValues(entry->Id);
			if (!values || values->GetType().Key != TypeKey<TextureSettings>)
				continue;
			const SpriteSheet& sheet = static_cast<const TextureSettings*>(values->Data())->Sheet;
			if (sheet.CellSize.x <= 0 && sheet.Frames.empty())
				continue;
			m_Sheet = entry->Id;
			break;
		}
	const AssetId sheet = Sheet();
	const bool isOther = std::exchange(m_Looked, sheet) != sheet;
	if (!isOther && !isOld)
		return;
	// What is in the hand may not be in another sheet. Of one with auto tiles these are what is painted most.
	const SheetShape& shape = m_Workspace.Edited.Shapes().SheetOf(sheet);
	if (isOther)
		m_AutoTile = shape.Sheet.AutoTiles.empty() ? "" : shape.Sheet.AutoTiles.front().Name;
	else if (shape.AutoTiles.Find(m_AutoTile) == AutoTileRules::None)
		m_AutoTile.clear();
	const int count = shape.IsPlain() ? 1 : static_cast<int>(shape.Frames.size());
	if (std::ranges::any_of(
			m_Brush.Tiles, [&](int tile) { return tile != Tile::Nothing && Tile::Unpack(tile).Frame >= count; }))
		m_Brush = {};
}

// --- the keys ---

bool TileTools::UseKeys()
{
	if (!IsInUse() || m_Workspace.InUse >= PanelId::Browser || ImGui::IsMouseDown(ImGuiMouseButton_Left))
		return false;
	const auto isPressed = [](ImGuiKeyChord keys) { return ImGui::IsKeyChordPressed(keys); };
	for (size_t i = 0; i < s_TileToolCount; i++)
		if (isPressed(s_Texts[i].Key))
		{
			m_Tool = static_cast<TileToolId>(i);
			return true;
		}
	if (isPressed(ImGuiKey_X))
		FlipX();
	else if (isPressed(ImGuiKey_Y))
		FlipY();
	else if (isPressed(ImGuiKey_Z))
		Turn();
	else if (isPressed(ImGuiMod_Shift | ImGuiKey_Z))
		Turn(3);
	else if (isPressed(ImGuiKey_Delete) &&
			 (m_Workspace.InUse == PanelId::Viewport || m_Workspace.InUse == PanelId::Tiles))
	{
		// What is under the pointer, and never the whole map, which is what is selected.
		if (m_Pointed && Map() && Put({{*m_Pointed, Tile::Nothing}}, LabelOf(TileToolId::Eraser, true)))
			m_Workspace.EndDrag();
	}
	else
		return false;
	return true;
}

// --- the mouse ---

TileToolId TileTools::ToolNow() const
{
	return ImGui::GetIO().KeyCtrl ? TileToolId::Picker : m_Tool;
}

bool TileTools::Erases() const
{
	return ToolNow() == TileToolId::Eraser || (ImGui::GetIO().KeyShift && ToolNow() != TileToolId::Picker);
}

TileBrush TileTools::BrushOf(TileToolId tool) const
{
	return tool == TileToolId::Eraser || tool == TileToolId::Picker ? TileBrush() : Hand();
}

TileTools::Plane TileTools::PlaneNow() const
{
	Session& session = m_Workspace.Edited;
	const World& world = session.Scene();
	const EntityId id = Map();
	TileMap made;
	made.Texture = m_Sheet;
	const Entity entity = id ? world.Find(id) : Entity::None;
	const TileMap& map = id ? *world.TryGet<TileMap>(entity) : made;
	return {id ? WorldMatrix(world, entity, session.Animations()) : mat4(1),
		CellSizeOf(map, ShownShape(session.Shapes().SheetOf(map.Texture).Frames, 0))};
}

std::optional<ivec2> TileTools::CellAt(const Look& look, ImVec2 pointer) const
{
	const Plane plane = PlaneNow();
	if (std::abs(glm::determinant(plane.WorldFromMap)) < 1e-12f)
		return {};
	const mat4 mapFromWorld = glm::inverse(plane.WorldFromMap);
	const Ray ray = look.Seen.RayAt({pointer.x - look.Low.x, pointer.y - look.Low.y});
	const vec3 from = vec3(mapFromWorld * vec4(ray.From, 1)), way = vec3(mapFromWorld * vec4(ray.Direction, 0));
	if (std::abs(way.z) < 1e-4f * glm::length(way)) // From its edge there is nothing to be seen of it.
		return {};
	const float distance = -from.z / way.z;
	if (distance < 0 && look.Seen.Eye.Lens.Kind != Projection::Orthographic)
		return {};
	const vec2 cell = glm::floor((vec2(from) + vec2(way) * distance) / plane.Cell);
	if (!(std::max(std::abs(cell.x), std::abs(cell.y)) < static_cast<float>(Tile::FarthestCell)))
		return {};
	return ivec2(cell);
}

void TileTools::Use(const Look& look)
{
	const ImGuiIO& io = ImGui::GetIO();
	m_Pointed.reset();
	if (!IsInUse())
		return;
	if (m_Stroke || look.IsOver || look.Pressed)
		m_Pointed = CellAt(look, look.Pressed.value_or(io.MousePos));
	if (m_Stroke)
		GoOn();
	else if (look.Pressed && look.IsFree && m_Pointed)
		Begin(*m_Pointed);
}

void TileTools::Begin(ivec2 cell)
{
	const TileToolId tool = ToolNow();
	const bool erases = Erases();
	m_Workspace.EndDrag();
	m_Stroke = Stroke{tool, erases, cell, cell, m_Workspace.Edited.GetHistory().State()};
	if (tool == TileToolId::Fill)
	{
		FillArea(cell, erases);
		EndStroke();
	}
	else if (tool == TileToolId::Brush || tool == TileToolId::Eraser)
	{
		const TileBrush brush = BrushOf(tool);
		if (!Put(StrokeOf(brush, cell, cell, brush.CornerAt(cell), erases), LabelOf(tool, erases)))
			EndStroke();
	}
}

void TileTools::GoOn()
{
	Stroke& stroke = *m_Stroke;
	m_Workspace.StayAwake();
	if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
	{
		TakeBack();
		return;
	}
	if (m_Pointed && *m_Pointed != stroke.Last)
	{
		const ivec2 from = std::exchange(stroke.Last, *m_Pointed);
		if (stroke.Tool == TileToolId::Brush || stroke.Tool == TileToolId::Eraser)
		{
			const TileBrush brush = BrushOf(stroke.Tool);
			if (!Put(StrokeOf(brush, from, stroke.Last, brush.CornerAt(stroke.First), stroke.Erases),
					LabelOf(stroke.Tool, stroke.Erases)))
			{
				EndStroke(); // Else it would be said again in every picture.
				return;
			}
		}
	}
	if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
		Finish();
}

void TileTools::Finish()
{
	const Stroke stroke = *m_Stroke;
	m_Stroke.reset();
	if (stroke.Tool == TileToolId::Rectangle)
		FillRectangle(stroke.First, stroke.Last, stroke.Erases);
	if (stroke.Tool == TileToolId::Picker)
		Pick(stroke.First, stroke.Last);
	m_Workspace.EndDrag();
}

void TileTools::TakeBack()
{
	const History& history = m_Workspace.Edited.GetHistory();
	// Nothing but what this stroke has done.
	if (history.State() != m_Stroke->Before && history.CanUndo() &&
		history.Steps()[history.Position() - 1].MergeKey == m_Workspace.DragKey())
		m_Workspace.Run("Edit.Undo");
	EndStroke();
}

void TileTools::EndStroke()
{
	m_Stroke.reset();
	m_Workspace.EndDrag();
}

void TileTools::Pick(ivec2 from, ivec2 to)
{
	const TileMap& map = MapNow();
	// Of a single cell the auto tile is meant, and of several what is there.
	if (const int autoTile = from == to ? Rules().Of(map.At(from)) : AutoTileRules::None;
		autoTile != AutoTileRules::None)
	{
		TakeAutoTile(Rules().NameOf(autoTile));
		return;
	}
	Result<TileBrush> picked = PickTiles(map, from, to);
	if (!picked)
		m_Workspace.Say(Sentence(picked.GetError().Message), LogLevel::Warning);
	else if (picked->IsEmpty()) // To paint with nothing is to erase.
		m_Tool = TileToolId::Eraser;
	else
		Take(picked.Take());
}

void TileTools::FillArea(ivec2 cell, bool erases)
{
	const char* label = LabelOf(TileToolId::Fill, erases);
	const Result<std::vector<ivec2>> area = AreaAround(MapNow(), cell, Rules());
	const TileBrush hand = Hand();
	if (!area)
		m_Workspace.Say(Sentence(area.GetError().Message), LogLevel::Warning);
	else if (erases || hand.IsOne())
	{
		if (HasMap(label))
			PutOne("TileMap.Flood", Json::MakeObject({{"At", ToCell(cell)}}), erases ? Tile::Nothing : hand.At({0, 0}),
				label);
	}
	else
		Put(FillCells(hand, *area, hand.CornerAt(cell), false), label);
}

void TileTools::FillRectangle(ivec2 from, ivec2 to, bool erases)
{
	const ivec2 low = glm::min(from, to), size = glm::max(from, to) - low + 1;
	const char* label = LabelOf(TileToolId::Rectangle, erases);
	const TileBrush hand = Hand();
	if (int64_t(size.x) * size.y > s_MostCellsAtOnce)
		m_Workspace.Say(std::format("{} x {} cells are more than the {} that can be filled at once", size.x, size.y,
							s_MostCellsAtOnce),
			LogLevel::Warning);
	else if (erases || hand.IsOne())
	{
		if (HasMap(label))
			PutOne("TileMap.Fill", Json::MakeObject({{"From", ToCell(from)}, {"To", ToCell(to)}}),
				erases ? Tile::Nothing : hand.At({0, 0}), label);
	}
	else
		Put(FillCells(hand, CellsBetween(from, to), low, false), label);
}

// --- the commands ---

bool TileTools::HasMap(const char* label)
{
	if (const EntityId map = Map())
	{
		m_Map = map;
		return true;
	}
	const Workspace::NewPlace at = m_Workspace.PlaceOfNew({});
	const Json components =
		Json::MakeObject({{"Transform", ToJson(at.At)}, {"TileMap", Json::MakeObject({{"Texture", ToJson(m_Sheet)}})}});
	const std::optional<Json> made = m_Workspace.Run("Entity.Create",
		Json::MakeObject({{"Name", FreeName(m_Workspace.Edited.Scene(), "Tile Map")}, {"Parent", ToJson(at.Parent)},
			{"Components", components}}),
		{.MergeKey = m_Workspace.DragKey(), .Label = label});
	const std::optional<EntityId> id = made ? EntityId::Parse(made->Find("Entity")->AsString()) : std::nullopt;
	if (!id)
		return false;
	m_WantsNew = false;
	m_Map = *id;
	m_Workspace.Select({*id});
	return true;
}

bool TileTools::PutOne(const char* command, Json arguments, int tile, const char* label)
{
	arguments.Set("Entity", m_Map.ToText());
	const RunOptions options{.MergeKey = m_Workspace.DragKey(), .Label = label};
	if (tile < Tile::Nothing)
	{
		arguments.Set("AutoTile", m_AutoTile);
		return m_Workspace.Run(command, arguments, options).has_value();
	}
	const Tile shown = tile == Tile::Nothing ? Tile{.Frame = Tile::Nothing} : Tile::Unpack(tile);
	arguments.Set("Frame", shown.Frame);
	if (shown.IsFlippedX)
		arguments.Set("IsFlippedX", true);
	if (shown.IsFlippedY)
		arguments.Set("IsFlippedY", true);
	if (shown.IsTurned)
		arguments.Set("IsTurned", true);
	return m_Workspace.Run(command, arguments, options).has_value();
}

bool TileTools::Put(const CellTiles& tiles, const char* label)
{
	const bool erasesOnly = std::ranges::all_of(tiles, [](const auto& tile) { return tile.second == Tile::Nothing; });
	if (tiles.empty() || (erasesOnly && !Map())) // From nothing, nothing can be taken away.
		return true;
	if (!HasMap(label))
		return false;
	std::map<int, Json> cells;
	for (const auto& [cell, tile] : tiles)
		cells.try_emplace(tile, Json::MakeArray()).first->second.Append(ToCell(cell));
	for (auto& [tile, places] : cells)
		if (!PutOne("TileMap.Paint", Json::MakeObject({{"Cells", std::move(places)}}), tile, label))
			return false;
	return true;
}

// --- what is drawn over the viewport's picture ---

void TileTools::DrawOver(const Look& look) const
{
	if (!IsInUse() || !m_Workspace.Settings().Overlays.Handles)
		return;
	ImDrawList* list = ImGui::GetWindowDrawList();
	list->PushClipRect(look.Low, look.High, true);
	const Plane plane = PlaneNow();
	DrawCells(list, look, plane);
	if (m_Pointed && (look.IsFree || m_Stroke))
		DrawBrush(list, look, plane);
	list->PopClipRect();
}

// The lines between the cells: all that are in the picture when one looks straight at it, else those around the
// pointer, which fade.
void TileTools::DrawCells(ImDrawList* list, const Look& look, const Plane& plane) const
{
	const auto line = [&](vec2 from, vec2 to, float strength)
	{
		const std::optional<vec2> a = look.Seen.PointOf(plane.At(from)), b = look.Seen.PointOf(plane.At(to));
		if (a && b && strength > 0)
			list->AddLine({look.Low.x + a->x, look.Low.y + a->y}, {look.Low.x + b->x, look.Low.y + b->y},
				Fade(IM_COL32_WHITE, 0.16f * strength));
	};
	if (look.Seen.Eye.Lens.Kind != Projection::Orthographic)
	{
		if (!m_Pointed)
			return;
		const vec2 middle = vec2(*m_Pointed) + 0.5f;
		for (int i = -LinesAround; i <= LinesAround; i++)
			for (int j = -LinesAround; j < LinesAround; j++)
			{
				const vec2 across = vec2(*m_Pointed) + vec2(i, j), along = vec2(*m_Pointed) + vec2(j, i);
				const auto strength = [&](vec2 at)
				{ return 1 - glm::distance(at, middle) / static_cast<float>(LinesAround); };
				line(across, across + vec2(0, 1), strength(across + vec2(0, 0.5f)));
				line(along, along + vec2(1, 0), strength(along + vec2(0.5f, 0)));
			}
		return;
	}
	const std::optional<ivec2> corners[] = {CellAt(look, look.Low), CellAt(look, look.High),
		CellAt(look, {look.Low.x, look.High.y}), CellAt(look, {look.High.x, look.Low.y})};
	if (!std::ranges::all_of(corners, [](const auto& corner) { return corner.has_value(); }))
		return;
	ivec2 low = *corners[0], high = low;
	for (const std::optional<ivec2>& corner : corners)
	{
		low = glm::min(low, *corner);
		high = glm::max(high, *corner + 1);
	}
	const float room = std::min(
		look.Seen.Size.x / static_cast<float>(high.x - low.x), look.Seen.Size.y / static_cast<float>(high.y - low.y));
	if (room < Pixels(SmallestCell) / 2)
		return;
	const float strength = std::clamp(room / Pixels(SmallestCell) - 0.5f, 0.0f, 1.0f);
	for (int x = low.x; x <= high.x; x++)
		line({x, low.y}, {x, high.y}, strength);
	for (int y = low.y; y <= high.y; y++)
		line({low.x, y}, {high.x, y}, strength);
}

void TileTools::DrawBrush(ImDrawList* list, const Look& look, const Plane& plane) const
{
	Session& session = m_Workspace.Edited;
	const TileToolId tool = m_Stroke ? m_Stroke->Tool : ToolNow();
	const bool erases = m_Stroke ? m_Stroke->Erases : Erases(), picks = tool == TileToolId::Picker,
			   isRectangle = m_Stroke && (tool == TileToolId::Rectangle || picks);
	const TileBrush brush = isRectangle || tool == TileToolId::Brush ? BrushOf(tool) : TileBrush();
	ivec2 low = brush.CornerAt(*m_Pointed), size = brush.Size;
	if (isRectangle)
	{
		low = glm::min(m_Stroke->First, m_Stroke->Last);
		size = glm::max(m_Stroke->First, m_Stroke->Last) - low + 1;
	}
	const auto corner = [&](vec2 cell) -> std::optional<ImVec2>
	{
		const std::optional<vec2> at = look.Seen.PointOf(plane.At(cell));
		return at ? std::optional(ImVec2(look.Low.x + at->x, look.Low.y + at->y)) : std::nullopt;
	};
	const auto cornersOf = [&](vec2 from, vec2 to, ImVec2(&out)[4])
	{
		const vec2 places[] = {from, {to.x, from.y}, to, {from.x, to.y}};
		for (int i = 0; i < 4; i++)
		{
			const std::optional<ImVec2> at = corner(places[i]);
			if (!at)
				return false;
			out[i] = *at;
		}
		return true;
	};

	// The tiles as they will be, while they are not there yet.
	const AssetId sheetId = Sheet();
	const SheetShape& sheet = session.Shapes().SheetOf(sheetId);
	const bool isPainting = m_Stroke && tool == TileToolId::Brush;
	if (!erases && !picks && !isPainting && !sheet.IsPlain() && int64_t(size.x) * size.y <= MostShown)
	{
		const World& world = session.Scene();
		const EntityId map = Map();
		const vec4 tint = map ? world.TryGet<TileMap>(world.Find(map))->Color : vec4(1);
		const ImU32 color = Fade(ColorOnScreen(vec3(tint)), std::min(tint.a, 1.0f) * 0.8f);
		const Result<std::shared_ptr<const Texture>> texture = session.Assets().Load<Texture>(sheetId);
		const ImTextureID picture =
			m_Workspace.Sheets().Find(sheetId, texture && (*texture)->Settings.Filter == TextureFilter::Smooth);
		const TileBrush hand = Hand();
		CellTiles tiles;
		for (int y = 0; y < size.y; y++)
			for (int x = 0; x < size.x; x++)
			{
				const int number = tool == TileToolId::Fill                        ? hand.At((hand.Size - 1) / 2)
								   : tool == TileToolId::Rectangle && !isRectangle ? hand.At({0, 0})
																				   : brush.At({x, y});
				if (number != Tile::Nothing)
					tiles.push_back({low + ivec2(x, y), number});
			}
		if (hand.At({0, 0}) < Tile::Nothing) // With those beside it, which change as well.
		{
			tiles = sheet.AutoTiles.Choose(MapNow(), tiles);
			if (tool == TileToolId::Fill) // Nobody knows yet what is beside the area.
				tiles.resize(1);
		}
		for (const auto& [cell, number] : tiles)
		{
			const Tile tile = Tile::Unpack(number);
			const std::optional<SpriteFrame> frame = sheet.Sheet.FrameAt(tile.Frame, sheet.Picture);
			ImVec2 places[4];
			if (!frame || picture == ImTextureID_Invalid || !cornersOf(vec2(cell), vec2(cell + 1), places))
				continue;
			const auto within = [&](vec2 place)
			{
				const vec2 part = PlaceInFrame(tile, place), pixel = frame->At + vec2(part.x, 1 - part.y) * frame->Size;
				return ImVec2(pixel.x / float(sheet.Picture.x), pixel.y / float(sheet.Picture.y));
			};
			list->AddImageQuad(ImTextureRef(picture), places[0], places[1], places[2], places[3], within({0, 0}),
				within({1, 0}), within({1, 1}), within({0, 1}), color);
		}
	}

	ImVec2 around[4];
	if (!cornersOf(vec2(low), vec2(low + size), around))
		return;
	const ImU32 line = erases ? s_Colors.Bad : picks ? s_Colors.Warning : s_Colors.AccentHot;
	if (erases || picks)
		list->AddQuadFilled(around[0], around[1], around[2], around[3], Fade(line, 0.16f));
	list->AddQuad(around[0], around[1], around[2], around[3], IM_COL32(0, 0, 0, 120), Pixels(3));
	list->AddQuad(around[0], around[1], around[2], around[3], line, Pixels(1.5f));
	NamePlace({(around[0].x + around[2].x) / 2, (around[0].y + around[2].y) / 2}, "tile brush");
	if (isRectangle)
		LabelAtPointer(list, std::format("{} \xC3\x97 {}", size.x, size.y));
}

} // namespace Engine::Editor::Ui
