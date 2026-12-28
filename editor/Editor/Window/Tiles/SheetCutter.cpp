#include "Editor/Window/Tiles/SheetCutter.h"

#include "Editor/Commands/Answers.h"
#include "Editor/Window/SettingRows.h"
#include "Editor/Window/Widgets.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine::Editor::Ui
{

namespace
{

constexpr float Reach = 5;         // Points from an edge that is pulled.
constexpr int MostFrames = 10'000; // That are made of cells. Of more nobody moves one by hand.
constexpr float UsualTile = 16;    // Pixels.

vec2 GuessCell(uvec2 picture)
{
	const uint32_t less = std::min(picture.x, picture.y), more = std::max(picture.x, picture.y);
	if (more > less && more % less == 0)
		return vec2(static_cast<float>(less)); // A strip.
	const bool fits = less > uint32_t(UsualTile) && less % uint32_t(UsualTile) == 0 && more % uint32_t(UsualTile) == 0;
	return vec2(fits ? UsualTile : static_cast<float>(less));
}

} // namespace

bool SheetCutter::Fits(Workspace& workspace, AssetId texture)
{
	const Result<std::shared_ptr<const Texture>> loaded = workspace.Edited.Assets().Load<Texture>(texture);
	return loaded && !(*loaded)->IsHdr();
}

SheetCutter::Way SheetCutter::WayOf(const SpriteSheet& sheet)
{
	return !sheet.Frames.empty() ? Way::Free : sheet.CellSize.x > 0 && sheet.CellSize.y > 0 ? Way::Even : Way::Whole;
}

void SheetCutter::Write(Workspace& workspace, const std::vector<SpriteFrame>& frames, const char* label)
{
	workspace.Run("Asset.Set",
		Json::MakeObject(
			{{"Asset", m_Texture.ToText()}, {"Values", Json::MakeObject({{"Sheet.Frames", ToJson(frames)}})}}),
		{.Label = label});
}

void SheetCutter::Choose(Workspace& workspace, Way way)
{
	const SheetShape shape = workspace.Edited.Shapes().SheetOf(m_Texture);
	m_Chosen.reset();
	m_Tried.reset();
	if (way != Way::Free)
	{
		Json values = Json::MakeObject({{"Sheet.Frames", Json::MakeArray()}});
		if (way == Way::Whole)
			values.Set("Sheet.CellSize", ToJson(vec2(0)));
		else if (shape.Sheet.CellSize.x <= 0 || shape.Sheet.CellSize.y <= 0)
			values.Set("Sheet.CellSize", ToJson(GuessCell(shape.Picture)));
		workspace.Run("Asset.Set", Json::MakeObject({{"Asset", m_Texture.ToText()}, {"Values", std::move(values)}}),
			{.Label = "Cut the picture"});
		return;
	}
	const bool isWhole = WayOf(shape.Sheet) == Way::Whole;
	if (isWhole && FindFrames((*workspace.Edited.Assets().Load<Texture>(m_Texture))->Picture, 1, 2))
	{
		CutByGaps(workspace);
		return;
	}
	// The cells become frames with the same numbers, so that what shows them does not change.
	const int count = shape.Sheet.CountFrames(shape.Picture);
	if (count > MostFrames)
	{
		workspace.Say(
			std::format("{} cells are more than can be changed one by one: {}", count, MostFrames), LogLevel::Warning);
		return;
	}
	std::vector<SpriteFrame> frames;
	for (int i = 0; i < count; i++)
		frames.push_back(*shape.Sheet.FrameAt(i, shape.Picture));
	Write(workspace, frames, "Cut the picture");
}

void SheetCutter::CutByGaps(Workspace& workspace)
{
	m_Chosen.reset();
	workspace.Run("Sheet.Cut",
		Json::MakeObject({{"Texture", m_Texture.ToText()}, {"Pivot", ToJson(m_View.Shape().Sheet.Pivot)}}));
}

uint8_t SheetCutter::GripAt(ImVec2 mouse) const
{
	const std::vector<SpriteFrame>& frames = m_View.Shape().Sheet.Frames;
	if (m_Chosen && *m_Chosen < frames.size())
	{
		const ImVec2 low = m_View.ToScreen(frames[*m_Chosen].At),
					 high = m_View.ToScreen(frames[*m_Chosen].At + frames[*m_Chosen].Size);
		const float reach = Pixels(Reach);
		if (mouse.x > low.x - reach && mouse.y > low.y - reach && mouse.x < high.x + reach && mouse.y < high.y + reach)
		{
			// Of a very small one the lower and the right edge count, so that it can be made larger.
			uint8_t grip = std::abs(mouse.x - high.x) <= reach ? Right : std::abs(mouse.x - low.x) <= reach ? Left : 0;
			grip |= std::abs(mouse.y - high.y) <= reach ? Bottom : std::abs(mouse.y - low.y) <= reach ? Top : 0;
			return grip ? grip : uint8_t(All);
		}
	}
	return m_View.FrameAt(m_View.ToPixels(mouse)) ? All : New;
}

void SheetCutter::Pull(ImVec2 mouse)
{
	const SheetShape& shape = m_View.Shape();
	const vec2 picture(shape.Picture),
		way = glm::round(m_View.ToPixels(mouse)) - glm::round(m_View.ToPixels(m_PressedAt));
	SpriteFrame frame = m_Before;
	vec2 low = m_Before.At, high = m_Before.At + m_Before.Size;
	if (m_Grip == New)
	{
		const vec2 a = glm::clamp(glm::round(m_View.ToPixels(m_PressedAt)), vec2(0), picture),
				   b = glm::clamp(glm::round(m_View.ToPixels(mouse)), vec2(0), picture);
		low = glm::min(a, b);
		high = glm::max(a, b);
	}
	else if (m_Grip == All)
	{
		low = glm::clamp(low + way, vec2(0), picture - m_Before.Size);
		high = low + m_Before.Size;
	}
	else
	{
		if (m_Grip & Left)
			low.x = std::clamp(low.x + way.x, 0.0f, high.x - 1);
		if (m_Grip & Right)
			high.x = std::clamp(high.x + way.x, low.x + 1, picture.x);
		if (m_Grip & Top)
			low.y = std::clamp(low.y + way.y, 0.0f, high.y - 1);
		if (m_Grip & Bottom)
			high.y = std::clamp(high.y + way.y, low.y + 1, picture.y);
	}
	frame.At = low;
	frame.Size = high - low;
	if (frame.Size.x < 1 || frame.Size.y < 1)
		return;
	if (!m_Tried)
		m_Tried = shape.Sheet;
	if (m_Grip == New && !m_Chosen)
	{
		m_Chosen = m_Tried->Frames.size();
		m_Tried->Frames.emplace_back();
	}
	if (*m_Chosen < m_Tried->Frames.size())
		m_Tried->Frames[*m_Chosen] = frame;
}

void SheetCutter::Cut(Workspace& workspace)
{
	const ImGuiIO& io = ImGui::GetIO();
	const std::vector<SpriteFrame>& frames = m_View.Shape().Sheet.Frames;
	if (m_Chosen && !m_Tried && *m_Chosen >= frames.size())
		m_Chosen.reset(); // It was undone.
	if (m_Grip != Nothing)
	{
		workspace.StayAwake();
		if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
		{
			if (m_Grip == New)
				m_Chosen.reset();
			m_Tried.reset();
			m_Grip = Nothing;
			return;
		}
		if (m_Tried || ImGui::IsMouseDragging(ImGuiMouseButton_Left, Pixels(3)))
			Pull(io.MousePos);
		if (ImGui::IsMouseDown(ImGuiMouseButton_Left))
			return;
		if (m_Tried && *m_Chosen < m_Tried->Frames.size())
		{
			const SpriteFrame& now = m_Tried->Frames[*m_Chosen];
			if (m_Grip == New || now.At != m_Before.At || now.Size != m_Before.Size)
				Write(workspace, m_Tried->Frames, m_Grip == New ? "Add a frame" : "Change a frame");
		}
		m_Tried.reset();
		m_Grip = Nothing;
		return;
	}
	if (m_View.IsUnderMouse())
	{
		const uint8_t grip = GripAt(io.MousePos);
		const bool isWide = grip & (Left | Right), isHigh = grip & (Top | Bottom);
		if (isWide || isHigh)
			ImGui::SetMouseCursor(isWide && isHigh ? ((grip & Left) != 0) == ((grip & Top) != 0)
														 ? ImGuiMouseCursor_ResizeNWSE
														 : ImGuiMouseCursor_ResizeNESW
								  : isWide         ? ImGuiMouseCursor_ResizeEW
												   : ImGuiMouseCursor_ResizeNS);
		if (m_View.IsPressed())
		{
			m_Grip = grip;
			m_PressedAt = io.MousePos;
			if (grip == All)
				m_Chosen = static_cast<size_t>(*m_View.FrameAt(m_View.ToPixels(io.MousePos)));
			if (grip == New)
				m_Chosen.reset();
			m_Before = m_Chosen
						   ? frames[*m_Chosen]
						   : SpriteFrame{.Pivot = m_View.Shape().Sheet.Pivot, .Border = m_View.Shape().Sheet.Border};
			return;
		}
	}
	if (m_Chosen && !io.WantTextInput && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) &&
		ImGui::IsKeyPressed(ImGuiKey_Delete, false))
	{
		std::vector<SpriteFrame> left = frames;
		left.erase(left.begin() + static_cast<ptrdiff_t>(*m_Chosen));
		m_Chosen.reset();
		Write(workspace, left, "Remove a frame");
	}
}

