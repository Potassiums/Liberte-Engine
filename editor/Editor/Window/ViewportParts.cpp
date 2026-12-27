#include "Editor/Window/ViewportParts.h"

#include "Editor/Window/ItemBook.h"
#include "Editor/Window/PanelParts.h"
#include "Editor/Window/Widgets.h"
#include "Engine/Plugin/WorldPort.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <stdexcept>

namespace Engine::Editor::Ui
{

namespace
{

constexpr float s_MarkerSize = 26, s_MarkerReach = 0.62f * s_MarkerSize; // Points, as the icons of lamps have.
constexpr float s_HandleSize = 5.5f, s_HandleReach = 10;                 // From its middle.
constexpr float s_ClickReach = 5, s_DragReach = 3; // How far a hand moves that only wants to click.
constexpr size_t s_MostShapes = 500000;            // Lines and faces of one part. The header for plugins names it.
constexpr ImU32 s_Plate = IM_COL32(10, 10, 12, 120), s_Edge = IM_COL32(10, 10, 12, 200);

bool IsFinite(const vec3& value)
{
	return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

ImU32 InkOf(const vec3& color, float strength = 1)
{
	return ImGui::ColorConvertFloat4ToU32({color.r, color.g, color.b, strength});
}

// The other two axes of one. Along those of the world where that is possible, so that steps are counted along them.
std::array<vec3, 3> AxesFrom(vec3 first)
{
	first = glm::normalize(first);
	const vec3 size = glm::abs(first);
	const vec3 beside = size.x > size.y && size.x > size.z ? vec3(0, 1, 0) : vec3(1, 0, 0);
	const vec3 third = glm::normalize(glm::cross(first, beside));
	return {first, glm::cross(third, first), third};
}

} // namespace

// --- what a part is drawn with ---

class PartView final : public ViewportView
{
public:
	PartView(ViewportParts& parts, Workspace& workspace, const ViewPicture& seen, const PluginViewportPart& part)
		: m_Parts(parts),
		  m_Workspace(workspace),
		  m_Seen(seen),
		  m_Part(part),
		  // Given on as a view, which changes nothing.
		  m_World(const_cast<World&>(workspace.Edited.Shown())),
		  m_Eye{seen.Eye.Position, seen.Eye.Rotation, seen.Eye.Lens.Kind == Projection::Orthographic}
	{
		// Without a perspective the picture is drawn from as far back as everything reaches. What a part shows beside
		// its eye would then drive that further back each time.
		if (m_Eye.IsOrthographic)
			m_Eye.Position = workspace.Edited.View().Position;
	}
	// When it is done with drawing. Before that nothing of it counts.
	void Keep()
	{
		const auto give = [](auto& from, auto& to)
		{ to.insert(to.end(), std::make_move_iterator(from.begin()), std::make_move_iterator(from.end())); };
		give(m_Shown.Lines, m_Parts.m_Shown.Lines);
		give(m_Shown.Faces, m_Parts.m_Shown.Faces);
		give(m_Shown.Spots, m_Parts.m_Shown.Spots);
		give(m_Shown.Texts, m_Parts.m_Shown.Texts);
		give(m_Asked, m_Workspace.Asked);
	}

	EditorHost& Host() override { return m_Part.Host(); }
	const WorldView& Scene() const override { return m_World; }
	bool IsSelected(EntityId entity) const override { return m_Parts.m_Selected.contains(entity); }
	bool IsHidden(EntityId entity) const override
	{
		return m_Workspace.Edited.IsHidden(m_Workspace.Edited.Shown().Find(entity));
	}
	void Run(std::string_view command, const Json& arguments) override
	{
		m_Asked.push_back({m_Part.Id, std::string(command), arguments});
	}
	bool IsPlaying() const override { return m_Workspace.IsPlaying(); }
	void DrawAgainIn(double seconds) override { m_Workspace.DrawAgainIn(std::max(0.0, seconds)); }
	const ViewEye& Eye() const override { return m_Eye; }
	float MetresPerPoint(const vec3& at) const override { return m_Seen.MetresPerPoint(at) * ThemeScale(); }

