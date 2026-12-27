#include "Editor/Window/PanelParts.h"

#include "Editor/Window/ItemBook.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cassert>
#include <cmath>
#include <format>
#include <stdexcept>

namespace Engine::Editor::Ui
{

namespace
{

constexpr float s_Edge = 8, s_Gap = 4; // Points.
constexpr int s_RowsAmongOthers = 6;   // Of a list that does not say how many.

constexpr Icon s_Icons[] = {Icon::None,
#define ENGINE_VIEW_ICON(name) Icon::name,
	ENGINE_VIEW_ICONS(ENGINE_VIEW_ICON)
#undef ENGINE_VIEW_ICON
};
static_assert(std::size(s_Icons) == static_cast<size_t>(ViewIcon::Count));

ImU32 InkOf(TextTone tone)
{
	return tone == TextTone::Dim ? s_Colors.Dim : tone == TextTone::Warning ? s_Colors.Warning : s_Colors.Text;
}

ViewEdit ToldAs(const Edit& edit)
{
	// What was taken back is another value once more, and the last one.
	return {.IsChanged = edit.IsChanged || edit.IsTakenBack,
		.IsDone = edit.IsDone || edit.IsTakenBack,
		.IsTakenBack = edit.IsTakenBack};
}

bool HasKeys()
{
	return ImGui::IsWindowFocused() && !ImGui::GetIO().WantTextInput;
}

// The window of a list. What is in it is asked of the plugin, which may throw: it has to be closed then as well.
class ListRoom
{
public:
	ListRoom(const std::string& name, ImVec2 size, bool hasGround)
	{
		ImGui::PushStyleColor(ImGuiCol_ChildBg, hasGround ? s_Colors.Side : 0);
		ImGui::BeginChild(name.c_str(), size, 0, ImGuiWindowFlags_NoNavInputs);
		ImGui::PopStyleColor();
	}
	~ListRoom() { ImGui::EndChild(); }
	ListRoom(const ListRoom&) = delete;
	ListRoom& operator=(const ListRoom&) = delete;
};

// `indent`: pixels, from which on it is drawn.
ViewPick DrawEntry(const ViewEntry& entry, float indent, bool isChosen)
{
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	ImDrawList* list = window->DrawList;
	const float height = RowHeight(), glyph = Pixels(15);
	const ImVec2 at(window->InnerRect.Min.x, ImGui::GetCursorScreenPos().y),
		end(window->InnerRect.Max.x, at.y + height);
	ImGui::SetNextItemAllowOverlap();
	const bool isPressed = ImGui::InvisibleButton("##entry", {std::max(1.0f, end.x - at.x), height}),
			   isHovered = ImGui::IsItemHovered();
	NameItem(ImGui::GetItemID(), entry.Label.c_str());
	if (isChosen)
		DrawSelectedRow(list, at, end, ImGui::IsWindowFocused());
	else if (isHovered)
		list->AddRectFilled(at, end, s_Colors.Hover);
	float left = at.x + indent;
	const ImU32 ink = isChosen && entry.Tone == TextTone::Plain ? s_Colors.Bright : InkOf(entry.Tone);
	if (entry.Icon != ViewIcon::None)
	{
		DrawIcon(list, IconOf(entry.Icon), {left, at.y + std::floor((height - glyph) / 2)}, glyph, ink);
		left += Pixels(21);
	}
	float right = end.x - Pixels(s_Edge);
	if (!entry.Remark.empty())
	{
		const float wide = std::min(TextWidth(entry.Remark), std::floor((right - left) / 2));
		TextIn(list, {right - wide, at.y}, {right + 1, end.y}, entry.Remark, isChosen ? s_Colors.Text : s_Colors.Dim);
		right -= wide + Pixels(s_Edge);
	}
	if (TextIn(list, {left, at.y}, {right, end.y}, entry.Label, ink))
		Hint(entry.Label);
	return {.IsChanged = isPressed, .IsOpened = isHovered && ImGui::IsMouseDoubleClicked(0)};
}

} // namespace

bool DrawProblem(const std::string& problem)
{
	const float edge = Pixels(10);
	ImGui::SetCursorPos({edge, ImGui::GetCursorPosY() + edge});
	DrawWords(problem, s_Colors.Warning, ImGui::GetContentRegionAvail().x - edge);
	return Button("Try Again", Icon::Refresh, {.IsFlat = false});
}

Icon IconOf(ViewIcon icon)
{
	return icon < ViewIcon::Count ? s_Icons[static_cast<size_t>(icon)] : Icon::None;
}

Result<void> PanelParts::Draw(const std::string& id, const std::function<EditorHost&()>& host, Room room,
	const std::function<Result<void>()>& draw)
{
	m_Host = &host;
	m_Room = room;
	Begin();
	const Result<void> good = draw();
	End();
	m_Host = nullptr;
	for (auto& [command, arguments] : std::exchange(m_Asked, {}))
		if (good)
			m_Workspace.Asked.push_back({id, std::move(command), std::move(arguments)});
	return good;
}

void PanelParts::Begin()
{
	m_Names.clear();
	m_NamesTop.reset();
	m_Beside = {};
	m_IsFull = false;
	m_Pictures.Begin();
	m_Rows.Begin(m_Workspace);
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
	if (m_Room == Room::Panel)
		ImGui::BeginChild("parts", {0, 0}, 0, ImGuiWindowFlags_NoNavInputs);
}

void PanelParts::End()
{
	EndSideBySide();
	if (m_Room == Room::Panel)
	{
		if (!m_IsFull)
			ImGui::Dummy({1, Pixels(s_Edge)});
		if (m_NamesTop) // Last, because it goes as far down as the rows.
			DragNamesWidth(m_Workspace.Settings().NamesWidth, *m_NamesTop);
		ImGui::EndChild();
	}
	ImGui::PopStyleVar();
	// They get onto the card between this picture and the next one.
	if (m_Workspace.Frame.HasCard && m_Pictures.AreWaiting())
		m_Workspace.StayAwake();
}

EditorHost& PanelParts::Host()
{
	assert(m_Host && *m_Host);
	return (*m_Host)();
}

void PanelParts::Run(std::string_view command, const Json& arguments)
{
	m_Asked.emplace_back(command, arguments);
}

// --- where things lie ---

std::string PanelParts::Named(std::string_view id)
{
	const std::string wanted(id.empty() ? "part" : id);
	const auto [entry, isNew] = m_Names.try_emplace(wanted, 1);
	if (isNew)
		return wanted;
	int& count = entry->second;
	std::string name;
	do
		name = std::format("{} {}", wanted, ++count);
	while (!m_Names.try_emplace(name, 1).second);
	return name;
}

PanelParts::Cell PanelParts::BeginCell()
{
	const ImRect& room = ImGui::GetCurrentWindow()->InnerRect;
	if (m_Beside.Count == 0)
		return {.Left = room.Min.x, .Right = room.Max.x, .Top = ImGui::GetCursorScreenPos().y};
	const float gap = Pixels(s_Gap), left = room.Min.x + Pixels(s_Edge), right = room.Max.x - Pixels(s_Edge),
				last = Pixels(m_Beside.Last);
	const int equal = m_Beside.Last > 0 ? m_Beside.Count - 1 : m_Beside.Count;
	const float all = right - left - gap * static_cast<float>(m_Beside.Count - 1) - last,
				each = std::max(1.0f, std::floor(all / static_cast<float>(equal))),
				from = left + static_cast<float>(m_Beside.Index) * (each + gap);
	return {.Left = from,
		.Right = m_Beside.Index + 1 < m_Beside.Count ? from + each : std::max(from + 1, right),
		.Top = m_Beside.Top,
		.IsAlone = false};
}

void PanelParts::EndCell(const Cell& cell, float height)
{
	if (cell.IsAlone)
	{
		ImGui::SetCursorScreenPos({cell.Left, cell.Top});
		ImGui::Dummy({1, height});
		return;
	}
	m_Beside.Bottom = std::max(m_Beside.Bottom, cell.Top + height);
	if (++m_Beside.Index == m_Beside.Count)
		EndSideBySide();
}

void PanelParts::EndSideBySide()
{
	if (m_Beside.Count == 0)
		return;
	ImGui::SetCursorScreenPos({ImGui::GetCurrentWindow()->InnerRect.Min.x, m_Beside.Top});
	ImGui::Dummy({1, m_Beside.Bottom + Pixels(2) - m_Beside.Top});
	m_Beside = {};
}

bool PanelParts::Section(std::string_view id, std::string_view label, ViewIcon icon, std::string_view remark)
{
	EndSideBySide();
	const std::string name = Named(id);
	bool isOpen = !m_Folded.contains(name);
	Ui::Section(std::format("{}###{}", label, name).c_str(), isOpen, IconOf(icon), remark);
	if (isOpen)
		m_Folded.erase(name);
	else
		m_Folded.insert(name);
	return isOpen;
}

void PanelParts::SideBySide(int count, float last)
{
	EndSideBySide();
	if (count < 2)
		return;
	const float top = ImGui::GetCursorScreenPos().y + Pixels(2);
	m_Beside = {.Count = count, .Last = std::max(0.0f, last), .Top = top, .Bottom = top};
}

void PanelParts::Row(std::string_view id, std::string_view label, const ViewField& look,
	const std::function<void(const char* name, const RowLook& look)>& draw)
{
	const std::string name = Named(id), shown(label), note(look.Note);
	const Cell cell = BeginCell();
	if (cell.IsAlone && !m_NamesTop)
		m_NamesTop = cell.Top;
	ImGui::SetCursorScreenPos({cell.Left, cell.Top});
	m_Rows.KeepWithin(cell.Left, cell.Right);
	draw(shown.c_str(), {.Note = note.c_str(), .Id = name.c_str(), .IsEnabled = look.IsEnabled});
	EndCell(cell, ImGui::GetCursorScreenPos().y - cell.Top);
}

// --- to read ---

void PanelParts::Text(std::string_view text, TextTone tone)
{
	const std::string shown(text);
	const Cell cell = BeginCell();
	const float edge = cell.IsAlone ? Pixels(10) : 0, above = Pixels(6),
				width = std::max(Pixels(20), cell.Width() - 2 * edge);
	const ImVec2 at(cell.Left + edge, cell.Top + above),
		size = ImGui::CalcTextSize(shown.c_str(), nullptr, false, width);
	ImGui::GetWindowDrawList()->AddText(
		ImGui::GetFont(), ImGui::GetFontSize(), at, InkOf(tone), shown.c_str(), nullptr, width);
	NamePlace({at.x + size.x / 2, at.y + size.y / 2}, shown.c_str());
	EndCell(cell, size.y + 2 * above);
}

void PanelParts::Value(std::string_view label, std::string_view value, std::string_view note)
{
	const Cell cell = BeginCell();
	NamePlace({cell.Left + cell.Width() * m_Workspace.Settings().NamesWidth + Pixels(s_Edge), cell.Top + Pixels(14)},
		std::string(value).c_str());
	Row(label, label, {.Note = note},
		[&](const char* name, const RowLook& look) { m_Rows.Reading(name, value, look); });
}

void PanelParts::Progress(std::string_view label, double share, std::string_view text)
{
	Row(label, label, {},
		[&](const char* name, const RowLook& look) { m_Rows.Progress(name, static_cast<float>(share), text, look); });
}

void PanelParts::Nothing(ViewIcon icon, std::string_view text, std::string_view more)
{
	EndSideBySide();
	const std::string shown(text), below(more);
	const char* const second = below.empty() ? nullptr : below.c_str();
	if (m_Room == Room::Panel)
		return EmptyNote(IconOf(icon), shown.c_str(), second);
	const ImVec2 size(ImGui::GetContentRegionAvail().x, Pixels(second ? 104.0f : 88.0f));
	ImGui::BeginChild(Named(shown).c_str(), size, 0, ImGuiWindowFlags_NoNavInputs | ImGuiWindowFlags_NoScrollbar);
	EmptyNote(IconOf(icon), shown.c_str(), second);
	ImGui::EndChild();
}

bool PanelParts::Picture(std::string_view id, const Image& image, float height)
{
	if (const Result<void> good = CheckPicture(id, image, s_LargestPicture); !good)
		throw std::invalid_argument(good.GetError().Message);
	const std::string name = Named(id);
	const Cell cell = BeginCell();
	const float edge = cell.IsAlone ? Pixels(s_Edge) : 0, above = Pixels(cell.IsAlone ? 4.0f : 2.0f),
				shape = static_cast<float>(image.Width) / static_cast<float>(image.Height);
	float wide = std::max(1.0f, cell.Width() - 2 * edge);
	if (height > 0)
		wide = std::min(wide, Pixels(height) * shape);
	const ImVec2 size(std::max(1.0f, std::floor(wide)), std::max(1.0f, std::floor(wide / shape))),
		at(std::floor((cell.Left + cell.Right - size.x) / 2), cell.Top + above);
	ImGui::SetCursorScreenPos(at);
	const bool isPressed = ImGui::InvisibleButton(("###" + name).c_str(), size);
	if (const ImTextureID texture = m_Pictures.Find(name, image))
		ImGui::GetWindowDrawList()->AddImage(texture, at, {at.x + size.x, at.y + size.y});
	EndCell(cell, size.y + 2 * above);
	return isPressed;
}

// --- to use ---

bool PanelParts::Button(std::string_view id, std::string_view label, const ViewButton& look)
{
	const std::string name = std::format("{}###{}", label, Named(id));
	const Cell cell = BeginCell();
	const float edge = cell.IsAlone ? Pixels(s_Edge) : 0, above = Pixels(cell.IsAlone ? 4.0f : 2.0f);
	// Alone one without words or without a body is no wider than it needs to be.
	const bool isWide = !cell.IsAlone || (!label.empty() && !look.IsFlat);
	ImGui::SetCursorScreenPos({cell.Left + edge, cell.Top + above});
	const bool isPressed = Ui::Button(name.c_str(), IconOf(look.Icon),
		{.IsOn = look.IsOn,
			.IsEnabled = look.IsEnabled,
			.IsFlat = look.IsFlat,
			.Width = isWide ? std::max(1.0f, cell.Width() - 2 * edge) : 0},
		look.Note);
	EndCell(cell, FieldHeight() + 2 * above);
	return isPressed;
}

bool PanelParts::CheckBox(std::string_view id, std::string_view label, bool& isOn, const ViewField& look)
{
	bool isChanged = false;
	Row(id, label, look, [&](const char* name, const RowLook& row) { isChanged = m_Rows.Switch(name, isOn, row); });
	return isChanged;
}

ViewEdit PanelParts::DrawNumber(
	std::string_view id, std::string_view label, double& value, const ViewNumber& look, bool isWhole)
{
	const std::string unit(look.Unit);
	Edit edit;
	Row(id, label, {.Note = look.Note, .IsEnabled = look.IsEnabled},
		[&](const char* name, RowLook row)
		{
			row.Low = look.Low;
			row.High = look.High;
			row.Step = look.Step;
			row.HasBar = look.HasBar;
			row.Unit = unit.c_str();
			row.IsWhole = isWhole;
			edit = m_Rows.Number(name, value, row);
		});
	return ToldAs(edit);
}

ViewEdit PanelParts::TextField(std::string_view id, std::string_view label, std::string& text, const ViewField& look)
{
	Edit edit;
	Row(id, label, look, [&](const char* name, const RowLook& row) { edit = m_Rows.Text(name, text, row); });
	return ToldAs(edit);
}

bool PanelParts::Choice(
	std::string_view id, std::string_view label, int& index, std::span<const std::string> names, const ViewField& look)
{
	std::vector<RowChoice> choices;
	for (const std::string& name : names)
		choices.push_back({.Name = name.empty() ? " " : name.c_str()}); // Dear ImGui insists on some name.
	bool isChanged = false;
	Row(id, label, look,
		[&](const char* name, const RowLook& row) { isChanged = m_Rows.Choice(name, index, choices, row); });
	return isChanged;
}

ViewEdit PanelParts::Color(std::string_view id, std::string_view label, vec3& color, const ViewField& look)
{
	Edit edit;
	Row(id, label, look, [&](const char* name, const RowLook& row) { edit = m_Rows.Color(name, color, row); });
	return ToldAs(edit);
}

ViewEdit PanelParts::Color(std::string_view id, std::string_view label, vec4& color, const ViewField& look)
{
	Edit edit;
	Row(id, label, look, [&](const char* name, const RowLook& row) { edit = m_Rows.Color(name, color, row); });
	return ToldAs(edit);
}

bool PanelParts::Search(std::string_view id, std::string& words, std::string_view hint)
{
	const std::string name = Named(id);
	const Cell cell = BeginCell();
	const float edge = cell.IsAlone ? Pixels(s_Edge) : 0, above = Pixels(cell.IsAlone ? 4.0f : 2.0f);
	ImGui::SetCursorScreenPos({cell.Left + edge, cell.Top + above});
	const bool isChanged =
		SearchField(name.c_str(), std::string(hint).c_str(), words, std::max(Pixels(40), cell.Width() - 2 * edge));
	EndCell(cell, FieldHeight() + 2 * above);
	return isChanged;
}

// --- lists ---

float PanelParts::HeightOfList(const Cell& cell, int rows)
{
	if (rows > 0 || m_Room == Room::Rows)
		return static_cast<float>(rows > 0 ? rows : s_RowsAmongOthers) * RowHeight();
	m_IsFull = true;
	// Measured from where it lies in the panel and not from where that is scrolled to, or it would grow while it is.
	const float left = ImGui::GetCurrentWindow()->InnerRect.Max.y - cell.Top - ImGui::GetScrollY();
	return std::max(4 * RowHeight(), std::floor(left) - (cell.IsAlone ? 0 : Pixels(2)));
}

ViewPick PanelParts::List(std::string_view id, size_t count, const std::function<ViewEntry(size_t)>& entry,
	std::optional<size_t>& chosen, int rows)
{
	const std::string name = Named(id);
	ListState& state = m_Lists[name];
	const Cell cell = BeginCell();
	const float height = HeightOfList(cell, rows);
	const int all = static_cast<int>(std::min<size_t>(count, std::numeric_limits<int>::max()));
	ViewPick pick;
	const auto choose = [&](int row)
	{
		pick.IsChanged |= chosen != static_cast<size_t>(row);
		chosen = static_cast<size_t>(row);
	};
	const auto chosenRow = [&] { return chosen && *chosen < count ? static_cast<int>(*chosen) : -1; };
	ImGui::SetCursorScreenPos({cell.Left, cell.Top});
	{
		const ListRoom room(name, {cell.Width(), height}, rows > 0);
		if (const std::optional<int> to = RowByKeys(chosenRow(), all))
			choose(*to);
		pick.IsOpened = chosenRow() >= 0 && HasKeys() && ImGui::IsKeyPressed(ImGuiKey_Enter, false);
		if (std::exchange(state.Revealed, chosen) != chosen && chosenRow() >= 0)
			RevealRow(chosenRow());
		ImGuiListClipper clipper;
		clipper.Begin(all, RowHeight());
		while (clipper.Step())
			for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++)
			{
				const ViewEntry shown = entry(static_cast<size_t>(i));
				ImGui::PushID(i);
				const ViewPick pressed = DrawEntry(shown, Pixels(s_Edge), chosenRow() == i);
				ImGui::PopID();
				if (pressed.IsChanged || pressed.IsOpened)
				{
					choose(i);
					state.Revealed = chosen; // It is under the mouse, and stays there.
				}
				pick.IsOpened |= pressed.IsOpened;
			}
	}
	EndCell(cell, height);
	return pick;
}

