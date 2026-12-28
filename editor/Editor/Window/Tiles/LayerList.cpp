#include "Editor/Window/Tiles/LayerList.h"

#include "Editor/Commands/Names.h"
#include "Editor/Window/ItemBook.h"
#include "Editor/Window/Tiles/TileTools.h"
#include "Editor/Window/Widgets.h"
#include "Engine/Render/SpriteComponents.h"
#include "Engine/Render/SpriteShape.h"
#include "Engine/World/Transform.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <utility>

namespace Engine::Editor::Ui
{

namespace
{

constexpr float RowPoints = 26;
constexpr int MostRows = 5; // Of more the list is scrolled.

Json EntitiesOf(EntityId map)
{
	return Json::MakeArray({map.ToText()});
}

} // namespace

void LayerList::Rename(Workspace& workspace, EntityId map)
{
	workspace.Select({map});
	workspace.Show(PanelId::Outliner);
	workspace.WantsToRename = true;
}

// Over all others, where the present one is and with its tiles.
void LayerList::Add(Workspace& workspace)
{
	TileTools& tools = workspace.TilePainter();
	const World& world = workspace.Edited.Scene();
	const EntityId now = tools.Map();
	const std::vector<TileLayer> layers = LayersOf(world);
	Json map = Json::MakeObject({{"Texture", ToJson(tools.Sheet())}});
	Json arguments = Json::MakeObject({{"Name", FreeName(world, "Tile Map")}});
	Workspace::NewPlace at = workspace.PlaceOfNew({});
	if (now)
	{
		const Entity entity = world.Find(now);
		const TileMap& like = *world.TryGet<TileMap>(entity);
		map.Set("CellSize", ToJson(like.CellSize));
		map.Set("IsLit", like.IsLit);
		map.Set("Layer", std::min(layers.front().Layer + 1, s_HighestLayer));
		if (at.Parent == now) // The top of a prefab, beside which there can be nothing.
			at.At = Transform();
		else
		{
			const Entity parent = world.ParentOf(entity);
			at.Parent = parent == Entity::None ? EntityId() : world.IdOf(parent);
			at.At = world.TryGet<Transform>(entity) ? *world.TryGet<Transform>(entity) : Transform();
		}
	}
	arguments.Set("Parent", ToJson(at.Parent));
	arguments.Set("Components", Json::MakeObject({{"Transform", ToJson(at.At)}, {"TileMap", std::move(map)}}));
	const std::optional<Json> made =
		workspace.Run("Entity.Create", arguments, {.MergeKey = workspace.DragKey(), .Label = "Add a layer"});
	if (const std::optional<EntityId> id = made ? EntityId::Parse(made->Find("Entity")->AsString()) : std::nullopt)
	{
		// Above the highest Layer there is none, and in the same one an earlier place in the outliner is below.
		const std::vector<TileLayer> all = LayersOf(workspace.Edited.Scene());
		Move(workspace, all, static_cast<size_t>(std::ranges::find(all, *id, &TileLayer::Map) - all.begin()), 0);
		tools.Use(*id);
	}
	workspace.EndDrag();
}

void LayerList::Move(Workspace& workspace, const std::vector<TileLayer>& layers, size_t from, size_t to)
{
	if (from == to)
		return;
	for (const TileLayer& layer : MoveLayer(layers, from, to))
		workspace.Run("Component.Set",
			Json::MakeObject({{"Entities", EntitiesOf(layer.Map)}, {"Component", "TileMap"},
				{"Values", Json::MakeObject({{"Layer", layer.Layer}})}}),
			{.MergeKey = workspace.DragKey(), .Label = "Order of the layers"});
}

void LayerList::DrawHead(Workspace& workspace)
{
	const ImVec2 at = ImGui::GetCursorScreenPos();
	const float width = ImGui::GetContentRegionAvail().x, height = FieldHeight();
	TextIn(
		ImGui::GetWindowDrawList(), {at.x + Pixels(10), at.y}, {at.x + width, at.y + height}, "Layers", s_Colors.Text);
	ImGui::SetCursorScreenPos({at.x + width - Pixels(8) - height, at.y});
	if (Button("##add layer", Icon::Plus, {.IsEnabled = workspace.IsEditing(), .Width = height}, "Add a layer"))
		Add(workspace);
	ImGui::SetCursorScreenPos({at.x, at.y + height + Pixels(2)});
}

void LayerList::DrawRow(Workspace& workspace, const TileLayer& layer, size_t row, float width)
{
	TileTools& tools = workspace.TilePainter();
	const World& world = workspace.Edited.Shown();
	const Entity entity = world.Find(layer.Map);
	const auto* map = entity == Entity::None ? nullptr : world.TryGet<TileMap>(entity);
	if (!map)
		return;
	const ImVec2 at = ImGui::GetCursorScreenPos();
	const float height = Pixels(RowPoints), eye = Pixels(28);
	const bool isUsed = tools.Map() == layer.Map;
	ImDrawList* list = ImGui::GetWindowDrawList();
	ImGui::PushID(static_cast<int>(row));
	ImGui::SetCursorScreenPos({at.x + eye, at.y});
	ImGui::InvisibleButton("layer", {width - eye, height});
	NameItem(ImGui::GetItemID(), std::format("layer {}", world.NameOf(entity)).c_str());
	const bool isHovered = ImGui::IsItemHovered();
	if (ImGui::IsItemActivated())
	{
		tools.Use(layer.Map);
		if (workspace.IsEditing())
			m_Held = layer.Map;
	}
	if (isHovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && workspace.IsEditing())
		Rename(workspace, layer.Map);
	if (isHovered && ImGui::IsMouseReleased(ImGuiMouseButton_Right))
	{
		tools.Use(layer.Map);
		m_OpensMenu = true;
	}
	if (isUsed || isHovered)
		list->AddRectFilled(at, {at.x + width, at.y + height}, isUsed ? s_Colors.Selected : s_Colors.ButtonHot);
	const std::string order = std::to_string(layer.Layer);
	const float right = at.x + width - Pixels(10), numbers = TextWidth(order) + Pixels(8);
	const ImU32 quiet = isUsed ? s_Colors.Dim : s_Colors.Faint; // The latter cannot be read on the blue.
	const ImU32 color = map->IsVisible ? s_Colors.Text : quiet;
	TextIn(list, {at.x + eye + Pixels(4), at.y}, {right - numbers, at.y + height}, world.NameOf(entity), color);
	TextIn(list, {right - TextWidth(order), at.y}, {right, at.y + height}, order, quiet);
	ImGui::SetCursorScreenPos({at.x + Pixels(2), at.y});
	if (Button("##seen", map->IsVisible ? Icon::Eye : Icon::EyeOff,
			{.IsEnabled = workspace.IsEditing(), .Width = eye - Pixels(4), .Height = height},
			map->IsVisible ? "Hide, also in the game" : "Show"))
		workspace.Run("Component.Set",
			Json::MakeObject({{"Entities", EntitiesOf(layer.Map)}, {"Component", "TileMap"},
				{"Values", Json::MakeObject({{"IsVisible", !map->IsVisible}})}}),
			{.Label = map->IsVisible ? "Hide a layer" : "Show a layer"});
	NameItem(ImGui::GetItemID(), std::format("seen {}", world.NameOf(entity)).c_str());
	ImGui::PopID();
	ImGui::SetCursorScreenPos({at.x, at.y + height});
}

void LayerList::DrawMenu(Workspace& workspace)
{
	if (std::exchange(m_OpensMenu, false))
		ImGui::OpenPopup("layer menu");
	if (!BeginContextMenu("layer menu"))
		return;
	const EntityId map = workspace.TilePainter().Map();
	if (MenuItem("Rename", Icon::Rename))
		Rename(workspace, map);
	// Beside the top of a prefab there can be nothing, and without it nothing is left.
	const bool isTop = workspace.PlaceOfNew({}).Parent == map;
	if (MenuItem("Duplicate", Icon::Duplicate, nullptr, false, !isTop))
		if (const auto made = workspace.Run("Entity.Duplicate", Json::MakeObject({{"Entities", EntitiesOf(map)}})))
			workspace.Run("Selection.Set", Json::MakeObject({{"Entities", *made->Find("Entities")}}));
	if (MenuItem("Remove", Icon::Trash, nullptr, false, !isTop))
		workspace.Run("Entity.Delete", Json::MakeObject({{"Entities", EntitiesOf(map)}}), {.Label = "Remove a layer"});
	EndPopupMenu();
}

void LayerList::Follow(Workspace& workspace, const std::vector<TileLayer>& layers, ImVec2 corner, float width)
{
	const auto held = std::ranges::find(layers, m_Held, &TileLayer::Map);
	if (held == layers.end() || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
	{
		m_Held = {};
		m_IsMoved = false;
		return;
	}
	workspace.StayAwake();
	m_IsMoved |= ImGui::IsMouseDragging(ImGuiMouseButton_Left, Pixels(4));
	const float height = Pixels(RowPoints);
	const auto from = static_cast<size_t>(held - layers.begin());
	const float row = (ImGui::GetIO().MousePos.y - corner.y) / height;
	const auto to = static_cast<size_t>(std::clamp(std::floor(row), 0.0f, static_cast<float>(layers.size() - 1)));
	if (m_IsMoved && to != from)
	{
		const float y = corner.y + height * static_cast<float>(to > from ? to + 1 : to);
		ImGui::GetWindowDrawList()->AddRectFilled(
			{corner.x, y - Pixels(1)}, {corner.x + width, y + Pixels(1)}, s_Colors.AccentHot);
	}
	if (ImGui::IsMouseDown(ImGuiMouseButton_Left))
		return;
	if (m_IsMoved)
	{
		Move(workspace, layers, from, to);
		workspace.EndDrag();
	}
	m_Held = {};
	m_IsMoved = false;
}

void LayerList::Draw(Workspace& workspace)
{
	DrawHead(workspace);
	const std::vector<TileLayer> layers = LayersOf(workspace.Edited.Scene());
	if (layers.empty())
		return;
	const int shown = std::min(static_cast<int>(layers.size()), MostRows);
	ImGui::BeginChild("layers", {0, Pixels(RowPoints) * static_cast<float>(shown)}, 0, ImGuiWindowFlags_NoNavInputs);
	const ImVec2 corner = ImGui::GetCursorScreenPos();
	const float width = ImGui::GetContentRegionAvail().x;
	for (size_t i = 0; i < layers.size(); i++)
		DrawRow(workspace, layers[i], i, width);
	if (m_Held)
		Follow(workspace, layers, corner, width);
	DrawMenu(workspace);
	ImGui::EndChild();
	ImGui::Dummy({1, Pixels(4)});
}

} // namespace Engine::Editor::Ui