	void Line(const vec3& from, const vec3& to, const ViewLine& look) override
	{
		CountShape();
		if (IsFinite(from) && IsFinite(to))
			m_Shown.Lines.push_back({.From = from,
				.To = to,
				.Color = look.Color,
				.Width = std::max(0.5f, look.Width) * ThemeScale(),
				.Behind = look.Behind});
	}
	void Face(const std::array<vec3, 4>& corners, const vec4& color, float behind) override
	{
		CountShape();
		if (std::ranges::all_of(corners, IsFinite))
			m_Shown.Faces.push_back({.Corners = corners, .Color = color, .Behind = behind});
	}
	void Text(const vec3& at, std::string_view text, const vec3& color) override
	{
		if (const std::optional<vec2> point = PointOf(at); point && !text.empty())
			m_Shown.Texts.push_back({*point, std::string(text), color});
	}

	bool Marker(std::string_view id, const vec3& at, const ViewMarker& look) override
	{
		ViewportParts::Spot spot{.Key = KeyOf(id),
			.Name = std::format("marker {}", id),
			.At = at,
			.Icon = look.Icon,
			.Color = look.Color,
			.Label = std::string(look.Label),
			.Note = std::string(look.Note),
			.Entity = look.Entity,
			.IsOn = look.IsOn || (look.Entity && IsSelected(look.Entity)),
			.IsEnabled = look.IsEnabled};
		const bool isClicked = spot.Key == m_Parts.m_Clicked;
		Add(std::move(spot));
		return isClicked;
	}
	ViewEdit Handle(std::string_view id, vec3& at, const ViewHandle& look) override
	{
		ViewportParts::Spot spot{.Key = KeyOf(id),
			.Name = std::format("handle {}", id),
			.IsHandle = true,
			.Color = look.Color,
			.Note = std::string(look.Note),
			.IsEnabled = look.IsEnabled,
			.Along = look.Along,
			.Across = look.Across};
		ViewEdit edit;
		if (std::optional<ViewportParts::Held>& held = m_Parts.m_Held; held && held->Key == spot.Key)
		{
			held->IsSeen = true;
			held->Part = m_Part.Id;
			if (held->HasPulled)
				at = held->Now;
			edit = {.IsChanged = held->IsNew,
				.IsDone = held->IsDone && held->HasPulled,
				.IsTakenBack = held->IsGivenUp && held->HasPulled};
		}
		spot.At = at;
		Add(std::move(spot));
		return edit;
	}

private:
	// All that is caught by its guard. Beyond this there may be no memory for it, and nobody would catch that.
	void CountShape()
	{
		if (++m_Shapes > s_MostShapes)
			throw std::length_error(std::format("{} has more than {} lines and faces", m_Part.Id, s_MostShapes));
	}
	// The same for the same thing in every picture, and never one for two of them.
	std::string KeyOf(std::string_view id)
	{
		const std::string key = std::format("{}/{}", m_Part.Id, id);
		const int count = ++m_Keys[key];
		return count == 1 ? key : std::format("{}#{}", key, count);
	}
	std::optional<vec2> PointOf(const vec3& at) const // None: it is not in the picture.
	{
		const std::optional<vec2> point = IsFinite(at) ? m_Seen.PointOf(at) : std::nullopt;
		const float edge = Pixels(s_MarkerSize);
		const bool isIn = point && point->x > -edge && point->y > -edge && point->x < m_Seen.Size.x + edge &&
						  point->y < m_Seen.Size.y + edge;
		return isIn ? point : std::nullopt;
	}
	void Add(ViewportParts::Spot spot)
	{
		if (const std::optional<vec2> point = PointOf(spot.At))
		{
			spot.Point = *point;
			m_Shown.Spots.push_back(std::move(spot));
		}
	}