std::vector<PanelParts::TreeLine> PanelParts::LinesOf(
	const std::function<std::vector<uint64_t>(uint64_t)>& children, const ListState& state) const
{
	std::vector<TreeLine> lines;
	std::vector<uint64_t> above;
	const auto add = [&](const auto& self, uint64_t parent) -> void
	{
		for (const uint64_t number : children(parent))
		{
			if (std::ranges::find(above, number) != above.end())
				continue; // What is in itself would have no end.
			lines.push_back({.Number = number, .Depth = static_cast<int>(above.size())});
			if (!state.Open.contains(number))
				continue;
			above.push_back(number);
			self(self, number);
			above.pop_back();
		}
	};
	add(add, 0);
	return lines;
}

ViewPick PanelParts::Tree(std::string_view id, const std::function<std::vector<uint64_t>(uint64_t)>& children,
	const std::function<ViewEntry(uint64_t)>& entry, uint64_t& chosen, int rows)
{
	const std::string name = Named(id);
	ListState& state = m_Lists[name];
	const Cell cell = BeginCell();
	const float height = HeightOfList(cell, rows), fold = Pixels(16);
	const std::vector<TreeLine> lines = LinesOf(children, state);
	const int all = static_cast<int>(lines.size());
	ViewPick pick;
	const auto choose = [&](int row)
	{
		const uint64_t number = lines[static_cast<size_t>(row)].Number;
		pick.IsChanged |= std::exchange(chosen, number) != number;
	};
	const auto turn = [&](uint64_t number)
	{
		if (!state.Open.insert(number).second)
			state.Open.erase(number);
	};
	ImGui::SetCursorScreenPos({cell.Left, cell.Top});
	{
		const ListRoom room(name, {cell.Width(), height}, rows > 0);
		const auto found = std::ranges::find(lines, chosen, &TreeLine::Number);
		int now = found == lines.end() ? -1 : static_cast<int>(found - lines.begin());
		if (const std::optional<int> to = RowByKeys(now, all))
			choose(now = *to);
		else if (now >= 0 && HasKeys())
		{
			if (ImGui::IsKeyPressed(ImGuiKey_RightArrow))
				state.Open.insert(chosen);
			if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow))
				state.Open.erase(chosen);
			pick.IsOpened = ImGui::IsKeyPressed(ImGuiKey_Enter, false);
		}
		if (std::exchange(state.Revealed, chosen) != chosen && now >= 0)
			RevealRow(now);
		ImGuiListClipper clipper;
		clipper.Begin(all, RowHeight());
		while (clipper.Step())
			for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++)
			{
				const TreeLine line = lines[static_cast<size_t>(i)];
				const bool isOpen = static_cast<size_t>(i) + 1 < lines.size() &&
									lines[static_cast<size_t>(i) + 1].Depth > line.Depth,
						   folds = isOpen || !children(line.Number).empty();
				const ViewEntry shown = entry(line.Number);
				const ImVec2 at = ImGui::GetCursorScreenPos();
				const float indent = Pixels(4) + static_cast<float>(line.Depth) * Pixels(14);
				ImGui::PushID(i);
				const ViewPick pressed = DrawEntry(shown, indent + fold, chosen == line.Number);
				if (folds)
				{
					ImGui::SetCursorScreenPos({at.x + indent, at.y});
					if (ImGui::InvisibleButton("fold", {fold, RowHeight()}))
						turn(line.Number);
					NameItem(ImGui::GetItemID(), ("fold " + shown.Label).c_str());
					DrawIcon(ImGui::GetWindowDrawList(), isOpen ? Icon::Down : Icon::Right,
						{at.x + indent + Pixels(3), at.y + std::floor((RowHeight() - Pixels(10)) / 2)}, Pixels(10),
						ImGui::IsItemHovered() ? s_Colors.Bright : s_Colors.Dim);
				}
				ImGui::PopID();
				ImGui::SetCursorScreenPos(at);
				ImGui::Dummy({1, RowHeight()});
				if (pressed.IsChanged || pressed.IsOpened)
				{
					choose(i);
					state.Revealed = chosen;
				}
				pick.IsOpened |= pressed.IsOpened;
			}
	}
	EndCell(cell, height);
	return pick;
}