void SheetCutter::DrawFrames() const
{
	const SheetShape& shape = m_View.Shape();
	ImDrawList* list = ImGui::GetWindowDrawList();
	const std::optional<int> under = m_Grip == Nothing && m_View.IsUnderMouse()
										 ? m_View.FrameAt(m_View.ToPixels(ImGui::GetIO().MousePos))
										 : std::nullopt;
	const auto mark = [&](const SpriteFrame& frame, ImU32 color, float thickness)
	{
		const ImVec2 low = m_View.ToScreen(frame.At), high = m_View.ToScreen(frame.At + frame.Size);
		list->AddRect(
			{low.x - 1, low.y - 1}, {high.x + 1, high.y + 1}, IM_COL32(0, 0, 0, 160), 0, thickness + Pixels(2));
		list->AddRect({low.x - 1, low.y - 1}, {high.x + 1, high.y + 1}, color, 0, thickness);
	};
	std::optional<int> named = under;
	if (under && WayOf(shape.Sheet) != Way::Whole)
		if (const std::optional<SpriteFrame> frame = shape.Sheet.FrameAt(*under, shape.Picture))
			mark(*frame, Fade(s_Colors.Bright, 0.8f), Pixels(1));
	if (m_Chosen && *m_Chosen < shape.Sheet.Frames.size())
	{
		mark(shape.Sheet.Frames[*m_Chosen], s_Colors.AccentHot, Pixels(1.5f));
		if (!under || m_Grip != Nothing)
			named = static_cast<int>(*m_Chosen);
	}
	// Its number, by which sprites and tiles name it, and its size.
	const std::optional<SpriteFrame> frame = named ? shape.Sheet.FrameAt(*named, shape.Picture) : std::nullopt;
	const vec2 size = frame ? frame->Size : vec2(shape.Picture);
	const std::string text =
		frame && WayOf(shape.Sheet) != Way::Whole
			? std::format("{}{}{}: {} \xC3\x97 {}", *named, frame->Name.empty() ? "" : " ", frame->Name, size.x, size.y)
			: std::format("{} \xC3\x97 {}", size.x, size.y);
	const ImVec2 corner = ImGui::GetWindowPos(),
				 low(corner.x + Pixels(6), corner.y + ImGui::GetWindowSize().y - Pixels(28)),
				 high(low.x + TextWidth(text) + Pixels(12), low.y + Pixels(22));
	list->AddRectFilled(low, high, s_Colors.Glass, Pixels(5));
	TextIn(list, {low.x + Pixels(6), low.y}, high, text, s_Colors.Bright);
}