	ViewportParts& m_Parts;
	Workspace& m_Workspace;
	const ViewPicture& m_Seen;
	const PluginViewportPart& m_Part;
	WorldPort m_World;
	ViewEye m_Eye;
	ViewportParts::Shown m_Shown;
	std::vector<Workspace::AskedCommand> m_Asked;
	std::map<std::string, int> m_Keys;
	size_t m_Shapes = 0;
};

// --- the mouse ---

float ViewportParts::ReachOf(const Spot& spot)
{
	return Pixels(spot.IsHandle ? s_HandleReach : s_MarkerReach);
}

// Handles before icons, because they are smaller. Of several the one that was drawn last, which lies on top.
const ViewportParts::Spot* ViewportParts::SpotAt(vec2 point, bool canDrag) const
{
	const Spot* found = nullptr;
	for (const Spot& spot : m_Shown.Spots)
		if (spot.IsEnabled && (canDrag || !spot.IsHandle) && glm::distance(spot.Point, point) <= ReachOf(spot) &&
			(!found || spot.IsHandle || !found->IsHandle))
			found = &spot;
	return found;
}

bool ViewportParts::IsAtHandle(const Look& look) const
{
	const ImVec2 mouse = ImGui::GetIO().MousePos;
	const Spot* spot =
		look.IsFree && look.CanDrag ? SpotAt({mouse.x - look.Low.x, mouse.y - look.Low.y}, true) : nullptr;
	return spot && spot->IsHandle;
}

bool ViewportParts::Use(Workspace& workspace, const Look& look)
{
	const ImGuiIO& io = ImGui::GetIO();
	m_Clicked.clear();
	if (m_Held)
	{
		if (!io.MouseDown[0] || !look.CanDrag)
		{
			m_Held->IsDone = true;
			m_Held->IsGivenUp = m_Held->Now == m_Held->Before; // Nothing was done then.
		}
		else if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
		{
			m_Held->IsNew = m_Held->HasPulled;
			m_Held->Now = m_Held->Before;
			m_Held->IsDone = m_Held->IsGivenUp = true;
		}
		else if (m_Held->Waits > 0)
			m_Held->Waits--;
		else
		{
			if (!m_Held->Drag)
				BeginDrag(workspace, look);
			if (m_Held)
				Pull(workspace, look);
		}
		workspace.StayAwake();
		return true;
	}
	const vec2 pointer(io.MousePos.x - look.Low.x, io.MousePos.y - look.Low.y);
	if (!m_Pressed.empty())
	{
		const bool isNear =
			std::hypot(io.MousePos.x - m_PressedAt.x, io.MousePos.y - m_PressedAt.y) <= Pixels(s_ClickReach);
		if (isNear && io.MouseDown[0])
			return true;
		const std::string pressed = std::exchange(m_Pressed, {});
		const auto spot = std::ranges::find(m_Shown.Spots, pressed, &Spot::Key);
		if (isNear && spot != m_Shown.Spots.end())
		{
			if (spot->Entity)
				workspace.SelectByClick(spot->Entity);
			else
				m_Clicked = pressed;
			workspace.StayAwake();
		}
		return true;
	}
	const bool isClicked = ImGui::IsMouseClicked(0);
	const Spot* spot = look.IsFree && (!io.MouseDown[0] || isClicked) ? SpotAt(pointer, look.CanDrag) : nullptr;
	const std::string before = std::exchange(m_Hot, spot ? spot->Key : std::string());
	m_HotFor = spot && before == m_Hot && !isClicked ? m_HotFor + io.DeltaTime : 0;
	if (!spot)
		return false;
	if (isClicked && !spot->IsHandle)
	{
		m_Pressed = spot->Key;
		m_PressedAt = io.MousePos;
	}
	else if (isClicked)
	{
		// The press also finishes what was typed elsewhere, but only later in this picture, and the handle is at its
		// new place in the next one. The drag begins there.
		m_Held = {.Key = spot->Key, .PressedAt = pointer, .Waits = io.WantTextInput ? 1 : 0};
		if (m_Held->Waits == 0)
			BeginDrag(workspace, look);
	}
	return true;
}

// From where the handle is now. If that cannot be, it is not held any more.
void ViewportParts::BeginDrag(Workspace& workspace, const Look& look)
{
	const auto spot = std::ranges::find(m_Shown.Spots, m_Held->Key, &Spot::Key);
	if (spot != m_Shown.Spots.end())
	{
		// As one pulls an arrow, a square between two of them or the middle of the engine's own handles.
		GizmoStand stand;
		stand.Tool = GizmoTool::Move;
		stand.Place.At = spot->At;
		GizmoPart part = GizmoPart::All;
		if (glm::length(spot->Along) > 0)
		{
			part = GizmoPart::X;
			stand.Place.Axes = AxesFrom(spot->Along);
		}
		else if (glm::length(spot->Across) > 0)
		{
			part = GizmoPart::YZ;
			stand.Place.Axes = AxesFrom(spot->Across);
		}
		m_Held->Drag =
			GizmoDrag::Begin(stand, part, look.Seen, m_Held->PressedAt, {{EntityId(), {.Position = spot->At}}});
		m_Held->Before = m_Held->Now = spot->At;
		m_Held->StepAfter = workspace.Edited.GetHistory().LastNumber();
	}
	if (!m_Held->Drag)
		m_Held.reset();
}

void ViewportParts::Pull(Workspace& workspace, const Look& look)
{
	const ImGuiIO& io = ImGui::GetIO();
	if (!m_Held->HasPulled && !ImGui::IsMouseDragging(0, Pixels(s_DragReach)))
		return;
	const vec2 pointer(io.MousePos.x - look.Low.x, io.MousePos.y - look.Low.y);
	if (!m_Held->Drag->Pull(look.Seen, {pointer, io.KeyCtrl, io.KeyShift}, workspace.Settings().Snapping))
		return;
	const vec3 now = m_Held->Drag->Things().front().Place.Position;
	m_Held->IsNew = now != m_Held->Now;
	if (!m_Held->IsNew)
		return;
	m_Held->Now = now;
	m_Held->HasPulled = true;
}

void ViewportParts::Forget()
{
	if (m_Held) // What it has led to is a step of its own.
		m_Held.reset();
	m_Hot.clear();
	m_Pressed.clear();
	m_Clicked.clear();
	m_Shown = {};
	m_Reach = {};
}

// --- the picture ---

void ViewportParts::Ask(Workspace& workspace, const Look& look)
{
	m_Shown = {};
	const std::vector<EntityId> selected = workspace.Selected();
	m_Selected = {selected.begin(), selected.end()};
	const std::vector<std::string>& hidden = workspace.Settings().Overlays.HiddenParts;
	for (const PluginViewportPart& part : workspace.Edited.ForWindow().ViewportParts())
	{
		State& state = m_States[part.Id];
		if (std::exchange(state.Number, part.Number) != part.Number)
			state.Problem.clear(); // Its plugin was loaded anew, maybe without the mistake.
		if (!state.Problem.empty() || std::ranges::find(hidden, part.Id) != hidden.end())
			continue;
		PartView view(*this, workspace, look.Seen, part);
		if (const Result<void> good = workspace.Edited.CallPlugin([&] { return part.Draw(view); }, true); good)
			view.Keep();
		else
		{
			// The guard has written it into the log.
			state.Problem = Sentence(good.GetError().Describe());
			workspace.LastRemark = {state.Problem, LogLevel::Error, ImGui::GetTime()};
			workspace.StayAwake();
		}
	}
	if (m_Held && m_Held->IsGivenUp && m_Held->HasPulled)
		workspace.GivenUp = {std::move(m_Held->Part), m_Held->StepAfter};
	if (m_Held && (m_Held->IsDone || !m_Held->IsSeen))
		m_Held.reset();
	else if (m_Held)
		m_Held->IsNew = m_Held->IsSeen = false;

	m_Reach = {};
	for (const RenderLine& line : m_Shown.Lines)
		m_Reach.Add(line.From), m_Reach.Add(line.To);
	for (const RenderFace& face : m_Shown.Faces)
		for (const vec3& corner : face.Corners)
			m_Reach.Add(corner);
}

void ViewportParts::AddTo(RenderOverlay& overlay) const
{
	overlay.Lines.insert(overlay.Lines.end(), m_Shown.Lines.begin(), m_Shown.Lines.end());
	overlay.Faces.insert(overlay.Faces.end(), m_Shown.Faces.begin(), m_Shown.Faces.end());
}

void ViewportParts::DrawSpot(ImDrawList* list, const Spot& spot, ImVec2 at) const
{
	const bool isHeld = m_Held && m_Held->Key == spot.Key, isHot = isHeld || (!m_Held && m_Hot == spot.Key);
	const float strength = spot.IsEnabled ? 1.0f : 0.4f;
	if (spot.IsHandle)
	{
		const float radius = Pixels(s_HandleSize + (isHot ? 1.5f : 0));
		list->AddCircleFilled(at, radius + Pixels(1.5f), Fade(s_Edge, strength));
		list->AddCircleFilled(at, radius, InkOf(isHot ? glm::mix(spot.Color, vec3(1), 0.35f) : spot.Color, strength));
		if (isHeld)
			list->AddCircle(at, radius + Pixels(3), s_Colors.AccentHot, 0, Pixels(1.5f));
		return;
	}
	const float size = Pixels(s_MarkerSize), radius = Pixels(s_MarkerReach);
	list->AddCircleFilled(at, radius, spot.IsOn ? Fade(s_Colors.Selected, 0.85f) : s_Plate);
	if (spot.IsOn || isHot)
		list->AddCircle(at, radius, spot.IsOn ? s_Colors.AccentHot : Fade(s_Colors.Bright, 0.6f), 0, Pixels(1.5f));
	DrawIcon(
		list, IconOf(spot.Icon), {at.x - size * 0.36f, at.y - size * 0.36f}, size * 0.72f, InkOf(spot.Color, strength));
}

namespace
{

void WriteOnPlate(ImDrawList* list, ImVec2 middle, const std::string& text, ImU32 color)
{
	const float wide = TextWidth(text) / 2 + Pixels(5), high = Pixels(9);
	const ImVec2 low(std::floor(middle.x - wide), middle.y - high), end(low.x + 2 * wide, middle.y + high);
	list->AddRectFilled(low, end, s_Plate, Pixels(5));
	TextIn(list, {low.x + Pixels(5), low.y}, {end.x + 1, end.y}, text, color);
	NamePlace(middle, text.c_str());
}

ImVec2 OnScreen(const ViewportParts::Look& look, vec2 point)
{
	return {std::floor(look.Low.x + point.x), std::floor(look.Low.y + point.y)};
}

} // namespace

void ViewportParts::DrawSpots(ImDrawList* list, const Look& look, bool areHandles) const
{
	for (const Spot& spot : m_Shown.Spots)
	{
		if (spot.IsHandle != areHandles)
			continue;
		Spot shown = spot;
		shown.IsEnabled &= !areHandles || look.CanDrag;
		const ImVec2 at = OnScreen(look, spot.Point);
		DrawSpot(list, shown, at);
		NamePlace(at, spot.Name.c_str());
		if (!spot.Label.empty())
			WriteOnPlate(list, {at.x, at.y + Pixels(s_MarkerReach + 12)}, spot.Label,
				spot.IsOn ? s_Colors.Bright : s_Colors.Text);
	}
}

void ViewportParts::DrawOver(
	ImDrawList* list, const Look& look, const std::function<bool(ImVec2 at, float reach)>& isCovered)
{
	// Nor can they be clicked on then.
	std::erase_if(
		m_Shown.Spots, [&](const Spot& spot) { return isCovered({spot.Point.x, spot.Point.y}, ReachOf(spot)); });
	for (const Words& words : m_Shown.Texts)
		if (!isCovered({words.Point.x, words.Point.y}, Pixels(9)))
			WriteOnPlate(list, OnScreen(look, words.Point), words.Text, InkOf(words.Color));
	DrawSpots(list, look, false);
}

void ViewportParts::DrawHandles(Workspace& workspace, ImDrawList* list, const Look& look)
{
	DrawSpots(list, look, true);
	const auto hot = std::ranges::find(m_Shown.Spots, m_Hot, &Spot::Key);
	if (hot == m_Shown.Spots.end() || hot->Note.empty() || m_Held || !m_Pressed.empty())
		return;
	const float wait = ImGui::GetStyle().HoverDelayNormal - m_HotFor;
	if (wait <= 0)
		ShowHint(hot->Note);
	else
		workspace.DrawAgainIn(static_cast<double>(wait));
}

void ViewportParts::DrawMenuItems(Workspace& workspace)
{
	const std::vector<PluginViewportPart>& parts = workspace.Edited.ForWindow().ViewportParts();
	if (parts.empty())
		return;
	ImGui::Separator();
	MenuHeading("From Plugins");
	std::vector<std::string>& hidden = workspace.Settings().Overlays.HiddenParts;
	for (const PluginViewportPart& part : parts)
	{
		std::string& problem = m_States[part.Id].Problem;
		const bool isOn = std::ranges::find(hidden, part.Id) == hidden.end(), hasFailed = isOn && !problem.empty();
		if (MenuItem(std::format("{}###{}", part.Label, part.Id).c_str(), hasFailed ? Icon::Warning : IconOf(part.Icon),
				nullptr, isOn && !hasFailed))
		{
			std::erase(hidden, part.Id);
			if (isOn && !hasFailed)
				hidden.push_back(part.Id);
			problem.clear();
			workspace.StayAwake();
		}
		Hint(hasFailed ? problem + "\nClick to try it again" : part.Note);
	}
}

} // namespace Engine::Editor::Ui