// --- described structs ---

ViewFields PanelParts::DrawFields(std::string_view id, const Type& type, void* value, bool isEnabled)
{
	EndSideBySide();
	const float top = ImGui::GetCursorScreenPos().y;
	const AnyValue standard(type);
	ViewFields edit;
	const PropertySource source{.Name = Named(id),
		.What = &type,
		.Values = {value},
		.Standard = standard.Data(),
		.Set = [&](const PropertyChange& change)
		{
			edit.IsDone |= change.IsDone;
			edit.IsTakenBack |= change.IsTakenBack;
			if (change.Values.AsObject().empty())
				return;
			if (const Result<void> good = SetFields(type, value, change.Values, type.Name); !good)
				return m_Workspace.Say(good.GetError().Describe(), LogLevel::Warning);
			edit.IsChanged = true;
			for (const Json::Member& member : change.Values.AsObject())
				edit.Values.Set(member.Name, member.Value);
		}};
	ImGui::BeginDisabled(!isEnabled);
	const size_t count = m_Fields.Draw(m_Workspace, source, {});
	ImGui::EndDisabled();
	if (count > 0 && !m_NamesTop)
		m_NamesTop = top;
	m_Fields.CarryOut(); // At once: whoever draws the panel is to be told now.
	return edit;
}

} // namespace Engine::Editor::Ui