float SheetCutter::Draw(Workspace& workspace, AssetId texture, float height)
{
	if (std::exchange(m_Texture, texture) != texture)
	{
		m_Chosen.reset();
		m_Tried.reset();
		m_Grip = Nothing;
	}
	const ImVec2 at = ImGui::GetCursorScreenPos();
	const float width = ImGui::GetContentRegionAvail().x - Pixels(8), gap = Pixels(4);
	const SpriteSheet now = workspace.Edited.Shapes().SheetOf(texture).Sheet; // The buttons change it.
	Way way = WayOf(now);
	ImGui::BeginDisabled(!workspace.IsEditing());
	constexpr RowChoice ways[] = {{"Whole", "All of the picture is one frame"},
		{"Even", "Cells of one size, as large as the Sheet's Cell Size"},
		{"Free", "Each frame by itself: drag over the picture for a new one, and drag one or its edges to change it"}};
	const bool canHaveClips = way != Way::Whole || !now.Clips.empty();
	bool showsClips = m_ShowsClips && canHaveClips;
	const float clips = canHaveClips ? ButtonWidth(Icon::Film, "Clips") + gap : 0;
	const float beside = (way == Way::Free && !showsClips ? 2 * (Pixels(30) + gap) : 0) + clips;
	int index = static_cast<int>(way);
	if (WordChoice(index, ways, width - beside))
		Choose(workspace, static_cast<Way>(index));
	if (canHaveClips)
	{
		ImGui::SetCursorScreenPos({at.x + width - clips + gap, at.y});
		if (Button("Clips", Icon::Film, {.IsOn = showsClips, .IsFlat = false},
				"Clips\nDrag over frames for a new one. Ctrl adds to the open one, Shift continues to a frame"))
			m_ShowsClips = showsClips = !showsClips;
	}
	if (beside > clips)
	{
		ImGui::SetCursorScreenPos({at.x + width - beside + gap, at.y});
		if (Button("##by gaps", Icon::Tiles, {.IsFlat = false, .Width = Pixels(30)},
				"By Gaps\nFinds the frames by what is empty between them"))
			CutByGaps(workspace);
		ImGui::SetCursorScreenPos({at.x + width - clips - Pixels(30), at.y});
		if (Button("##remove frame", Icon::Trash,
				{.IsEnabled = m_Chosen && *m_Chosen < now.Frames.size(), .IsFlat = false, .Width = Pixels(30)},
				"Remove the frame", "Del"))
		{
			std::vector<SpriteFrame> left = now.Frames;
			left.erase(left.begin() + static_cast<ptrdiff_t>(*m_Chosen));
			m_Chosen.reset();
			Write(workspace, left, "Remove a frame");
		}
	}
	ImGui::EndDisabled();
	ImGui::SetCursorScreenPos({at.x, at.y + FieldHeight() + gap});
	m_View.Begin(workspace, texture, {width, height - FieldHeight() - gap}, m_Tried ? &*m_Tried : nullptr);
	way = WayOf(m_View.Shape().Sheet);
	if (showsClips)
		m_Chosen.reset(); // Del is about the clip's frames then.
	else if (way == Way::Free && workspace.IsEditing())
		Cut(workspace);
	if (!m_View.Shape().IsPlain())
		DrawFrames();
	if (showsClips)
		m_Clips.ChooseOver(workspace, texture, m_View);
	m_View.End();
	if (showsClips)
	{
		ImGui::SetCursorScreenPos({at.x, at.y + height + gap});
		m_Clips.Draw(workspace, texture, width);
		height += gap + m_Clips.HeightOf(workspace, texture, width);
	}
	ImGui::SetCursorScreenPos({at.x, at.y + height});
	return height;
}

} // namespace Engine::Editor::Ui
