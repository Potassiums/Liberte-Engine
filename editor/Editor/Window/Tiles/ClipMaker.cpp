#include "Editor/Window/Tiles/ClipMaker.h"

#include "Editor/Commands/Answers.h"
#include "Editor/Tiles/ClipFrames.h"
#include "Editor/Window/CanvasLook.h"
#include "Editor/Window/ItemBook.h"
#include "Editor/Window/Tiles/SheetPictures.h"
#include "Editor/Window/Widgets.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>
#include <utility>

namespace Engine::Editor::Ui
{

namespace
{

constexpr float Gap = 4; // Points.
constexpr float PreviewSize = 88;
constexpr float RowSize = 46;       // Of a frame in the row.
constexpr float BarRoom = 12;       // For the row's scroll bar.
constexpr float HoldSeconds = 0.6f; // That the preview shows the last frame of a clip that does not loop.

const SpriteClip* FindClip(const std::vector<SpriteClip>& clips, const std::string& name)
{
	const auto found = std::ranges::find(clips, name, &SpriteClip::Name);
	return found == clips.end() ? nullptr : &*found;
}

std::string FreeClipName(const std::vector<SpriteClip>& clips)
{
	std::string name = "Clip";
	for (int i = 2; FindClip(clips, name); i++)
		name = std::format("Clip {}", i);
	return name;
}

bool IsIn(const std::vector<int>& numbers, int number)
{
	return std::ranges::find(numbers, number) != numbers.end();
}

void RemoveClip(std::vector<SpriteClip>& clips, const std::string& name)
{
	std::erase_if(clips, [&](const SpriteClip& clip) { return clip.Name == name; });
	for (SpriteClip& clip : clips)
		if (clip.Next == name)
			clip.Next.clear();
}

// Part of the sheet's picture.
void DrawFrame(
	ImDrawList* list, ImTextureID picture, const SheetShape& shape, const SpriteFrame& frame, ImVec2 low, float scale)
{
	const vec2 all(shape.Picture), from = frame.At / all, to = (frame.At + frame.Size) / all;
	list->AddImage(ImTextureRef(picture), low, {low.x + frame.Size.x * scale, low.y + frame.Size.y * scale},
		{from.x, from.y}, {to.x, to.y});
}

// Whole multiples of small pictures, so that their pixels stay equally large.
float WholeScale(float scale)
{
	return scale > 1 ? std::floor(scale) : scale;
}

} // namespace

// --- what is changed ---

std::vector<SpriteClip> ClipMaker::ClipsOf(Workspace& workspace, AssetId texture)
{
	return workspace.Edited.Shapes().SheetOf(texture).Sheet.Clips;
}

void ClipMaker::Write(
	Workspace& workspace, AssetId texture, const std::vector<SpriteClip>& clips, const std::string& label)
{
	workspace.Run("Asset.Set",
		Json::MakeObject({{"Asset", texture.ToText()}, {"Values", Json::MakeObject({{"Sheet.Clips", ToJson(clips)}})}}),
		{.Label = label});
}

template <class Change>
void ClipMaker::ChangeOpen(Workspace& workspace, AssetId texture, const char* label, Change&& change)
{
	std::vector<SpriteClip> clips = ClipsOf(workspace, texture);
	const auto open = std::ranges::find(clips, m_Open, &SpriteClip::Name);
	if (open == clips.end())
		return;
	change(*open);
	Write(workspace, texture, clips, label);
}

void ClipMaker::Take(std::string name)
{
	if (m_Open != name)
		Forget();
	m_Open = std::move(name);
}

void ClipMaker::Forget()
{
	EndDrag();
	m_Chosen.clear();
	m_LastPlace.reset();
	m_LastFrame.reset();
	m_Start.reset();
	m_Seconds = 0;
	m_IsPaused = false;
}

void ClipMaker::EndDrag()
{
	m_Drag = Drag::None;
	m_Going.clear();
	m_Target.reset();
	m_Rate.reset();
}

void ClipMaker::Follow(Workspace& workspace, AssetId texture)
{
	const std::vector<SpriteClip> clips = ClipsOf(workspace, texture);
	if (std::exchange(m_LastDrawn, ImGui::GetFrameCount()) < ImGui::GetFrameCount() - 1)
		EndDrag(); // Details has shown something else, and nobody saw the mouse being released.
	if (std::exchange(m_Texture, texture) != texture)
	{
		Forget(); // Also if a clip here has the same name.
		Take(clips.empty() ? "" : clips.front().Name);
	}
	if (const SpriteClip* open = FindClip(clips, m_Open))
	{
		const auto isGone = [&](int place) { return static_cast<size_t>(place) >= open->Frames.size(); };
		std::erase_if(m_Chosen, isGone);
		if (m_LastPlace && isGone(*m_LastPlace))
		{
			EndDrag();
			m_LastPlace.reset();
		}
	}
	else
	{
		const std::optional<int> start = m_Start;
		Take(clips.empty() ? "" : clips.back().Name);
		if (start)
			m_LastFrame = start;
	}
	const SheetShape& shape = workspace.Edited.Shapes().SheetOf(texture);
	if (m_LastFrame && !shape.Sheet.FrameAt(*m_LastFrame, shape.Picture)) // It was cut anew.
		m_LastFrame.reset();
}

void ClipMaker::Make(Workspace& workspace, AssetId texture, std::vector<int> frames)
{
	std::vector<SpriteClip> clips = ClipsOf(workspace, texture);
	SpriteClip clip{.Name = FreeClipName(clips), .Frames = std::move(frames)};
	if (!clips.empty()) // Most movements of a figure are drawn for the same pace.
		clip.Rate = clips.back().Rate;
	const std::string name = clip.Name;
	clips.push_back(std::move(clip));
	Write(workspace, texture, clips, "Create a clip");
	Take(name);
}

void ClipMaker::Double(Workspace& workspace, AssetId texture)
{
	ChangeOpen(workspace, texture, "Duplicate frames of a clip",
		[&](SpriteClip& clip) { m_Chosen = DoubleFrames(clip, m_Chosen); });
	if (!m_Chosen.empty())
		m_LastPlace = m_Chosen.front();
}

void ClipMaker::RemoveChosen(Workspace& workspace, AssetId texture)
{
	std::vector<SpriteClip> clips = ClipsOf(workspace, texture);
	const auto open = std::ranges::find(clips, m_Open, &SpriteClip::Name);
	if (open == clips.end() || m_Chosen.empty())
		return;
	RemoveFrames(*open, std::exchange(m_Chosen, {}));
	m_LastPlace.reset();
	if (open->Frames.empty()) // Then it is none.
		RemoveClip(clips, m_Open);
	Write(workspace, texture, clips, "Remove frames of a clip");
}

void ClipMaker::DrawEventBox(Workspace& workspace, AssetId texture, ImVec2 at)
{
	if (!BeginPopupMenu("frame event", at))
		return;
	if (std::exchange(m_AsksForEvent, false))
		ImGui::SetKeyboardFocusHere();
	// Also if it was not changed: what is shown is what all of them get.
	const bool isDone = TextField("##event name", m_EventName, Pixels(180)).IsDone ||
						(ImGui::IsItemDeactivated() && (ImGui::IsKeyPressed(ImGuiKey_Enter, false) ||
														   ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)));
	Hint("Sent to scripts as OnEvent when the frame is shown\nEmpty: no event");
	if (isDone)
		ChangeOpen(workspace, texture, "Event of a clip",
			[&](SpriteClip& clip) { RenameEvents(clip, m_Chosen, m_EventWas, m_EventName); });
	if (isDone || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
		ImGui::CloseCurrentPopup();
	EndPopupMenu();
}

// --- over the picture ---

void ClipMaker::ClickOn(Workspace& workspace, AssetId texture, int frame)
{
	const ImGuiIO& io = ImGui::GetIO();
	const std::vector<SpriteClip> clips = ClipsOf(workspace, texture);
	const SpriteClip* open = FindClip(clips, m_Open);
	const SheetShape& shape = workspace.Edited.Shapes().SheetOf(texture);
	std::optional<int> from = m_LastFrame;
	if (!from && open && shape.Sheet.FrameAt(open->Frames.back(), shape.Picture)) // It may be older than how it is cut.
		from = open->Frames.back();
	// Only what is clicked on its own is where Shift goes on from. What was added is the end of the open clip, for as
	// long as nobody takes it back.
	m_LastFrame.reset();
	if (io.KeyShift && from)
	{
		// From there to this one, backwards as well.
		const bool goesOn = open && open->Frames.back() == *from;
		const int step = frame < *from ? -1 : 1;
		std::vector<int> frames;
		for (int i = goesOn ? *from + step : *from; i != frame + step; i += step)
			if (shape.Sheet.FrameAt(i, shape.Picture)) // One cut by hand may lie beyond the picture.
				frames.push_back(i);
		if (!goesOn)
		{
			Make(workspace, texture, std::move(frames));
			m_Start = from;
		}
		else
			ChangeOpen(workspace, texture, "Add frames to a clip",
				[&](SpriteClip& clip) { clip.Frames.insert(clip.Frames.end(), frames.begin(), frames.end()); });
	}
	else if (io.KeyCtrl)
	{
		if (open)
			ChangeOpen(
				workspace, texture, "Add a frame to a clip", [&](SpriteClip& clip) { clip.Frames.push_back(frame); });
		else
			Make(workspace, texture, {frame});
	}
	else
	{
		// Where it is played.
		if (!open || !IsIn(open->Frames, frame))
			for (const SpriteClip& clip : clips)
				if (IsIn(clip.Frames, frame))
				{
					Take(clip.Name);
					open = &clip;
					break;
				}
		m_Chosen.clear();
		if (open)
			for (size_t i = 0; i < open->Frames.size(); i++)
				if (open->Frames[i] == frame)
					m_Chosen.push_back(static_cast<int>(i));
		m_LastFrame = frame;
	}
}

void ClipMaker::ChooseOver(Workspace& workspace, AssetId texture, const SheetView& view)
{
	Follow(workspace, texture);
	const ImGuiIO& io = ImGui::GetIO();
	const SheetShape& shape = view.Shape();
	if (view.IsPressed() && workspace.IsEditing())
	{
		m_Drag = (io.KeyShift || io.KeyCtrl) && !m_Open.empty() ? Drag::More : Drag::New;
		m_From = view.ToPixels(io.MousePos);
	}
	else if (m_Drag == Drag::New || m_Drag == Drag::More)
	{
		workspace.StayAwake();
		if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
			EndDrag();
		else
		{
			if (!m_Going.empty() || ImGui::IsMouseDragging(ImGuiMouseButton_Left, Pixels(4)))
				m_Going = FramesTouched(shape.Sheet, shape.Picture, m_From, view.ToPixels(io.MousePos));
			if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
			{
				const Drag drag = std::exchange(m_Drag, Drag::None);
				std::vector<int> frames = std::exchange(m_Going, {});
				if (frames.size() <= 1) // Hardly a clip: the hand was not quite still.
				{
					if (const std::optional<int> frame = view.FrameAt(m_From))
						ClickOn(workspace, texture, *frame);
				}
				else
				{
					m_LastFrame.reset();
					if (drag == Drag::New)
						Make(workspace, texture, std::move(frames));
					else
						ChangeOpen(workspace, texture, "Add frames to a clip", [&](SpriteClip& clip)
							{ clip.Frames.insert(clip.Frames.end(), frames.begin(), frames.end()); });
				}
			}
		}
	}
	MarkFrames(view);
}

void ClipMaker::MarkFrames(const SheetView& view) const
{
	const SheetShape& shape = view.Shape();
	ImDrawList* list = ImGui::GetWindowDrawList();
	const auto placeOf = [&](int number) -> std::optional<ImRect>
	{
		const std::optional<SpriteFrame> frame = shape.Sheet.FrameAt(number, shape.Picture);
		return frame ? std::optional(ImRect(view.ToScreen(frame->At), view.ToScreen(frame->At + frame->Size)))
					 : std::nullopt;
	};
	const SpriteClip* open = m_Going.empty() ? FindClip(shape.Sheet.Clips, m_Open) : nullptr;
	const std::vector<int>& marked = open ? open->Frames : m_Going;
	for (size_t i = 0; i < marked.size(); i++)
	{
		if (std::find(marked.begin(), marked.begin() + static_cast<ptrdiff_t>(i), marked[i]) !=
			marked.begin() + static_cast<ptrdiff_t>(i))
			continue; // It is there several times.
		const std::optional<ImRect> at = placeOf(marked[i]);
		if (!at)
			continue;
		list->AddRectFilled(at->Min, at->Max, Fade(s_Colors.Accent, 0.22f));
		list->AddRect(at->Min, at->Max, s_Colors.AccentHot, 0, Pixels(1));
		// When it is shown.
		const std::string number = std::to_string(i + 1);
		const float width = TextWidth(number) + Pixels(6), height = Pixels(16);
		if (at->GetWidth() < width + Pixels(4) || at->GetHeight() < height + Pixels(4))
			continue;
		list->AddRectFilled(at->Min, {at->Min.x + width, at->Min.y + height}, s_Colors.Glass);
		TextIn(
			list, {at->Min.x + Pixels(3), at->Min.y}, {at->Min.x + width, at->Min.y + height}, number, s_Colors.Bright);
	}
	if (!m_Going.empty())
		LabelAtPointer(list, m_Going.size() == 1 ? "1 frame" : std::format("{} frames", m_Going.size()));
	else if (view.IsUnderMouse())
		if (const std::optional<int> under = view.FrameAt(view.ToPixels(ImGui::GetIO().MousePos)))
			if (const std::optional<ImRect> at = placeOf(*under))
				list->AddRect(at->Min, at->Max, Fade(s_Colors.Bright, 0.8f), 0, Pixels(1.5f));
}

// --- below the picture ---

std::vector<ImVec4> ClipMaker::PlaceNames(const std::vector<SpriteClip>& clips, float width) const
{
	std::vector<ImVec4> places; // From the left and the top, then width and height.
	ImVec2 next(0, 0);
	for (const SpriteClip& clip : clips)
	{
		const float wide = std::min(ButtonWidth(Icon::Film, clip.Name), width);
		if (next.x > 0 && next.x + wide > width)
			next = {0, next.y + FieldHeight() + Pixels(Gap)};
		places.push_back({next.x, next.y, wide, FieldHeight()});
		next.x += wide + Pixels(Gap);
	}
	return places;
}

float ClipMaker::HeightOf(Workspace& workspace, AssetId texture, float width) const
{
	const std::vector<SpriteClip> clips = ClipsOf(workspace, texture);
	if (clips.empty())
		return 0;
	const ImVec4 last = PlaceNames(clips, width).back();
	return last.y + last.w + Pixels(3 * Gap + PreviewSize + RowSize + BarRoom);
}

void ClipMaker::DrawNames(const std::vector<SpriteClip>& clips, float width)
{
	const ImVec2 at = ImGui::GetCursorScreenPos();
	const std::vector<ImVec4> places = PlaceNames(clips, width);
	for (size_t i = 0; i < clips.size(); i++)
	{
		ImGui::SetCursorScreenPos({at.x + places[i].x, at.y + places[i].y});
		if (Button(clips[i].Name.c_str(), Icon::Film,
				{.IsOn = clips[i].Name == m_Open, .IsFlat = false, .Width = places[i].z}))
			Take(clips[i].Name);
	}
	ImGui::SetCursorScreenPos({at.x, at.y + places.back().y + places.back().w + Pixels(Gap)});
}

// All frames with their pivots at the same point, as in a game.
void ClipMaker::DrawPreview(Workspace& workspace, AssetId texture, const SpriteClip& clip, ImVec2 at, float size)
{
	const SheetShape& shape = workspace.Edited.Shapes().SheetOf(texture);
	const float whole = clip.Seconds() + (clip.Loops ? 0.0f : HoldSeconds);
	ImGui::SetCursorScreenPos(at);
	if (ImGui::InvisibleButton("preview", {size, size}))
		m_IsPaused = !m_IsPaused;
	NameItem(ImGui::GetItemID(), "preview");
	const bool isHovered = ImGui::IsItemHovered();
	Hint(m_IsPaused ? "Play" : "Pause");
	if (!m_IsPaused)
	{
		m_Seconds = std::fmod(m_Seconds + double(ImGui::GetIO().DeltaTime), double(whole));
		workspace.StayAwake();
	}
	ImDrawList* list = ImGui::GetWindowDrawList();
	const ImVec2 high(at.x + size, at.y + size);
	list->AddRectFilled(at, high, s_CanvasGround, Pixels(3));
	vec2 low(std::numeric_limits<float>::max()), top(std::numeric_limits<float>::lowest());
	const auto cornerOf = [](const SpriteFrame& frame)
	{ return vec2(-frame.Pivot.x, frame.Pivot.y - 1) * frame.Size; }; // From the pivot, downwards.
	for (const int number : clip.Frames)
		if (const std::optional<SpriteFrame> frame = shape.Sheet.FrameAt(number, shape.Picture))
		{
			low = glm::min(low, cornerOf(*frame));
			top = glm::max(top, cornerOf(*frame) + frame->Size);
		}
	const std::optional<SpriteFrame> now =
		shape.Sheet.FrameAt(clip.FrameAt(static_cast<float>(m_Seconds)), shape.Picture);
	const ImTextureID picture = workspace.Sheets().Find(texture, false);
	if (now && picture != ImTextureID_Invalid)
	{
		const vec2 around = glm::max(top - low, vec2(1));
		const float room = size - Pixels(8), scale = WholeScale(std::min(room / around.x, room / around.y));
		const vec2 corner =
			vec2(at.x + size / 2, at.y + size / 2) - (low + around / 2.0f) * scale + cornerOf(*now) * scale;
		DrawFrame(list, picture, shape, *now, {std::round(corner.x), std::round(corner.y)}, scale);
	}
	if (m_IsPaused || isHovered)
		DrawIcon(list, m_IsPaused ? Icon::Play : Icon::Pause, {high.x - Pixels(22), high.y - Pixels(22)}, Pixels(18),
			s_Colors.Bright);
}

void ClipMaker::DrawSettings(Workspace& workspace, AssetId texture, const SpriteClip& clip, ImVec2 at, float width)
{
	const float square = Pixels(28), gap = Pixels(Gap), line = FieldHeight() + gap;
	const std::vector<SpriteClip> clips = ClipsOf(workspace, texture);
	ImGui::SetCursorScreenPos(at);
	std::string name = clip.Name;
	if (TextField("##clip name", name, width - square - gap).IsDone && name != clip.Name && !name.empty())
	{
		if (FindClip(clips, name))
			workspace.Say(std::format("There is already a clip named \"{}\"", name), LogLevel::Warning);
		else
		{
			std::vector<SpriteClip> renamed = clips;
			for (SpriteClip& one : renamed)
			{
				if (one.Name == clip.Name)
					one.Name = name;
				if (one.Next == clip.Name)
					one.Next = name;
			}
			Write(workspace, texture, renamed, "Rename a clip");
			m_Open = name;
		}
	}
	ImGui::SetCursorScreenPos({at.x + width - square, at.y});
	if (Button("##remove clip", Icon::Trash, {.Width = square}, "Remove the clip"))
	{
		std::vector<SpriteClip> left = clips;
		RemoveClip(left, clip.Name);
		Write(workspace, texture, left, "Remove a clip");
	}

	ImGui::SetCursorScreenPos({at.x, at.y + line});
	double rate = m_Rate.value_or(double(clip.Rate));
	const Edit edit = NumberField("##clip rate", rate,
		{.Low = 1, .High = 60, .Typed = std::pair(0.1, 1000.0), .Step = 0.1, .HasBar = false, .Unit = "fps"},
		width - 2 * (square + gap));
	Hint("Frames per second");
	m_Rate = edit && !edit.IsDone && !edit.IsTakenBack ? std::optional(rate) : edit ? std::nullopt : m_Rate;
	if (edit.IsDone && float(rate) != clip.Rate)
		ChangeOpen(
			workspace, texture, "Speed of a clip", [&](SpriteClip& one) { one.Rate = static_cast<float>(rate); });
	ImGui::SetCursorScreenPos({at.x + width - 2 * square - gap, at.y + line});
	if (Button("##clip loops", Icon::Loop, {.IsOn = clip.Loops, .Width = square}, "Loop"))
		ChangeOpen(workspace, texture, "Loop a clip", [](SpriteClip& one) { one.Loops = !one.Loops; });
	ImGui::SetCursorScreenPos({at.x + width - square, at.y + line});
	if (Button("##clip moves tiles", Icon::Tiles, {.IsOn = clip.MovesTiles, .Width = square},
			"Animate Tile Maps\nWherever a tile is the first frame of the clip, such as water or torches"))
		ChangeOpen(workspace, texture, "Clip on tile maps", [](SpriteClip& one) { one.MovesTiles = !one.MovesTiles; });

	ImGui::SetCursorScreenPos({at.x, at.y + 2 * line});
	const bool isChosen = !m_Chosen.empty();
	if (Button("##double frames", Icon::Duplicate, {.IsEnabled = isChosen, .Width = square}, "Duplicate the frames",
			"Ctrl+D"))
		Double(workspace, texture);
	ImGui::SetCursorScreenPos({at.x + square + gap, at.y + 2 * line});
	if (Button("##remove frames", Icon::Eraser, {.IsEnabled = isChosen, .Width = square}, "Remove the frames", "Del"))
		RemoveChosen(workspace, texture);
	ImGui::SetCursorScreenPos({at.x + 2 * (square + gap), at.y + 2 * line});
	const auto event =
		std::ranges::find_if(clip.Events, [&](const SpriteClipEvent& one) { return IsIn(m_Chosen, one.At); });
	if (Button("##frame event", Icon::Event,
			{.IsOn = event != clip.Events.end(), .IsEnabled = isChosen, .Width = square},
			"Event\nSent to scripts as OnEvent when the frame is shown"))
	{
		m_EventName = m_EventWas = event != clip.Events.end() ? event->Name : "";
		m_AsksForEvent = true;
		ImGui::OpenPopup("frame event");
	}
	DrawEventBox(workspace, texture, {at.x + 2 * (square + gap), at.y + 2 * line + FieldHeight() + Pixels(2)});
	if (clip.Loops)
		return;
	std::vector<std::string> next{"Then stop"}, names{""};
	for (const SpriteClip& one : clips)
		if (one.Name != clip.Name)
		{
			next.push_back("Then " + one.Name);
			names.push_back(one.Name);
		}
	int index = static_cast<int>(std::ranges::find(names, clip.Next) - names.begin());
	index = static_cast<size_t>(index) < names.size() ? index : 0;
	ImGui::SetCursorScreenPos({at.x + 3 * (square + gap), at.y + 2 * line});
	if (ChoiceField("##clip next", index, next, width - 3 * (square + gap)))
		ChangeOpen(workspace, texture, "What follows a clip",
			[&](SpriteClip& one) { one.Next = names[static_cast<size_t>(index)]; });
}

void ClipMaker::DrawRow(Workspace& workspace, AssetId texture, const SpriteClip& clip, float width)
{
	const SheetShape& shape = workspace.Edited.Shapes().SheetOf(texture);
	const float size = Pixels(RowSize);
	const ImGuiIO& io = ImGui::GetIO();
	ImGui::BeginChild("clip frames", {width, size + Pixels(BarRoom)}, 0,
		ImGuiWindowFlags_HorizontalScrollbar | ImGuiWindowFlags_NoNavInputs);
	const ImVec2 corner = ImGui::GetCursorScreenPos();
	ImDrawList* list = ImGui::GetWindowDrawList();
	const auto count = static_cast<int>(clip.Frames.size());

	// As it will be, while some are moved.
	SpriteClip shown = clip;
	std::vector<int> chosen = m_Chosen;
	if (m_Drag == Drag::Move)
	{
		workspace.StayAwake();
		const int under = std::clamp(static_cast<int>(std::floor((io.MousePos.x - corner.x) / size)), 0, count - 1);
		// The one that is held stays under the mouse: the others that are moved lie on both sides of it.
		if (m_Target || (ImGui::IsMouseDragging(ImGuiMouseButton_Left, Pixels(4)) && under != *m_LastPlace))
			m_Target = std::max(under - static_cast<int>(std::ranges::count_if(
											m_Chosen, [&](int place) { return place < *m_LastPlace; })),
				0);
		if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
			EndDrag();
		if (m_Target)
			chosen = MoveFrames(shown, m_Chosen, *m_Target);
	}
	const ImTextureID picture = workspace.Sheets().Find(texture, false);
	const int now = std::min(static_cast<int>(m_Seconds * m_Rate.value_or(double(clip.Rate))), count - 1);
	for (int i = 0; i < count; i++)
	{
		const ImVec2 low(corner.x + size * float(i), corner.y), high(low.x + size, low.y + size);
		ImGui::SetCursorScreenPos(low);
		ImGui::PushID(i);
		ImGui::InvisibleButton("frame", {size, size});
		ImGui::PopID();
		NameItem(ImGui::GetItemID(), std::format("frame {}", i).c_str());
		if (ImGui::IsItemActivated() && workspace.IsEditing())
		{
			if (io.KeyShift && m_LastPlace)
				for (int place = std::min(i, *m_LastPlace); place <= std::max(i, *m_LastPlace); place++)
				{
					if (!IsIn(m_Chosen, place))
						m_Chosen.push_back(place);
				}
			else if (io.KeyCtrl)
			{
				if (!std::erase(m_Chosen, i))
					m_Chosen.push_back(i);
			}
			else if (!IsIn(m_Chosen, i))
				m_Chosen = {i};
			m_LastPlace = i;
			m_Drag = IsIn(m_Chosen, i) ? Drag::Move : Drag::None;
			m_Target.reset();
			if (m_IsPaused) // It is looked at.
				m_Seconds = (double(i) + 0.5) / double(clip.Rate);
		}
		const bool isChosen = IsIn(chosen, i);
		list->AddRectFilled(low, {high.x - 1, high.y},
			isChosen                 ? s_Colors.Selected
			: ImGui::IsItemHovered() ? s_Colors.ButtonHot
									 : s_Colors.Well);
		if (const std::optional<SpriteFrame> frame =
				shape.Sheet.FrameAt(shown.Frames[static_cast<size_t>(i)], shape.Picture);
			frame && picture != ImTextureID_Invalid)
		{
			const float room = size - Pixels(6),
						scale = WholeScale(std::min(room / frame->Size.x, room / frame->Size.y));
			DrawFrame(list, picture, shape, *frame,
				{std::round(low.x + (size - frame->Size.x * scale) / 2),
					std::round(low.y + (size - frame->Size.y * scale) / 2)},
				scale);
		}
		std::string events;
		for (const SpriteClipEvent& event : shown.Events)
			if (event.At == i)
				events += (events.empty() ? "" : ", ") + event.Name;
		if (!events.empty())
		{
			DrawIcon(list, Icon::Event, {high.x - Pixels(16), low.y + Pixels(2)}, Pixels(14), s_Colors.Warning);
			if (ImGui::IsItemHovered())
				Hint(events);
		}
		if (i == now)
			list->AddRectFilled({low.x, high.y - Pixels(3)}, {high.x - 1, high.y}, s_Colors.AccentHot);
		if (isChosen)
			list->AddRect(low, {high.x - 1, high.y}, s_Colors.AccentHot, 0, Pixels(1));
	}
	ImGui::EndChild();
	if (m_Drag != Drag::Move || ImGui::IsMouseDown(ImGuiMouseButton_Left))
		return;
	m_Drag = Drag::None;
	if (!m_Target && !io.KeyShift && !io.KeyCtrl) // It was a click, on one of several perhaps.
		m_Chosen = {*m_LastPlace};
	if (std::exchange(m_Target, {}) && chosen != m_Chosen)
	{
		// The held one is as far from the first of them as it was.
		m_LastPlace = chosen.front() + static_cast<int>(std::ranges::count_if(
										   m_Chosen, [&](int place) { return place < *m_LastPlace; }));
		m_Chosen = chosen;
		ChangeOpen(workspace, texture, "Move frames of a clip", [&](SpriteClip& one) { one = shown; });
	}
}

void ClipMaker::UseKeys(Workspace& workspace, AssetId texture)
{
	if (m_Chosen.empty() || m_Drag != Drag::None || ImGui::GetIO().WantTextInput ||
		!ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows))
		return;
	if (ImGui::IsKeyPressed(ImGuiKey_Delete, false))
		RemoveChosen(workspace, texture);
	else if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_D))
		Double(workspace, texture);
}

