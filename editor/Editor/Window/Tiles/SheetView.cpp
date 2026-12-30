#include "Editor/Window/Tiles/SheetView.h"

#include "Editor/Window/ItemBook.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>

namespace Engine::Editor::Ui
{

namespace
{

// Whole multiples, so that all pixels of a small picture are equally large.
constexpr float s_Zooms[] = {1.0f / 256, 1.0f / 128, 1.0f / 64, 1.0f / 32, 1.0f / 16, 1.0f / 8, 1.0f / 6, 0.25f,
	1.0f / 3, 0.5f, 1, 2, 3, 4, 5, 6, 8, 10, 12, 16, 20, 24, 32, 48, 64};
constexpr float SmallestTile = 28; // Points that a cell takes at least, when a sheet is shown for the first time.

} // namespace

void SheetView::Frame(vec2 room)
{
	const vec2 picture(m_Shape.Picture);
	float wanted = std::min(room.x / picture.x, room.y / picture.y);
	if (const vec2 cell = m_Shape.Sheet.CellSize; m_Shape.Sheet.Frames.empty() && cell.x > 0 && cell.y > 0)
		wanted = std::max(wanted, Pixels(SmallestTile) / std::min(cell.x, cell.y));
	m_Paper.Unit = s_Zooms[0];
	for (const float zoom : s_Zooms)
		if (zoom <= wanted)
			m_Paper.Unit = zoom;
	m_Paper.Corner = {0, 0};
}

// Where there is more room than picture it stands in the middle, and at the top; else no edge of it leaves its own.
void SheetView::KeepInside(vec2 room)
{
	const vec2 picture(m_Shape.Picture), seen = room / m_Paper.Unit;
	const auto keep = [](float at, float all, float part)
	{ return part >= all ? (all - part) / 2 : std::clamp(at, 0.0f, all - part); };
	m_Paper.Corner.x = keep(m_Paper.Corner.x, picture.x, seen.x);
	m_Paper.Corner.y = seen.y >= picture.y ? 0 : keep(m_Paper.Corner.y, picture.y, seen.y);
}

void SheetView::Begin(
	Workspace& workspace, AssetId texture, ImVec2 size, const SpriteSheet* cuts, std::optional<ImTextureID> preview)
{
	const uint64_t revision = workspace.Edited.Assets().Revision();
	if (texture != m_Texture || revision != m_Revision || (m_IsTried && !cuts))
	{
		m_Shape = workspace.Edited.Shapes().SheetOf(texture);
		m_Revision = revision;
	}
	m_IsTried = cuts != nullptr;
	if (cuts)
		m_Shape.Sheet = *cuts;
	if (std::exchange(m_Texture, texture) != texture || std::exchange(m_Size, m_Shape.Picture) != m_Shape.Picture)
		m_IsFramed = false;
	m_Size = m_Shape.Picture;

	ImGui::PushStyleColor(ImGuiCol_ChildBg, s_CanvasGround);
	ImGui::BeginChild("sheet", size, 0,
		ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoMove |
			ImGuiWindowFlags_NoNav);
	ImGui::PopStyleColor();
	m_Paper.Low = ImGui::GetWindowPos();
	m_Paper.High = {m_Paper.Low.x + size.x, m_Paper.Low.y + size.y};
	m_IsHovered = m_IsPressed = false;
	if (size.x < 1 || size.y < 1)
		return;
	ImGui::SetNextItemAllowOverlap();
	ImGui::InvisibleButton("sheet", size,
		ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
	NameItem(ImGui::GetItemID(), "sheet");
	if (m_Shape.IsPlain())
		return;
	m_IsHovered = ImGui::IsItemHovered();
	m_IsPressed = ImGui::IsItemActivated() && ImGui::IsMouseClicked(0);

	const ImGuiIO& io = ImGui::GetIO();
	const vec2 room(size.x, size.y);
	if (!std::exchange(m_IsFramed, true))
		Frame(room);
	if (m_IsHovered && io.MouseWheel != 0)
	{
		const vec2 at = ToPixels(io.MousePos);
		const auto closest =
			std::ranges::min_element(s_Zooms, {}, [&](float zoom) { return std::abs(zoom - m_Paper.Unit); });
		const ptrdiff_t next = std::clamp<ptrdiff_t>(
			closest - std::begin(s_Zooms) + (io.MouseWheel > 0 ? 1 : -1), 0, std::ssize(s_Zooms) - 1);
		m_Paper.Unit = s_Zooms[next];
		m_Paper.Corner = {at.x - (io.MousePos.x - m_Paper.Low.x) / m_Paper.Unit,
			at.y - (io.MousePos.y - m_Paper.Low.y) / m_Paper.Unit};
		workspace.StayAwake();
	}
	if (ImGui::IsItemActive() && (io.MouseDown[1] || io.MouseDown[2]))
	{
		m_Paper.Corner.x -= io.MouseDelta.x / m_Paper.Unit;
		m_Paper.Corner.y -= io.MouseDelta.y / m_Paper.Unit;
	}
	KeepInside(room);
	DrawPicture(workspace, texture, preview);
	DrawCuts(ImGui::GetWindowDrawList());
}

void SheetView::End()
{
	ImGui::EndChild();
}

void SheetView::DrawPicture(Workspace& workspace, AssetId texture, std::optional<ImTextureID> preview)
{
	ImDrawList* list = ImGui::GetWindowDrawList();
	const ImVec2 low = ToScreen({0, 0}), high = ToScreen(vec2(m_Shape.Picture)),
				 from(std::max(low.x, m_Paper.Low.x), std::max(low.y, m_Paper.Low.y)),
				 to(std::min(high.x, m_Paper.High.x), std::min(high.y, m_Paper.High.y));
	const float square = Pixels(8);
	ImGui::RenderColorRectWithAlphaCheckerboard(list, from, to, IM_COL32(58, 60, 64, 128), 1.0f, square,
		{std::fmod(low.x - from.x, 2 * square), std::fmod(low.y - from.y, 2 * square)});
	SheetPictures& pictures = workspace.Sheets();
	const ImTextureID picture = preview ? *preview : pictures.Find(texture, m_Paper.Unit < 1);
	if (picture != ImTextureID_Invalid)
		list->AddImage(ImTextureRef(picture), low, high);
	if (workspace.Frame.HasCard && pictures.IsWaiting())
		workspace.StayAwake();
}

void SheetView::DrawCuts(ImDrawList* list) const
{
	const SpriteSheet& sheet = m_Shape.Sheet;
	constexpr ImU32 ink = IM_COL32(255, 255, 255, 46);
	const vec2 first = ToPixels(m_Paper.Low), last = ToPixels(m_Paper.High);
	if (!sheet.Frames.empty())
	{
		for (const SpriteFrame& frame : sheet.Frames)
			if (frame.At.x < last.x && frame.At.y < last.y && frame.At.x + frame.Size.x > first.x &&
				frame.At.y + frame.Size.y > first.y)
			{
				// They lie anywhere, so each has to be seen, on light pictures and on dark ones.
				const ImVec2 low = ToScreen(frame.At), high = ToScreen(frame.At + frame.Size);
				list->AddRect({low.x - 1, low.y - 1}, {high.x + 1, high.y + 1}, IM_COL32(0, 0, 0, 120));
				list->AddRect(low, high, IM_COL32(255, 255, 255, 130));
			}
		return;
	}
	if (sheet.CellSize.x <= 0 || sheet.CellSize.y <= 0 ||
		std::min(sheet.CellSize.x, sheet.CellSize.y) * m_Paper.Unit < Pixels(5))
		return;
	const uvec2 cells = sheet.Cells(m_Shape.Picture);
	const vec2 step = sheet.CellSize + sheet.Spacing, end = sheet.Margin + vec2(cells) * step - sheet.Spacing;
	for (int axis = 0; axis < 2; axis++)
		for (uint32_t i = 0; i <= cells[axis]; i++)
		{
			const auto line = [&](float at)
			{
				if (at < first[axis] || at > last[axis])
					return;
				const ImVec2 a = ToScreen(axis == 0 ? vec2(at, sheet.Margin.y) : vec2(sheet.Margin.x, at)),
							 b = ToScreen(axis == 0 ? vec2(at, end.y) : vec2(end.x, at));
				list->AddLine({std::floor(a.x) + 0.5f, std::floor(a.y) + 0.5f},
					{std::floor(b.x) + 0.5f, std::floor(b.y) + 0.5f}, ink);
			};
			const float at = sheet.Margin[axis] + float(i) * step[axis];
			if (i < cells[axis])
				line(at);
			if (i > 0 && (sheet.Spacing[axis] > 0 || i == cells[axis]))
				line(at - sheet.Spacing[axis]);
		}
}

std::optional<int> SheetView::FrameAt(vec2 pixel) const
{
	const SpriteSheet& sheet = m_Shape.Sheet;
	const auto isIn = [&](const SpriteFrame& frame)
	{
		return glm::all(glm::greaterThanEqual(pixel, frame.At)) &&
			   glm::all(glm::lessThan(pixel, frame.At + frame.Size));
	};
	if (!sheet.Frames.empty())
	{
		std::optional<int> best; // The smallest: one may lie in another.
		for (size_t i = 0; i < sheet.Frames.size(); i++)
		{
			const auto area = [&](size_t which) { return sheet.Frames[which].Size.x * sheet.Frames[which].Size.y; };
			if (isIn(sheet.Frames[i]) && (!best || area(i) < area(static_cast<size_t>(*best))))
				best = static_cast<int>(i);
		}
		return best;
	}
	const uvec2 cells = sheet.Cells(m_Shape.Picture);
	const vec2 size = sheet.CellSize.x > 0 && sheet.CellSize.y > 0 ? sheet.CellSize : vec2(m_Shape.Picture);
	const vec2 cell = glm::floor((pixel - sheet.Margin) / (size + sheet.Spacing));
	if (cell.x < 0 || cell.y < 0 || cell.x >= float(cells.x) || cell.y >= float(cells.y))
		return {};
	return static_cast<int>(cell.y) * static_cast<int>(cells.x) + static_cast<int>(cell.x);
}

} // namespace Engine::Editor::Ui
