// What stands beside the canvas of the Shader Editor: the material on a body, what can be set of it without looking for
// the node, and the HLSL that is made of the nodes.
#include "Editor/Window/ItemBook.h"
#include "Editor/Window/ShaderEditor/ShaderPanel.h"
#include "Engine/Assets/Material.h"
#include "Engine/Render/Components.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <functional>
#include <numbers>

namespace Engine::Editor::Ui
{

namespace
{

bool IsParameter(ShaderNodeKind kind)
{
	using K = ShaderNodeKind;
	return kind == K::Value || kind == K::Color || kind == K::Vector || kind == K::ImageTexture || kind == K::NormalMap;
}

} // namespace

void ShaderPanel::DrawSide(ImVec2 size)
{
	ImGui::PushStyleColor(ImGuiCol_ChildBg, s_Colors.Panel);
	const bool isSeen =
		ImGui::BeginChild("side", size, 0, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
	ImGui::PopStyleColor();
	if (!isSeen)
	{
		ImGui::EndChild();
		return;
	}
	ImDrawList* list = ImGui::GetWindowDrawList();
	const ImVec2 at = ImGui::GetWindowPos();
	const float padding = Pixels(8), right = at.x + size.x;
	list->AddRectFilled(at, {at.x + 1, at.y + size.y}, s_Colors.Line);
	float top = DrawPreview(at, size) + padding;
	list->AddRectFilled({at.x + 1, top}, {right, top + 1}, s_Colors.Line);
	top += padding;
	ImGui::SetCursorScreenPos({at.x + padding, top});
	SearchField("filter parameters", "Search parameters...", m_Filter, size.x - 2 * padding);
	top += FieldHeight() + Pixels(6);
	if (const float rest = at.y + size.y - top; rest > Pixels(24))
	{
		ImGui::SetCursorScreenPos({at.x + 1, top});
		if (ImGui::BeginChild("parameters", {size.x - 1, rest}))
			DrawParameters();
		ImGui::EndChild();
	}
	ImGui::EndChild();
}

float ShaderPanel::DrawPreview(ImVec2 low, ImVec2 size)
{
	using Body = ShaderPictures::Body;
	const World& world = m_Workspace.Edited.Shown();
	const Entity entity = world.Find(m_Desk.Object());
	const MeshRenderer* renderer = entity != Entity::None ? world.TryGet<MeshRenderer>(entity) : nullptr;
	const float padding = Pixels(8), column = Pixels(30), each = Pixels(26),
				side = std::floor(std::min(size.x - 2 * padding - 2 * column, std::max(Pixels(110), size.y * 0.5f))),
				x = low.x + std::floor((size.x - side) / 2), y = low.y + padding;
	float below = y;
	const auto button = [&](float left, float top, const char* id, Icon icon, bool isOn, bool isQuiet, const char* hint,
							bool isEnabled = true)
	{
		ImGui::SetCursorScreenPos({left, top});
		return Button(
			id, icon, {.IsOn = isOn, .IsEnabled = isEnabled, .IsQuiet = isQuiet, .Width = each, .Height = each}, hint);
	};
	struct Choice
	{
		const char* Id;
		Icon Look;
		Body On;
		const char* Hint;
	};
	for (const Choice& choice : {Choice{"##on sphere", Icon::Sphere, Body::Sphere, "On a sphere"},
			 {"##on cube", Icon::Cube, Body::Cube, "On a cube"}, {"##on plane", Icon::Plane, Body::Plane, "On a plane"},
			 {"##on model", Icon::Mesh, Body::Model, "On the entity's own mesh"}})
	{
		if (button(x - column, below, choice.Id, choice.Look, m_Look.On == choice.On, false, choice.Hint,
				choice.On != Body::Model || renderer))
			m_Look.On = choice.On;
		below += Pixels(29);
	}
	const float lights = x + side + column - each;
	if (button(lights, y, "##main light", Icon::Sun, m_Look.HasMainLight, true, "The main light"))
		m_Look.HasMainLight = !m_Look.HasMainLight;
	if (button(
			lights, y + Pixels(29), "##side light", Icon::Light, m_Look.HasSideLight, true, "The light from the side"))
		m_Look.HasSideLight = !m_Look.HasSideLight;

	ImGui::SetCursorScreenPos({x, y});
	ImGui::InvisibleButton("shader preview", {side, side});
	NameItem(ImGui::GetItemID(), "shader preview");
	const ImGuiIO& io = ImGui::GetIO();
	if (ImGui::IsItemActive() && !ImGui::IsItemActivated()) // Else it would turn by what the mouse did before.
	{
		constexpr float turn = 2 * std::numbers::pi_v<float>;
		m_Look.Yaw = std::remainder(m_Look.Yaw + io.MouseDelta.x * 0.011f / ThemeScale(), turn);
		m_Look.Pitch = std::clamp(m_Look.Pitch + io.MouseDelta.y * 0.011f / ThemeScale(), -1.45f, 1.45f);
	}
	if (ImGui::IsItemHovered())
	{
		ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);
		if (io.MouseWheel != 0)
			m_Look.Away = std::clamp(m_Look.Away * std::pow(0.88f, io.MouseWheel), 0.35f, 2.5f);
		if (ImGui::IsMouseDoubleClicked(0))
		{
			const ShaderPictures::Look plain;
			m_Look.Yaw = plain.Yaw;
			m_Look.Pitch = plain.Pitch;
			m_Look.Away = plain.Away;
		}
		ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
	}
	ShaderPictures::Look look = m_Look;
	if (look.On == Body::Model && !renderer)
		look.On = Body::Sphere;
	m_Pictures.WishPreview(
		renderer, renderer ? world.TryGet<EditableMesh>(entity) : nullptr, look, static_cast<uint32_t>(side));
	ImDrawList* list = ImGui::GetWindowDrawList();
	const ImVec2 from{x, y}, to{x + side, y + side};
	list->AddRectFilled(from, to, s_Colors.Well, Pixels(4));
	if (const ImTextureID picture = m_Pictures.Preview(); picture != ImTextureID_Invalid)
		list->AddImageRounded(picture, from, to, {0, 0}, {1, 1}, IM_COL32_WHITE, Pixels(4));
	list->AddRect(from, to, s_Colors.Edge, Pixels(4));
	return std::max(to.y, below - Pixels(3));
}

void ShaderPanel::DrawParameters()
{
	const float width = ImGui::GetContentRegionAvail().x;
	std::vector<uint32_t> ids;
	for (const ShaderNode& node : m_Desk.Graph.Nodes)
		if (IsParameter(node.Kind))
			ids.push_back(node.Id);
	std::ranges::sort(ids); // Not by which one was clicked last.
	bool isAny = false;
	m_Changed.reset();
	ImGui::BeginDisabled(!m_Workspace.IsEditing());
	const size_t own = DrawOwnValues(width, isAny);
	if (isAny && !ids.empty()) // What follows belongs to the nodes, and so to all materials that look as they say.
	{
		const ImVec2 at = ImGui::GetCursorScreenPos();
		ImGui::GetWindowDrawList()->AddRectFilled(
			{at.x, at.y + Pixels(3)}, {at.x + width, at.y + Pixels(4)}, s_Colors.Edge);
		ImGui::Dummy({0, Pixels(7)});
	}
	for (const uint32_t id : ids)
	{
		ShaderNode& node = *m_Desk.Graph.Find(id);
		if (!HasWords(TitleOf(node), m_Filter))
			continue;
		isAny = true;
		ImGui::PushID(int(id));
		DrawParameter(node, width);
		ImGui::PopID();
	}
	ImGui::EndDisabled();
	if (m_Changed || m_IsChangeDone)
		m_Desk.Commit(m_Changed.value_or("Change node"), m_IsChangeDone);
	m_IsChangeDone = false;
	if (isAny)
		return;
	const ImVec2 at = ImGui::GetCursorScreenPos();
	ImGui::SetCursorScreenPos({at.x + Pixels(8), at.y + Pixels(4)});
	ImGui::PushTextWrapPos(width - Pixels(8));
	ImGui::TextDisabled("%s", ids.empty() && !own ? "Value, Colour, Vector and Image Texture nodes are listed here."
												  : "No parameter is called that");
	ImGui::PopTextWrapPos();
}

void ShaderPanel::DrawRowName(const RowName& name, ImVec2 at, ImVec2 size, float words)
{
	ImDrawList* list = ImGui::GetWindowDrawList();
	const float padding = Pixels(8), line = Pixels(29);
	const bool isActive = m_Desk.Now().Active == name.Node;
	if (isActive)
		list->AddRectFilled(at, {at.x + size.x, at.y + size.y}, s_Colors.Header);
	ImGui::SetCursorScreenPos(at);
	if (ImGui::InvisibleButton("name", {padding + words, line}))
	{
		m_Desk.Now().Pick(name.Node);
		Frame(false);
	}
	NameItem(ImGui::GetItemID(), ("parameter " + name.Text).c_str());
	const bool isHovered = ImGui::IsItemHovered();
	Hint("Show its node");
	DrawIcon(
		list, name.Look, {at.x + padding, at.y + std::floor((line - Pixels(15)) / 2)}, Pixels(15), ColorOf(name.Sort));
	TextIn(list, {at.x + padding + Pixels(22), at.y}, {at.x + padding + words - Pixels(4), at.y + line}, name.Text,
		isActive || isHovered ? s_Colors.Bright : s_Colors.Text);
}

size_t ShaderPanel::DrawOwnValues(float width, bool& isAnyShown)
{
	// Esc closes the colours in the middle of a drag, and then no field says any more that it is done.
	if (m_IsOwnDragged && !ImGui::IsAnyItemActive())
	{
		m_IsOwnDragged = false;
		m_Workspace.EndDrag();
	}
	const Engine::Material* material = m_Desk.MaterialShown();
	if (!material || m_Desk.IsDraft())
		return 0;
	const bool isLent = !m_Workspace.Edited.Assets().EditableTypeOf(m_Desk.Material()); // By a plugin.
	// Two such nodes give the same, so any of them will do.
	const auto user = [&](std::string_view output) -> uint32_t
	{
		for (const ShaderWire& wire : m_Desk.Graph.Wires)
			if (const ShaderNode* from = m_Desk.Graph.Find(wire.From);
				from && from->Kind == ShaderNodeKind::MaterialValues && wire.Output == output)
				return from->Id;
		return 0;
	};
	size_t count = 0;
	const float padding = Pixels(8), line = Pixels(29), inside = width - 2 * padding, words = std::floor(inside * 0.5f);
	// `draw` changes the value, and says what it is now.
	const auto row = [&](uint32_t node, const char* title, const char* field, ShaderSort sort,
						 const std::function<Edit(const char* id, float room, Json& value)>& draw)
	{
		if (!node)
			return;
		count++;
		if (!HasWords(title, m_Filter))
			return;
		isAnyShown = true;
		const ImVec2 at = ImGui::GetCursorScreenPos();
		ImGui::PushID(field);
		DrawRowName(
			{title, sort == ShaderSort::Color ? Icon::Drop : Icon::Ruler, sort, node}, at, {width, line}, words);
		ImGui::SetCursorScreenPos({at.x + padding + words, at.y + std::floor((line - FieldHeight()) / 2)});
		Json value;
		ImGui::BeginDisabled(isLent);
		const Edit edit = draw((std::string("##parameter ") + title).c_str(), inside - words, value);
		ImGui::EndDisabled();
		if (edit.IsChanged || edit.IsTakenBack)
		{
			m_Workspace.Run("Asset.Set",
				Json::MakeObject(
					{{"Asset", m_Desk.Material().ToText()}, {"Values", Json::MakeObject({{field, std::move(value)}})}}),
				{.MergeKey = m_Workspace.DragKey()});
			m_IsOwnDragged = true;
		}
		if (edit.IsDone || edit.IsTakenBack)
		{
			m_Workspace.EndDrag();
			m_IsOwnDragged = false;
		}
		ImGui::PopID();
		ImGui::SetCursorScreenPos({at.x, at.y + line});
		ImGui::Dummy({0, 0});
	};
	const auto color = [&](vec4 now, bool hasOpacity, bool isWithFourth)
	{
		return [=](const char* id, float room, Json& value)
		{
			vec4 shown = now;
			const Edit edit = ColorField(id, shown, hasOpacity, room);
			value = Json::MakeArray();
			for (int i = 0; i < (isWithFourth ? 4 : 3); i++)
				value.Append(double(shown[i]));
			return edit;
		};
	};
	const auto number = [&](float now, const NumberLook& look)
	{
		return [=](const char* id, float room, Json& value)
		{
			double shown = double(now);
			const Edit edit = NumberField(id, shown, look, room);
			value = shown;
			return edit;
		};
	};
	// It may be gone from the asset with the first of these commands, so all of it is a copy.
	const Engine::Material now = *material;
	const uint32_t opacity = user("Alpha"), emission = user("Emission");
	row(user("Color") ? user("Color") : opacity, "Colour", "Color", ShaderSort::Color,
		color(now.Color, opacity != 0, true));
	row(user("Metallic"), "Metallic", "Metalness", ShaderSort::Value, number(now.Metalness, {.Low = 0, .High = 1}));
	row(user("Roughness"), "Roughness", "Roughness", ShaderSort::Value, number(now.Roughness, {.Low = 0, .High = 1}));
	row(emission, "Emission", "Emission", ShaderSort::Color, color(vec4(now.Emission, 1), false, false));
	row(emission, "Emission Strength", "EmissionStrength", ShaderSort::Value,
		number(now.EmissionStrength, {.Low = 0, .Step = 0.01}));
	return count;
}

void ShaderPanel::DrawParameter(ShaderNode& node, float width)
{
	const ImVec2 at = ImGui::GetCursorScreenPos();
	const std::string name(TitleOf(node));
	const bool isVector = node.Kind == ShaderNodeKind::Vector, hasImage = InfoOf(node.Kind).HasImage;
	const float padding = Pixels(8), line = Pixels(29), height = isVector ? line + Pixels(27) : line,
				inside = width - 2 * padding, words = isVector ? inside : std::floor(inside * 0.5f);
	const Icon icon = hasImage                             ? Icon::Texture
					  : node.Kind == ShaderNodeKind::Color ? Icon::Drop
					  : isVector                           ? Icon::Axes
														   : Icon::Ruler;
	DrawRowName({name, icon, InfoOf(node.Kind).Outputs[0].Sort, node.Id}, at, {width, height}, words);

	const float room = inside - words, top = at.y + std::floor((line - FieldHeight()) / 2);
	ImGui::SetCursorScreenPos({at.x + padding + words, top});
	if (hasImage)
		DrawImageButton(node, room);
	else
	{
		const ShaderSocket& socket = InfoOf(node.Kind).Inputs[0];
		vec3 value = InputOf(node, 0);
		const std::string id = "##parameter " + name;
		Edit edit;
		if (node.Kind == ShaderNodeKind::Color)
		{
			vec4 color(value, 1);
			edit = ColorField(id.c_str(), color, false, room);
			value = vec3(color);
		}
		else if (!isVector)
		{
			double number = double(value.x);
			edit = NumberField(id.c_str(), number, {.Step = socket.Step}, room);
			value.x = float(number);
		}
		else
		{
			const float each = std::floor((inside - 2 * Pixels(4)) / 3);
			for (int i = 0; i < 3; i++)
			{
				double part = double(value[i]);
				ImGui::SetCursorScreenPos({at.x + padding + float(i) * (each + Pixels(4)), at.y + line - Pixels(1)});
				const Edit one = NumberField(std::format("{}.{}", id, "XYZ"[i]).c_str(), part,
					{.Step = socket.Step, .Axis = s_Colors.Axis(i)}, each);
				value[i] = float(part);
				edit.IsChanged |= one.IsChanged;
				edit.IsDone |= one.IsDone;
				edit.IsTakenBack |= one.IsTakenBack;
			}
		}
		if (edit.IsChanged || edit.IsTakenBack)
			node.Values.Set(socket.Name, ValueToJson(socket, value));
		Note(node, socket.Title, edit);
	}
	ImGui::SetCursorScreenPos({at.x, at.y + height});
	ImGui::Dummy({0, 0});
}

void ShaderPanel::DrawShaderCode(ImVec2 size)
{
	if (m_WrittenFor != m_Desk.Loaded())
	{
		m_WrittenFor = m_Desk.Loaded();
		m_Written = WriteShader(m_Desk.Graph);
		m_Code.Set(m_Written.Code);
	}
	const uint32_t active = m_Desk.Now().Active;
	m_Code.Draw("code", size,
		{.ColorOf = [&](size_t line) -> ImU32
			{
				const uint32_t node = line < m_Written.NodeOfLine.size() ? m_Written.NodeOfLine[line] : 0;
				if (!node)
					return 0;
				const bool isWrong = std::ranges::any_of(
					m_Report.Problems, [&](const ShaderProblem& problem) { return problem.Node == node; });
				return isWrong ? Fade(s_Colors.Bad, 0.22f) : node == active ? Fade(s_Colors.Accent, 0.22f) : 0;
			}});
}

} // namespace Engine::Editor::Ui