void ClipMaker::Draw(Workspace& workspace, AssetId texture, float width)
{
	Follow(workspace, texture);
	ImGui::PushID("clips");
	if (const std::vector<SpriteClip> clips = ClipsOf(workspace, texture); !clips.empty())
	{
		DrawNames(clips, width);
		if (const SpriteClip* open = FindClip(clips, m_Open))
		{
			const ImVec2 at = ImGui::GetCursorScreenPos();
			const float size = Pixels(PreviewSize), gap = Pixels(2 * Gap);
			SpriteClip played = *open;
			played.Rate = static_cast<float>(m_Rate.value_or(double(open->Rate)));
			DrawPreview(workspace, texture, played, at, size);
			ImGui::BeginDisabled(!workspace.IsEditing());
			DrawSettings(workspace, texture, *open, {at.x + size + gap, at.y}, width - size - gap);
			ImGui::EndDisabled();
			ImGui::SetCursorScreenPos({at.x, at.y + size + Pixels(Gap)});
			// The settings may have changed it.
			const std::vector<SpriteClip> after = ClipsOf(workspace, texture);
			if (const SpriteClip* still = FindClip(after, m_Open))
				DrawRow(workspace, texture, *still, width);
		}
	}
	ImGui::PopID();
	if (workspace.IsEditing())
		UseKeys(workspace, texture);
}

} // namespace Engine::Editor::Ui
