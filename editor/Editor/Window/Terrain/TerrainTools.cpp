#include "Editor/Window/Terrain/TerrainTools.h"

#include "Editor/Commands/Names.h"
#include "Editor/Window/ItemBook.h"
#include "Editor/Window/Widgets.h"
#include "Engine/Physics/PhysicsWorld.h"

#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <utility>

namespace Engine::Editor::Ui
{

namespace
{

constexpr TerrainToolText s_Texts[s_TerrainToolCount] = {
	{"Raise", Icon::Raise, ImGuiKey_R, "Raises the terrain. Hold Shift to lower it", "Raise terrain"},
	{"Lower", Icon::Lower, ImGuiKey_L, "Lowers the terrain. Hold Shift to raise it", "Lower terrain"},
	{"Smooth", Icon::Smooth, ImGuiKey_S, "Smooths out bumps. Other tools do this while you hold Shift",
		"Smooth terrain"},
	{"Flatten", Icon::Flatten, ImGuiKey_T,
		"Levels the terrain to the height where the stroke starts. Ctrl+click picks a height", "Flatten terrain"},
	{"Noise", Icon::Noise, ImGuiKey_N, "Adds random bumps", "Add noise to terrain"},
	{"Ramp", Icon::Ramp, ImGuiKey_P, "Makes an even slope. Drag from one end to the other", "Add ramp to terrain"},
	{"Paint", Icon::Brush, ImGuiKey_B, "Paints a layer. Shift erases it, Ctrl+click picks one from the terrain",
		"Paint terrain"},
};

constexpr float NewWidth = 512, NewStep = 8; // Metres. Of the terrain that the first stroke makes.
constexpr float FarFromMiddle = 200;         // From here on it is made around the stroke.
constexpr float FarthestNew = 2'000;         // From the eye.
constexpr float Skin = 0.05f;                // Metres. Two surfaces nearer to each other than that flicker.
constexpr int MostAsked = 64;                // Things that are looked at for that.

constexpr float FirstDab = 1.0f / 60;            // Seconds. What a click does at once, whatever was before it.
constexpr float LongestDab = 0.1f;               // So that nothing jumps when the window was held up.
constexpr float MetresASecond = 6;               // Of a brush of 10 m at full strength.
constexpr float WaysASecond = 8;                 // Of e: how quickly the others come to their end.
constexpr int MostPoints = 512;                  // Of one dab.
constexpr double SizeIsShown = 1;                // Seconds, after it was changed.
constexpr float Hidden = 0.8f;                   // The share of the brush that is seen behind a hill.
constexpr ImU32 Rim = IM_COL32(12, 14, 17, 150); // Around its lines, for bright ground.

bool IsShown(const World& world, AssetId ground)
{
	return std::ranges::any_of(world.Outline(),
		[&](const World::OutlineEntry& entry)
		{
			const Terrain* terrain = world.TryGet<Terrain>(entry.At);
			return terrain && terrain->TerrainData == ground;
		});
}

vec4 ToLine(ImU32 color)
{
	const ImVec4 parts = ImGui::ColorConvertU32ToFloat4(color);
	return {parts.x, parts.y, parts.z, parts.w};
}

// Brings places onto the ground, along its own up, or onto the plane where there is none yet.
class Draped
{
public:
	Draped(const PlacedGround* ground, float lift)
		: m_Ground(ground),
		  m_Lift(lift)
	{
		if (!ground)
			return;
		const mat4& world = ground->WorldFromCells;
		Along = glm::normalize(vec3(world[0]));
		m_Up = glm::normalize(glm::cross(vec3(world[2]), Along));
		if (glm::dot(m_Up, vec3(world[1])) < 0) // It is mirrored.
			m_Up = -m_Up;
		Across = glm::cross(Along, m_Up);
		m_Cell = glm::length(vec3(world[0]));
	}

	// In the ground's own plane, where the brush is round.
	vec3 Along{1, 0, 0}, Across{0, 0, 1};

