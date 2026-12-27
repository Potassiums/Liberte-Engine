#include "Editor/Window/Terrain/TerrainPanel.h"

#include "Editor/Window/AssetPictures.h"
#include "Editor/Window/ItemBook.h"
#include "Editor/Window/Terrain/TerrainTools.h"
#include "Editor/Window/Widgets.h"
#include "Engine/Assets/Material.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine::Editor::Ui
{

namespace
{

constexpr float EdgePoints = 8; // Beside what fills the panel's width.
constexpr float RowPoints = 28; // Of SettingRows.

// The settings of a tool.
int RowsOf(TerrainToolId tool, const TerrainTools::Choices& chosen)
{
	switch (tool)
	{
	case TerrainToolId::Ramp:
		return 2;
	case TerrainToolId::Paint:
		return 6;
	case TerrainToolId::Flatten:
		return chosen.KeepsHeight ? 6 : 5;
	case TerrainToolId::Smooth:
	case TerrainToolId::Noise:
		return 5;
	default:
		return 4;
	}
}

// Of so many side by side, each this wide.
float WidthOfEach(int count, float gap)
{
	const float room = ImGui::GetCurrentWindow()->InnerRect.GetWidth() - 2 * Pixels(EdgePoints);
	return std::floor((room - gap * float(count - 1)) / float(count));
}

} // namespace

void TerrainPanel::DrawTools(TerrainTools& tools)
{
	if (!Section("Tools", m_AreToolsOpen, Icon::None, TextOf(tools.Tool()).Name))
		return;
	constexpr int count = static_cast<int>(s_TerrainToolCount);
	const float gap = Pixels(4), width = WidthOfEach(count, gap), height = Pixels(30),
				left = ImGui::GetCurrentWindow()->InnerRect.Min.x + Pixels(EdgePoints),
				top = ImGui::GetCursorScreenPos().y + Pixels(6);
	for (int i = 0; i < count; i++)
	{
		const TerrainToolId tool = static_cast<TerrainToolId>(i);
		const TerrainToolText& text = TextOf(tool);
		ImGui::SetCursorScreenPos({left + float(i) * (width + gap), top});
		if (Button((std::string("##") + text.Name).c_str(), text.Look,
				{.IsOn = tools.Tool() == tool, .IsFlat = false, .Width = width, .Height = height, .IconSize = 18},
				std::format("{}\n{}", text.Name, text.Note), ImGui::GetKeyName(text.Key)))
			tools.Choose(tool);
	}
	ImGui::SetCursorScreenPos({left, top + height});
	ImGui::Dummy({1, Pixels(6)});
}

void TerrainPanel::DrawBrush(Workspace& workspace)
{
	if (!Section("Brush", m_IsBrushOpen))
		return;
	TerrainTools& tools = workspace.TerrainPainter();
	TerrainTools::Choices& chosen = tools.Chosen;
	TerrainSettings& settings = workspace.Settings().Terrain;
	constexpr TerrainSettings standard;
	const TerrainToolId tool = tools.Tool();
	const auto number = [&](const char* name, float& value, const RowLook& look)
	{
		double now = value;
		if (m_Rows.Number(name, now, look))
			value = static_cast<float>(now);
	};
	const auto share = [&](const char* name, float& value, float usual, const RowLook& look)
	{
		double now = std::round(double(value) * 1000) / 10;
		RowLook row = look;
		row.High = 100;
		row.HasBar = true;
		row.Unit = "%";
		row.Standard = std::round(double(usual) * 1000) / 10;
		if (m_Rows.Number(name, now, row))
			value = static_cast<float>(now / 100);
	};
	ImGui::BeginChild("brush", {0, Pixels(RowPoints) * float(RowsOf(tool, chosen))}, 0,
		ImGuiWindowFlags_NoNavInputs | ImGuiWindowFlags_NoScrollbar);
	m_Rows.Begin(workspace);
	number("Size", settings.Size,
		{.Low = TerrainSettings::SmallestSize,
			.High = 100,
			.Typed = std::pair<double, double>(TerrainSettings::SmallestSize, TerrainSettings::LargestSize),
			.HasBar = true,
			.Unit = "m",
			.Note = "The brush radius. [ and ], or Ctrl + mouse wheel",
			.Standard = standard.Size});
	if (tool == TerrainToolId::Paint)
		share("Strength", settings.PaintStrength, standard.PaintStrength,
			{.Low = 1, .Note = "How quickly the layer covers the others"});
	else if (tool != TerrainToolId::Ramp) // That is done all at once.
		share("Strength", settings.Strength, standard.Strength, {.Low = 1, .Note = "How quickly the terrain changes"});
	share("Falloff", settings.Falloff, standard.Falloff,
		{.Low = 0, .Note = "How much of the brush fades out, from the edge inwards"});
	if (tool == TerrainToolId::Noise)
		number("Scale", settings.NoiseScale,
			{.Low = 1,
				.High = 200,
				.Typed = std::pair(0.1, 10'000.0),
				.HasBar = true,
				.Unit = "m",
				.Note = "How wide the bumps are",
				.Standard = standard.NoiseScale});
	if (tool == TerrainToolId::Smooth)
		number("Scale", settings.SmoothScale,
			{.Low = 0,
				.High = 50,
				.Typed = std::pair(0.0, 1'000.0),
				.HasBar = true,
				.Unit = "m",
				.Note = "Smooths out bumps smaller than this. 0: a quarter of the brush size",
				.Standard = standard.SmoothScale});
	if (tool == TerrainToolId::Flatten)
	{
		m_Rows.Switch("Fixed Height", chosen.KeepsHeight,
			{.Note = "Always flattens to this height instead of the height where the stroke starts. Ctrl+click picks a "
					 "height",
				.Standard = 0});
		if (chosen.KeepsHeight)
			number("Height", chosen.Height,
				{.Low = -Ground::Farthest, .High = Ground::Farthest, .Unit = "m", .Note = "World height"});
	}
	if (tool == TerrainToolId::Paint)
	{
		const RowLook slope{.Low = 0, .High = 90, .HasBar = true, .Unit = "\xC2\xB0"};
		RowLook from = slope, to = slope;
		from.Note = "Flatter ground is not painted";
		from.Standard = 0;
		to.Note = "Steeper ground is not painted";
		to.Standard = 90;
		number("Slope From", chosen.SlopeFrom, from);
		number("Slope To", chosen.SlopeTo, to);
	}
	if (tool != TerrainToolId::Ramp)
	{
		constexpr RowChoice kinds[] = {
			{"Freehand", ""}, {"Line", "A straight line from where you press to where you release the mouse button"}};
		int kind = chosen.IsLine ? 1 : 0;
		if (m_Rows.Choice("Stroke", kind, kinds, {.Standard = 0}))
			chosen.IsLine = kind == 1;
	}
	m_Rows.End();
	ImGui::EndChild();
}

void TerrainPanel::DrawLayers(Workspace& workspace)
{
	if (!Section("Layers", m_AreLayersOpen))
		return;
	TerrainTools& tools = workspace.TerrainPainter();
	const World& world = workspace.Edited.Shown();
	const EntityId id = tools.Painted();
	const Entity entity = id ? world.Find(id) : Entity::None;
	const Terrain standard;
	const Terrain* painted = entity != Entity::None ? world.TryGet<Terrain>(entity) : nullptr;
	const Terrain& terrain = painted ? *painted : standard;

	ImDrawList* list = ImGui::GetWindowDrawList();
	const float gap = Pixels(6), width = WidthOfEach(Ground::Layers, gap), square = std::min(width, Pixels(96)),
				words = Pixels(20), left = ImGui::GetCurrentWindow()->InnerRect.Min.x + Pixels(EdgePoints),
				top = ImGui::GetCursorScreenPos().y + Pixels(8), radius = Pixels(4);
	std::optional<std::pair<int, AssetId>> material;
	for (int i = 0; i < Ground::Layers; i++)
	{
		const TerrainLayer& layer = terrain.Layer(i);
		const std::string name = std::format("Layer {}", i + 1);
		const AssetEntry* asset = workspace.Edited.Assets().Find(layer.Material);
		const std::string shown = asset ? asset->Name : layer.Material ? "Missing" : name;
		const ImVec2 at(left + float(i) * (width + gap), top), end(at.x + width, at.y + square);
		ImGui::PushID(i);
		ImGui::SetCursorScreenPos(at);
		if (ImGui::InvisibleButton(name.c_str(), {width, square + words}))
			tools.ChooseLayer(i);
		NameItem(ImGui::GetItemID(), name.c_str());
		const bool isHovered = ImGui::IsItemHovered(), isOn = tools.Layer() == i,
				   opens = isHovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
		Hint(std::format("{}\nDouble-click to choose another material", asset ? name + ": " + shown : name),
			ImGui::GetKeyName(static_cast<ImGuiKey>(ImGuiKey_1 + i)));

		list->AddRectFilled(at, end, ColorOnScreen(layer.Color), radius);
		if (asset)
			if (const AssetPicture picture = workspace.Pictures().Find(layer.Material))
			{
				list->AddRectFilled(at, end, s_Colors.Tile, radius);
				DrawAssetPicture(list, picture, at, end, radius);
			}
		if (isOn) // Bright only while it is what is painted with.
			list->AddRect({at.x - 1, at.y - 1}, {end.x + 1, end.y + 1},
				tools.Tool() == TerrainToolId::Paint ? s_Colors.AccentHot : s_Colors.EdgeHot, radius, Pixels(2));
		else
			list->AddRect(at, end, isHovered ? s_Colors.EdgeHot : s_Colors.Edge, radius, 1);
		const ImVec2 corner(at.x + Pixels(4), at.y + Pixels(4)), under(corner.x + Pixels(16), corner.y + Pixels(18));
		list->AddRectFilled(corner, under, s_Colors.Glass, Pixels(3));
		TextIn(list, corner, under, std::to_string(i + 1), s_Colors.Bright, 0.5f);
		const bool isCut = TextWidth(shown) > width;
		TextIn(list, {at.x, end.y + Pixels(2)}, {end.x, end.y + words}, shown,
			layer.Material && !asset ? s_Colors.Bad
			: isOn || isHovered      ? s_Colors.Bright
									 : s_Colors.Text,
			isCut ? 0 : 0.5f);

		AssetId chosen = layer.Material;
		const bool isDropped = DropAsset(workspace, chosen, Material::s_AssetKind);
		if (PickAsset(workspace, chosen, Material::s_AssetKind, opens, m_Words, Pixels(260)) || isDropped)
			material = std::pair(i, chosen);
		ImGui::PopID();
	}
	ImGui::SetCursorScreenPos({left, top + square + words});
	ImGui::Dummy({1, Pixels(8)});
	if (!material)
		return;
	tools.SetMaterial(material->first, material->second); // Only now: what was drawn may be gone after that.
	tools.ChooseLayer(material->first);
}

void TerrainPanel::DrawWhole(Workspace& workspace)
{
	const World& world = workspace.Edited.Shown();
	const EntityId id = workspace.TerrainPainter().Painted();
	const Entity entity = id ? world.Find(id) : Entity::None;
	const bool isThere = entity != Entity::None;
	if (!Section("Whole Terrain", m_IsWholeOpen, Icon::None, isThere ? world.NameOf(entity) : std::string()))
		return;
	RowButton buttons[s_TerrainActionCount];
	float widest = 0;
	for (size_t i = 0; i < s_TerrainActionCount; i++)
	{
		const TerrainActionText& text = TextOf(static_cast<TerrainAction>(i));
		buttons[i] = {.Name = text.Name, .Look = text.Look, .Note = text.Note, .IsEnabled = isThere || text.MakesOne};
		widest = std::max(widest, TextWidth(text.Name));
	}
	const float each = WidthOfEach(2, Pixels(4));
	if (each < widest + Pixels(32)) // The names are worth more than their icons.
		for (RowButton& button : buttons)
			button.Look = Icon::None;
	ImGui::Dummy({1, Pixels(2)});
	if (const int pressed = m_Rows.Buttons(buttons, each < widest + Pixels(18) ? 1 : 2); pressed >= 0)
		m_Question.Ask(workspace, static_cast<TerrainAction>(pressed));
}

void TerrainPanel::Draw(Workspace& workspace)
{
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
	ImGui::BeginChild("rows", {0, 0}, 0, ImGuiWindowFlags_NoNavInputs);
	ImGui::BeginDisabled(!workspace.IsEditing());
	DrawTools(workspace.TerrainPainter());
	// Above what is different for each tool: a click on a layer chooses the brush, and the second one of a double click
	// has to find the layer where it was.
	DrawLayers(workspace);
	DrawBrush(workspace);
	DrawWhole(workspace);
	ImGui::EndDisabled();
	ImGui::Dummy({1, Pixels(12)});
	ImGui::EndChild();
	ImGui::PopStyleVar();
	m_Question.Draw(workspace);
}

} // namespace Engine::Editor::Ui
