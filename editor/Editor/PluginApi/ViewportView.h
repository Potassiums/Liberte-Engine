#pragma once
// What a plugin shows in the viewport, over the scene: lines and faces in the world, icons and words that are always as
// large on the screen, and handles to be dragged. The part is asked anew for each picture, as a panel is, and keeps
// nothing but its own data. Nothing of it is in the scene, in Render.Screenshot or in a game.
#include "Editor/PluginApi/PanelView.h"
#include "Engine/Core/Id.h"
#include "Engine/PluginApi/WorldAccess.h"

#include <array>
#include <memory>

namespace Engine::Editor
{

struct ViewportPartText
{
	std::string_view Id;    // Letters and digits: "Swing". Everywhere else it is called "<plugin>/Swing".
	std::string_view Label; // In the viewport's menu "Overlays", where it can be switched off.
	std::string_view Note;  // For whoever hovers over it there.
	ViewIcon Icon = ViewIcon::Eye;
};

// Colours are those of the screen, from 0 to 1, as a colour picker shows them.
struct ViewLine
{
	vec4 Color{0.8f, 0.83f, 0.88f, 0.8f};
	float Width = 1.5f;   // Points, however far away it is.
	float Behind = 0.35f; // The share of it that is seen where something hides it.
};

struct ViewMarker
{
	ViewIcon Icon = ViewIcon::Target;
	vec3 Color{1.0f};
	std::string_view Label = {}; // Below it.
	std::string_view Note = {};  // What hovering over it tells.
	// What a click selects, as one on a lamp's icon does, with Ctrl and Shift as everywhere. Null: Marker tells of the
	// click, and what it does is up to the part.
	EntityId Entity = {};
	bool IsOn = false; // Drawn as if it were selected. Not needed with an Entity: then it follows what is selected.
	bool IsEnabled = true;
};

struct ViewHandle
{
	vec3 Color{1.0f};
	std::string_view Note = {};
	// With Along it moves only on the line through it in this direction. With Across it moves only in the plane through
	// it that is perpendicular to this direction. With neither it follows the pointer and keeps its distance from the
	// eye.
	vec3 Along{0.0f};
	vec3 Across{0.0f};
	bool IsEnabled = true;
};

struct ViewEye
{
	vec3 Position{0.0f};
	quat Rotation{1.0f, 0.0f, 0.0f, 0.0f}; // It looks along its -Z.
	bool IsOrthographic = false;
};

// Places are in the world, in metres. What can be used has an id, as in a PanelView.
class ViewportView
{
public:
	virtual ~ViewportView() = default;

	virtual EditorHost& Host() = 0;
	// The world that is seen: while a game is played that of the game, else the scene.
	virtual const WorldView& Scene() const = 0;
	virtual bool IsSelected(EntityId entity) const = 0;
	virtual bool IsHidden(EntityId entity) const = 0; // By its eye in the Outliner: then nothing should be drawn of it.
	// As PanelView::Run: the only way to change anything. All that a handle leads to while it is dragged is one step.
	virtual void Run(std::string_view command, const Json& arguments = Json::MakeObject()) = 0;
	virtual bool IsPlaying() const = 0; // The scene cannot be edited then, and no handle can be dragged.
	virtual void DrawAgainIn(double seconds) = 0;

	virtual const ViewEye& Eye() const = 0;
	// How many metres one point of the screen is there: for what is to be as large on the screen wherever it is.
	virtual float MetresPerPoint(const vec3& at) const = 0;

	// --- to see. All parts of the editor's plugins are asked for this in every picture, so what is out of sight should
	// be left out: a part with more than 500,000 lines and faces is stopped ---

	virtual void Line(const vec3& from, const vec3& to, const ViewLine& look = {}) = 0;
	// Seen from both sides. For a triangle give the third corner twice.
	virtual void Face(const std::array<vec3, 4>& corners, const vec4& color, float behind = 0.35f) = 0;
	virtual void Text(const vec3& at, std::string_view text, const vec3& color = vec3(1)) = 0; // In its middle.

	void Lines(std::span<const vec3> points, const ViewLine& look = {}, bool isClosed = false)
	{
		for (size_t i = 0; i + 1 < points.size(); i++)
			Line(points[i], points[i + 1], look);
		if (isClosed && points.size() > 2)
			Line(points.back(), points.front(), look);
	}
	void Circle(const vec3& middle, const vec3& normal, float radius, const ViewLine& look = {})
	{
		const float length = glm::length(normal);
		if (!(length > 0))
			return;
		const vec3 up = normal / length, beside = std::abs(up.y) < 0.9f ? vec3(0, 1, 0) : vec3(1, 0, 0),
				   x = glm::normalize(glm::cross(beside, up)), y = glm::cross(up, x);
		std::array<vec3, 48> points;
		for (size_t i = 0; i < points.size(); i++)
		{
			const float angle = 6.2831853f * static_cast<float>(i) / static_cast<float>(points.size());
			points[i] = middle + (x * std::cos(angle) + y * std::sin(angle)) * radius;
		}
		Lines(points, look, true);
	}
	void Sphere(const vec3& middle, float radius, const ViewLine& look = {}) // Three circles.
	{
		for (const vec3& axis : {vec3(1, 0, 0), vec3(0, 1, 0), vec3(0, 0, 1)})
			Circle(middle, axis, radius, look);
	}
	// Around the origin of `place`. `half` is half of its size along each axis.
	void Box(const mat4& place, const vec3& half, const ViewLine& look = {})
	{
		const auto corner = [&](int i)
		{ return vec3(place * vec4(half * vec3(i & 1 ? 1 : -1, i & 2 ? 1 : -1, i & 4 ? 1 : -1), 1)); };
		for (int i = 0; i < 8; i++)
			for (const int axis : {1, 2, 4})
				if (!(i & axis))
					Line(corner(i), corner(i | axis), look);
	}

	// --- to use ---

	// An icon on a dark plate. True: it was clicked, and has no Entity that the click selects.
	virtual bool Marker(std::string_view id, const vec3& at, const ViewMarker& look = {}) = 0;
	// A point that can be dragged. Changes `at` and tells of it like a field of a panel: write the new value with Run
	// when it has changed. Esc takes the whole drag back.
	virtual ViewEdit Handle(std::string_view id, vec3& at, const ViewHandle& look = {}) = 0;
};

// Draws one part. EditorRegistrar::AddViewportPart takes it.
class ViewportPart
{
public:
	virtual ~ViewportPart() = default;
	// In every picture of the viewport, unless it or all icons, handles and outlines are switched off under Overlays,
	// or the viewport shows what a game's camera sees. What it throws ends it until somebody tries it again.
	virtual void Draw(ViewportView& view) = 0;
};

} // namespace Engine::Editor