	std::optional<vec3> Onto(vec3 place) const // None: it is beside it.
	{
		if (!m_Ground)
			return place + m_Up * m_Lift;
		vec3 cell(m_Ground->CellsFromWorld * vec4(place, 1));
		const std::optional<float> height = m_Ground->Cells->HeightAt({cell.x, cell.z});
		if (!height)
			return {};
		cell.y = *height;
		return vec3(m_Ground->WorldFromCells * vec4(cell, 1)) + m_Up * m_Lift;
	}

	// As many pieces as it takes to follow the ground.
	int PiecesOf(float metres, int fewest) const
	{
		return static_cast<int>(std::clamp(metres / m_Cell, static_cast<float>(fewest), 256.0f));
	}

private:
	const PlacedGround* m_Ground;
	float m_Lift, m_Cell = 1;
	vec3 m_Up{0, 1, 0};
};

} // namespace

const TerrainToolText& TextOf(TerrainToolId tool)
{
	return s_Texts[static_cast<size_t>(tool)];
}

// --- what is worked on, and with what ---

bool TerrainTools::IsInUse() const
{
	return m_Workspace.ModeNow() == EditMode::Terrain && m_Workspace.IsEditing();
}

bool TerrainTools::CanBeUsed() const
{
	return !FindRules(m_Workspace.Edited.Scene()).Rules.IsFlat;
}

const char* TerrainTools::Help() const
{
	if (!IsInUse())
		return "";
	switch (m_Tool)
	{
	case TerrainToolId::Paint:
		return "Ctrl: pick layer     Shift: erase     [ ]: size";
	case TerrainToolId::Flatten:
		return "Ctrl: pick height     Shift: smooth     [ ]: size";
	case TerrainToolId::Raise:
		return "Shift: lower     [ ]: size";
	case TerrainToolId::Lower:
		return "Shift: raise     [ ]: size";
	case TerrainToolId::Smooth:
		return "[ ]: size";
	default:
		return "Shift: smooth     [ ]: size";
	}
}

void TerrainTools::ChooseLayer(int layer)
{
	m_Layer = layer;
	m_Tool = TerrainToolId::Paint;
}

std::vector<EntityId> TerrainTools::Terrains(bool isHidden) const
{
	const Session& session = m_Workspace.Edited;
	const World& world = session.Scene();
	std::vector<EntityId> found;
	for (const World::OutlineEntry& entry : world.Outline())
		if (world.Has<Terrain>(entry.At) && session.IsHidden(entry.At) == isHidden)
			found.push_back(world.IdOf(entry.At));
	return found;
}

EntityId TerrainTools::Painted() const
{
	const World& world = m_Workspace.Edited.Scene();
	const auto isTerrain = [&](EntityId id)
	{
		const Entity entity = id ? world.Find(id) : Entity::None;
		return entity != Entity::None && world.Has<Terrain>(entity);
	};
	if (const std::vector<EntityId> selected = m_Workspace.Selected(); !selected.empty() && isTerrain(selected.back()))
		return selected.back();
	if (isTerrain(m_Terrain))
		return m_Terrain;
	for (const bool isHidden : {false, true})
		if (const std::vector<EntityId> terrains = Terrains(isHidden); !terrains.empty())
			return terrains.front();
	return {};
}

std::optional<PlacedGround> TerrainTools::PlacedNow(EntityId terrain) const
{
	Session& session = m_Workspace.Edited;
	const World& world = session.Scene();
	const Entity entity = terrain ? world.Find(terrain) : Entity::None;
	const Terrain* component = entity != Entity::None ? world.TryGet<Terrain>(entity) : nullptr;
	if (!component)
		return {};
	return PlaceGround(*component, session.Assets(), WorldMatrix(world, entity, session.Animations()));
}

void TerrainTools::Update()
{
	if (m_Workspace.ModeNow() == EditMode::Terrain && !CanBeUsed()) // Another project was opened, or its rules changed.
		m_Workspace.Settings().Mode = EditMode::Selection;
	// The file that a stroke made belongs to the scene once that is saved with it, also if the stroke is undone then.
	if (m_Made && !m_Workspace.Edited.IsModified() && IsShown(m_Workspace.Edited.Scene(), m_Made->Id))
		m_Made.reset();
	if (IsInUse())
		return;
	if (std::exchange(m_Stroke, {}))
		m_Workspace.EndDrag();
	m_Pointed.reset();
}

void TerrainTools::Resize(float times)
{
	float& size = m_Workspace.Settings().Terrain.Size;
	size = std::clamp(size * times, TerrainSettings::SmallestSize, TerrainSettings::LargestSize);
	m_SizeChangedAt = ImGui::GetTime();
}

// --- the keys ---

bool TerrainTools::UseKeys()
{
	if (!IsInUse() || m_Workspace.InUse >= PanelId::Browser)
		return false;
	const auto isPressed = [](ImGuiKeyChord keys) { return ImGui::IsKeyChordPressed(keys); };
	const auto repeats = [](ImGuiKeyChord keys)
	{ return ImGui::IsKeyChordPressed(keys, ImGuiInputFlags_Repeat, ImGuiKeyOwner_Any); };
	for (size_t i = 0; i < s_TerrainToolCount; i++)
		if (isPressed(s_Texts[i].Key))
		{
			m_Tool = static_cast<TerrainToolId>(i);
			return true;
		}
	for (int i = 0; i < Ground::Layers; i++)
		if (isPressed(ImGuiKey_1 + i))
		{
			ChooseLayer(i);
			return true;
		}
	const bool isSmaller = repeats(ImGuiKey_LeftBracket);
	if (isSmaller || repeats(ImGuiKey_RightBracket))
	{
		Resize(isSmaller ? 1 / 1.25f : 1.25f);
		// To two digits, as somebody would type it.
		float& size = m_Workspace.Settings().Terrain.Size;
		const float unit = std::pow(10.0f, std::floor(std::log10(size)) - 1);
		size = std::max(TerrainSettings::SmallestSize, std::round(size / unit) * unit);
	}
	else if (isPressed(ImGuiKey_Escape))
		m_Workspace.Actions.Run(ActionId::SelectionMode);
	else if (isPressed(ImGuiKey_Delete))
	{
		// Not the whole terrain, which is what is selected, while one works on it. In the Outliner one has clicked it.
		const World& world = m_Workspace.Edited.Scene();
		const bool isTerrain = std::ranges::any_of(m_Workspace.Selected(),
			[&](EntityId id)
			{
				const Entity entity = world.Find(id);
				return entity != Entity::None && world.Has<Terrain>(entity);
			});
		return m_Workspace.InUse == PanelId::Viewport || m_Workspace.InUse == PanelId::Terrain ||
			   (m_Workspace.InUse != PanelId::Outliner && isTerrain);
	}
	else
		return false;
	return true;
}

// --- the mouse ---

TerrainToolId TerrainTools::ToolNow() const
{
	if (!ImGui::GetIO().KeyShift || m_Tool == TerrainToolId::Paint)
		return m_Tool;
	return m_Tool == TerrainToolId::Raise   ? TerrainToolId::Lower
		   : m_Tool == TerrainToolId::Lower ? TerrainToolId::Raise
											: TerrainToolId::Smooth;
}

bool TerrainTools::Erases() const
{
	return m_Tool == TerrainToolId::Paint && ImGui::GetIO().KeyShift;
}

bool TerrainTools::Picks() const
{
	return ImGui::GetIO().KeyCtrl && !m_HasTurnedWheel &&
		   (m_Tool == TerrainToolId::Paint || m_Tool == TerrainToolId::Flatten);
}

bool TerrainTools::TakesWheel() const
{
	return IsInUse() && ImGui::GetIO().KeyCtrl;
}

std::optional<TerrainTools::Target> TerrainTools::TargetAt(const Look& look, ImVec2 pointer) const
{
	const Ray ray = look.Seen.RayAt({pointer.x - look.Low.x, pointer.y - look.Low.y});
	if (m_Stroke)
	{
		const std::optional<GroundHit> hit = m_Stroke->Ground.CastRay(ray);
		return hit ? std::optional(Target{m_Stroke->Terrain, hit->Place}) : std::nullopt;
	}
	const std::vector<EntityId> selected = m_Workspace.Selected();
	std::optional<Target> nearest;
	float distance = std::numeric_limits<float>::infinity();
	bool isAny = false;
	for (const EntityId id : Terrains(false))
	{
		isAny = true; // Also one whose file cannot be read: another one on top of it would help nobody.
		const std::optional<PlacedGround> ground = PlacedNow(id);
		if (!ground)
			continue;
		const std::optional<GroundHit> hit = ground->CastRay(ray);
		const bool isSelected = !selected.empty() && id == selected.back();
		if (!hit || (hit->Distance >= distance && !isSelected))
			continue;
		nearest = Target{id, hit->Place};
		if (isSelected)
			return nearest;
		distance = hit->Distance;
	}
	if (isAny || !Terrains(true).empty())
		return nearest;
	const float down = -ray.From.y / ray.Direction.y;
	if (!std::isfinite(down) || down <= 0 || down > FarthestNew)
		return {};
	return Target{{}, ray.From + ray.Direction * down};
}

void TerrainTools::Use(const Look& look)
{
	const ImGuiIO& io = ImGui::GetIO();
	m_Pointed.reset();
	if (!IsInUse())
		return;
	m_HasTurnedWheel &= io.KeyCtrl;
	if (TakesWheel() && io.MouseWheel != 0 && (m_Stroke || look.IsOver))
	{
		m_HasTurnedWheel = true;
		Resize(std::pow(1.15f, io.MouseWheel));
	}
	if (m_Stroke || ((look.IsOver || look.Pressed) && look.IsFree))
		m_Pointed = TargetAt(look, look.Pressed.value_or(io.MousePos));
	if (m_Stroke)
		GoOn();
	else if (look.Pressed && look.IsFree)
		Begin();
}

// Whatever else is selected stays so, except another terrain.
void TerrainTools::WorkOn(EntityId terrain)
{
	m_Terrain = terrain;
	if (Painted() != terrain)
		m_Workspace.Select({terrain});
}

std::string TerrainTools::WhatIsMissing() const
{
	Session& session = m_Workspace.Edited;
	const World& world = session.Scene();
	std::string first;
	for (const EntityId id : Terrains(false))
	{
		if (PlacedNow(id))
			return {};
		if (!first.empty())
			continue;
		const Entity entity = world.Find(id);
		const Result<std::shared_ptr<const Ground>> ground =
			session.Assets().Kept<GroundBook>().Load(world.TryGet<Terrain>(entity)->TerrainData);
		first = std::format("\"{}\" cannot be edited: {}", world.NameOf(entity),
			ground ? "its scale is 0" : ground.GetError().Describe());
	}
	return first;
}

void TerrainTools::Begin()
{
	if (!m_Pointed)
	{
		const std::string missing = WhatIsMissing();
		if (!missing.empty())
			m_Workspace.Say(missing, LogLevel::Warning);
		else if (Terrains(false).empty())
			m_Workspace.Say(Terrains(true).empty()
								? "A new terrain needs a point on the ground plane. Point at the ground"
								: "The terrain is hidden, so it cannot be edited",
				LogLevel::Warning);
		return;
	}
	if (Picks())
	{
		Pick();
		return;
	}
	if (!m_Pointed->Terrain && Erases()) // From nothing, nothing can be taken away.
		return;
	m_Workspace.EndDrag();
	const TerrainToolId tool = ToolNow();
	const EntityId terrain = m_Pointed->Terrain ? m_Pointed->Terrain : Make(TextOf(tool).Step, m_Pointed->Place);
	std::optional<PlacedGround> ground = PlacedNow(terrain);
	if (!ground)
		return;
	WorkOn(terrain);
	const vec3 place = ground->PlaceAt(m_Pointed->Place).value_or(m_Pointed->Place);
	m_Stroke = Stroke{.Tool = tool,
		.Erases = Erases(),
		.IsLine = tool == TerrainToolId::Ramp || Chosen.IsLine,
		.Terrain = terrain,
		.Ground = std::move(*ground),
		.First = place,
		.Last = place};
	m_Pointed = Target{terrain, place};
	if (!m_Stroke->IsLine)
		Dab(place, FirstDab);
}

void TerrainTools::GoOn()
{
	m_Workspace.StayAwake();
	if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
	{
		TakeBack();
		return;
	}
	// Also in the picture in which the button is let go: the pointer may have come a long way since the last one.
	if (m_Pointed && m_Stroke->IsLine)
		m_Stroke->Last = m_Pointed->Place;
	else if (m_Pointed)
		Dab(m_Pointed->Place, std::min(ImGui::GetIO().DeltaTime, LongestDab));
	else if (!m_Stroke->IsLine)
		m_Stroke->Last.reset(); // It comes back somewhere else, and nothing is wanted in between.
	if (m_Stroke && !ImGui::IsMouseDown(ImGuiMouseButton_Left))
		Finish();
}

void TerrainTools::Finish()
{
	const Stroke& stroke = *m_Stroke;
	if (stroke.IsLine && stroke.Last)
	{
		const bool isPlace = glm::distance(stroke.First, *stroke.Last) < Skin;
		if (stroke.Tool != TerrainToolId::Ramp)
			// As if the brush had been everywhere for a second.
			Send(isPlace ? std::vector{stroke.First} : std::vector{stroke.First, *stroke.Last},
				AmountOf(stroke.Tool, 1), false);
		else if (!isPlace)
			Send({stroke.First, *stroke.Last}, 1, false);
	}
	m_Stroke.reset();
	m_Workspace.EndDrag();
}

void TerrainTools::TakeBack()
{
	const History& history = m_Workspace.Edited.GetHistory();
	// Nothing but what this stroke has done. The state of the history says nothing about that: a ground is no part of
	// the scene.
	if (history.CanUndo() && history.Steps()[history.Position() - 1].MergeKey == m_Workspace.DragKey())
		m_Workspace.Run("Edit.Undo");
	m_Stroke.reset();
	m_Workspace.EndDrag();
}

void TerrainTools::Pick()
{
	const std::optional<PlacedGround> ground = PlacedNow(m_Pointed->Terrain);
	if (!ground)
		return;
	WorkOn(m_Pointed->Terrain);
	if (m_Tool == TerrainToolId::Flatten)
	{
		Chosen.KeepsHeight = true;
		Chosen.Height = std::round(m_Pointed->Place.y * 100) / 100;
	}
	else if (const std::optional<LayerShares> shares = ground->SharesAt(m_Pointed->Place))
		m_Layer = StrongestLayer(*shares);
}

float TerrainTools::AmountOf(TerrainToolId tool, float seconds) const
{
	const TerrainSettings& settings = m_Workspace.Settings().Terrain;
	if (tool == TerrainToolId::Paint)
		return 1 - std::exp(-WaysASecond * settings.PaintStrength * seconds);
	if (tool == TerrainToolId::Smooth || tool == TerrainToolId::Flatten)
		return 1 - std::exp(-WaysASecond * settings.Strength * seconds);
	// A large brush makes a large hill as quickly as a small one makes a small one.
	return MetresASecond * settings.Strength * settings.Size / 10 * seconds;
}

void TerrainTools::Dab(vec3 to, float seconds)
{
	Stroke& stroke = *m_Stroke;
	const vec3 from = stroke.Last.value_or(to);
	const float step = m_Workspace.Settings().Terrain.Size / 3;
	const int count =
		static_cast<int>(std::clamp(std::ceil(glm::distance(from, to) / step), 1.0f, static_cast<float>(MostPoints)));
	std::vector<vec3> points;
	for (int i = 1; i <= count; i++)
		points.push_back(glm::mix(from, to, static_cast<float>(i) / static_cast<float>(count)));
	stroke.Last = to;
	if (!Send(points, AmountOf(stroke.Tool, seconds), true))
	{
		m_Stroke.reset(); // Else it would be said again in every picture.
		m_Workspace.EndDrag();
	}
}

bool TerrainTools::Send(const std::vector<vec3>& points, float amount, bool isSpray)
{
	const TerrainSettings& settings = m_Workspace.Settings().Terrain;
	const TerrainToolId tool = m_Stroke->Tool;
	Json arguments = Json::MakeObject({{"Entity", m_Stroke->Terrain.ToText()}, {"Points", ToJson(points)},
		{"Radius", settings.Size}, {"Falloff", settings.Falloff}, {"Amount", amount}, {"IsSpray", isSpray}});
	if (tool == TerrainToolId::Paint)
	{
		arguments.Set("Layer", m_Layer + 1);
		arguments.Set("Erases", m_Stroke->Erases);
		arguments.Set("SlopeFrom", std::min(Chosen.SlopeFrom, Chosen.SlopeTo));
		arguments.Set("SlopeTo", std::max(Chosen.SlopeFrom, Chosen.SlopeTo));
		m_Seed = m_Seed % 1'000'000 + 1;
		arguments.Set("Seed", m_Seed);
	}
	else
		arguments.Set("Tool", TextOf(tool).Name);
	if (tool == TerrainToolId::Flatten)
		arguments.Set("Height", Chosen.KeepsHeight ? Chosen.Height : m_Stroke->First.y);
	if (tool == TerrainToolId::Noise)
		arguments.Set("Scale", settings.NoiseScale);
	if (tool == TerrainToolId::Smooth)
		arguments.Set("Scale", settings.SmoothScale);
	return m_Workspace
		.Run(tool == TerrainToolId::Paint ? "Terrain.Paint" : "Terrain.Sculpt", arguments,
			{.MergeKey = m_Workspace.DragKey(), .Label = TextOf(tool).Step})
		.has_value();
}

// --- the first one ---

bool TerrainTools::IsCovered(vec3 place, vec3 middle) const
{
	Session& session = m_Workspace.Edited;
	RenderScene scene;
	session.GatherShown(scene);
	const auto isAt = [&](float x, float z)
	{
		const std::optional<SurfaceHit> hit = session.Shapes().Hit(scene, {vec3(x, Skin, z), vec3(0, -1, 0)});
		return hit && hit->Distance <= 2 * Skin;
	};
	if (isAt(place.x, place.z))
		return true;
	int left = MostAsked;
	for (const RenderThing& thing : scene.Things)
	{
		const Bounds box = session.Shapes().BoundsOf(scene, thing);
		const vec3 at = box.Center();
		if (box.IsEmpty() || box.Min.y > Skin || box.Max.y < -Skin ||
			std::max(box.Min.x - middle.x, middle.x - box.Max.x) > NewWidth / 2 ||
			std::max(box.Min.z - middle.z, middle.z - box.Max.z) > NewWidth / 2)
			continue;
		if (box.Max.y <= Skin || isAt(at.x, at.z)) // The top of a floor, or the floor of a room.
			return true;
		if (--left == 0)
			break;
	}
	return false;
}

// A file that a stroke made stays when the stroke is undone. The next one takes it, or there would be another file each
// time somebody tries out how it is.
AssetId TerrainTools::GroundToUseAgain() const
{
	Session& session = m_Workspace.Edited;
	if (!m_Made || m_Made->Scene != session.GetHistory().StateAt(0)) // Another scene may have been saved with it.
		return {};
	if (IsShown(session.Scene(), m_Made->Id))
		return {};
	const std::shared_ptr<const Ground> now =
		session.Assets().Find(m_Made->Id) ? session.Assets().Kept<GroundBook>().Find(m_Made->Id) : nullptr;
	return now && *now == *m_Made->AsMade ? m_Made->Id : AssetId();
}

// The nearest place where land of this size does not lie in, over or under land that is there already, and as high as
// that.
vec3 TerrainTools::BesideOthers(vec3 middle, vec2 size) const
{
	struct Land
	{
		vec2 Low, High;
		float Height;
	};
	std::vector<Land> others;
	const World& world = m_Workspace.Edited.Scene();
	for (const bool isHidden : {false, true})
		for (const EntityId id : Terrains(isHidden))
			if (const std::optional<PlacedGround> ground = PlacedNow(id); ground && others.size() < MostAsked)
			{
				const Bounds box = ground->Box();
				others.push_back({{box.Min.x, box.Min.z}, {box.Max.x, box.Max.z},
					WorldMatrix(world, world.Find(id), m_Workspace.Edited.Animations())[3].y});
			}
	const auto isIn = [&](const Land& land, vec2 at)
	{
		return glm::all(glm::lessThan(at - size / 2.0f + Skin, land.High)) &&
			   glm::all(glm::greaterThan(at + size / 2.0f - Skin, land.Low));
	};
	const vec2 wanted(middle.x, middle.z);
	const auto under = std::ranges::find_if(others, [&](const Land& land) { return isIn(land, wanted); });
	if (under == others.end())
		return middle;
	std::array<std::vector<float>, 2> along{std::vector{wanted.x}, std::vector{wanted.y}};
	for (const Land& land : others)
		for (int axis = 0; axis < 2; axis++)
		{
			along[size_t(axis)].push_back(land.Low[axis] - size[axis] / 2);
			along[size_t(axis)].push_back(land.High[axis] + size[axis] / 2);
		}
	vec2 best = wanted;
	float nearest = std::numeric_limits<float>::infinity();
	for (const float x : along[0])
		for (const float z : along[1])
			if (const float far = glm::distance(vec2(x, z), wanted);
				far < nearest && std::ranges::none_of(others, [&](const Land& land) { return isIn(land, {x, z}); }))
			{
				nearest = far;
				best = {x, z};
			}
	return {best.x, under->Height, best.y};
}

EntityId TerrainTools::Make(const char* label, vec3 place, AssetId ground)
{
	Session& session = m_Workspace.Edited;
	vec3 middle = vec3(std::round(place.x / NewStep), 0, std::round(place.z / NewStep)) * NewStep;
	middle.y = place.y;
	const bool isFirst = Terrains(false).empty() && Terrains(true).empty();
	if (!isFirst)
	{
		const std::shared_ptr<const Ground> given = ground ? session.Assets().Kept<GroundBook>().Find(ground) : nullptr;
		middle = BesideOthers(middle, given ? vec2(given->Cells()) : vec2(NewWidth));
	}
	else if (!ground)
	{
		// Around the middle of the world as long as one works there, which is where one looks for it.
		if (glm::length(vec2(place.x, place.z)) < FarFromMiddle)
			middle = vec3(0);
		middle.y = IsCovered(place, middle) ? -0.1f : 0.0f; // An old one lies as high as it was made.
	}
	const AssetEntry* given = session.Assets().Find(ground);
	Json arguments = Json::MakeObject({{"Name", FreeName(session.Scene(), given ? given->Name : "Terrain")},
		{"Position", ToJson(middle)}, {"Parent", ToJson(m_Workspace.PlaceOfNew({}).Parent)}});
	if (const AssetId used = ground ? ground : GroundToUseAgain())
		arguments.Set("TerrainData", ToJson(used));
	else
	{
		arguments.Set("Width", int(NewWidth));
		arguments.Set("Depth", int(NewWidth));
	}
	const std::optional<Json> answer =
		m_Workspace.Run("Terrain.Create", arguments, {.MergeKey = m_Workspace.DragKey(), .Label = label});
	const std::optional<EntityId> id = answer ? EntityId::Parse(answer->Find("Entity")->AsString()) : std::nullopt;
	if (!id)
		return {};
	m_Terrain = *id;
	m_Workspace.Select({*id});
	if (const std::optional<PlacedGround> made = PlacedNow(*id); made && !ground)
		m_Made = MadeGround{session.Scene().TryGet<Terrain>(session.Scene().Find(*id))->TerrainData, made->Cells,
			session.GetHistory().StateAt(0)};
	return *id;
}

EntityId TerrainTools::PaintedOrNew(const char* label)
{
	const EntityId terrain = Painted();
	return terrain ? terrain : Make(label, vec3(0));
}

void TerrainTools::SetMaterial(int layer, AssetId material)
{
	constexpr const char* label = "Material of the terrain";
	m_Workspace.EndDrag();
	if (const EntityId terrain = PaintedOrNew(label))
		m_Workspace.Run("Component.Set",
			Json::MakeObject({{"Entities", Json::MakeArray({terrain.ToText()})}, {"Component", "Terrain"},
				{"Values", Json::MakeObject({{std::format("Layer{}.Material", layer + 1), ToJson(material)}})}}),
			{.MergeKey = m_Workspace.DragKey(), .Label = label});
	m_Workspace.EndDrag();
}

// --- what is seen of the brush ---

std::vector<RenderLine> TerrainTools::Lines(const ViewPicture& seen) const
{
	std::vector<RenderLine> lines;
	const bool isLine = m_Stroke && m_Stroke->IsLine && m_Stroke->Last;
	if (!IsInUse() || (!m_Pointed && !isLine))
		return lines;
	const TerrainSettings& settings = m_Workspace.Settings().Terrain;
	const vec3 middle = isLine ? *m_Stroke->Last : m_Pointed->Place;
	const std::optional<PlacedGround> ground = PlacedNow(m_Stroke ? m_Stroke->Terrain : m_Pointed->Terrain);
	const Draped draped(ground ? &*ground : nullptr, 2 * seen.MetresPerPoint(middle));
	const vec4 color = ToLine((m_Stroke ? m_Stroke->Erases : Erases()) ? s_Colors.Bad
							  : !m_Stroke && Picks()                   ? s_Colors.Warning
																	   : s_Colors.AccentHot);
	const auto ring = [&](vec3 around, float radius, float width, float opacity)
	{
		const int pieces = draped.PiecesOf(glm::two_pi<float>() * radius, 48);
		std::optional<vec3> last;
		for (int i = 0; i <= pieces; i++)
		{
			const float angle = glm::two_pi<float>() * static_cast<float>(i) / static_cast<float>(pieces);
			const std::optional<vec3> at =
				draped.Onto(around + (draped.Along * std::cos(angle) + draped.Across * std::sin(angle)) * radius);
			if (last && at)
				lines.push_back({*last, *at, vec4(vec3(color), opacity), width * ThemeScale(), Hidden});
			last = at;
		}
	};
	const auto brush = [&](vec3 around)
	{
		ring(around, settings.Size, 2, 1);
		if (const float inner = 1 - settings.Falloff; inner > 0.05f && inner < 0.95f)
			ring(around, settings.Size * inner, 1.4f, 0.6f);
	};
	brush(middle);
	if (isLine)
	{
		brush(m_Stroke->First);
		// A ramp goes straight through the air, the others along the ground.
		const int pieces =
			m_Stroke->Tool == TerrainToolId::Ramp ? 1 : draped.PiecesOf(glm::distance(m_Stroke->First, middle), 1);
		std::optional<vec3> last = draped.Onto(m_Stroke->First);
		for (int i = 1; i <= pieces; i++)
		{
			const std::optional<vec3> at =
				draped.Onto(glm::mix(m_Stroke->First, middle, static_cast<float>(i) / static_cast<float>(pieces)));
			if (last && at)
				lines.push_back({*last, *at, color, 2 * ThemeScale(), Hidden});
			last = at;
		}
	}
	std::vector<RenderLine> all = lines;
	for (RenderLine& line : all)
	{
		line.Color = ToLine(Fade(Rim, line.Color.a));
		line.Width += 2 * ThemeScale();
	}
	all.insert(all.end(), lines.begin(), lines.end());
	return all;
}

void TerrainTools::DrawOver(const Look& look) const
{
	if (!IsInUse() || !m_Pointed || !m_Workspace.Settings().Overlays.Handles)
		return;
	if (const std::optional<vec2> at = look.Seen.PointOf(m_Pointed->Place))
		NamePlace({look.Low.x + at->x, look.Low.y + at->y}, "terrain brush");
	const double left = m_SizeChangedAt + SizeIsShown - ImGui::GetTime();
	if (left <= 0)
		return;
	m_Workspace.DrawAgainIn(left);
	ImDrawList* list = ImGui::GetWindowDrawList();
	list->PushClipRect(look.Low, look.High, true);
	LabelAtPointer(list, std::format("{:.3g} m", m_Workspace.Settings().Terrain.Size));
	list->PopClipRect();
}

} // namespace Engine::Editor::Ui
