#pragma once
// What a plugin's panel in the editor's window is made of. The window draws all of it with its own parts, so that such
// a panel looks and works like every other one. It is asked again in every picture what is there now, so a panel keeps
// nothing but its own data, and each part tells at once what the user did to it in this picture.
#include "Engine/Assets/Asset.h"
#include "Engine/Core/Id.h"
#include "Engine/Core/Image.h"
#include "Engine/Core/Json.h"
#include "Engine/Math/Math.h"
#include "Engine/Reflect/Type.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace Engine::Editor
{

class EditorHost;

// The icons there are, by the names the window has for them. New ones come last: a module knows them by their numbers.
// clang-format off
#define ENGINE_VIEW_ICONS(x) \
	x(Save) x(Undo) x(Redo) x(Copy) x(Paste) x(Trash) x(Duplicate) x(Rename) x(Search) x(Filter) x(Close) x(Plus) \
	x(Minus) x(Check) x(Reset) x(Refresh) x(Gear) x(Dots) x(Star) x(Lock) x(LockOpen) x(Pin) x(Right) x(Down) x(Left) \
	x(Up) x(Play) x(Pause) x(Stop) x(Loop) x(Clock) x(Eye) x(EyeOff) x(Move) x(Rotate) x(Scale) x(Target) x(Magnet) \
	x(Grid) x(Ruler) x(Camera) x(Light) x(Sun) x(Sky) x(Cloud) x(Rain) x(Wind) x(Drop) x(World) x(Layers) x(Person) \
	x(Script) x(Curve) x(Mesh) x(Sphere) x(Cube) x(Texture) x(Picture) x(Animation) x(Sound) x(Effect) x(File) \
	x(Folder) x(Map) x(Table) x(Text) x(Browser) x(Log) x(History) x(Nodes) x(States) x(Code) x(List) x(Tiles) \
	x(Link) x(Panel) x(Info) x(Help) x(Warning) x(Error) x(Bug) x(Ban) x(Download)
// clang-format on

enum class ViewIcon : uint8_t
{
	None,
#define ENGINE_VIEW_ICON(name) name,
	ENGINE_VIEW_ICONS(ENGINE_VIEW_ICON)
#undef ENGINE_VIEW_ICON
		Count
};

// A page of the bottom bar, as the Shader Editor is one. What lies below the viewport is that of one page at a time.
struct PageText
{
	std::string_view Id;    // Letters and digits: "Sea". Everywhere else it is called "<plugin>/Sea".
	std::string_view Label; // On its button.
	std::string_view Note;  // What it is for, in a few words: for whoever hovers over it.
	ViewIcon Icon = ViewIcon::Panel;
	// A kind of asset that is worked on here. A double click on one in the Content Browser turns to the page, and its
	// panels are told (EditorPanel::Open). Only of kinds that plugins bring: "example.buoys/Wave". If several pages
	// name the same one, it opens the page that came first.
	std::string_view Opens = {};
};

struct PanelText
{
	std::string_view Id;    // Letters and digits: "Buoys". Everywhere else it is called "<plugin>/Buoys".
	std::string_view Label; // In its tab and in the Window menu.
	std::string_view Note;  // What it is for, in a few words: for whoever hovers over it in the menu.
	ViewIcon Icon = ViewIcon::Panel;
	std::string_view Page = {}; // The Id of a page that was added before. Empty: it lies beside Details.
};

// What the user did to a value in this picture. One that is dragged changes again and again, and is done when the mouse
// button is let go; then it may not have changed once more. Esc gives it up: it has its old value again, which is a
// last change that is done.
struct ViewEdit
{
	bool IsChanged = false;
	bool IsDone = false;
	bool IsTakenBack = false; // Given up with Esc, or a handle that was let go where it began.
	explicit operator bool() const { return IsChanged; }
};

struct ViewFields : ViewEdit
{
	// The path of each field that was changed with its new value, as "Component.Set" and SetFields take them.
	Json Values = Json::MakeObject();
};

// The same for a list or a tree.
struct ViewPick
{
	bool IsChanged = false; // Another one was chosen,
	bool IsOpened = false;  // and this one with a double click or Enter.
	explicit operator bool() const { return IsChanged; }
};

enum class TextTone : uint8_t
{
	Plain,
	Dim,
	Warning,
};

struct ViewButton
{
	ViewIcon Icon = ViewIcon::None;
	std::string_view Note = {}; // What hovering over it tells.
	bool IsFlat = false;        // No body until the mouse is over it.
	bool IsOn = false;          // A switch that is on.
	bool IsEnabled = true;
};

struct ViewField
{
	std::string_view Note = {};
	bool IsEnabled = true;
};

struct ViewNumber
{
	double Low = -std::numeric_limits<double>::infinity();
	double High = std::numeric_limits<double>::infinity();
	double Step = 0;     // Of a drag, for each point of the screen. 0: 0.05. Whole ones go by 1 at least.
	bool HasBar = false; // Shows how far it is from Low to High, which a drag across it goes through.
	std::string_view Unit = {};
	std::string_view Note = {};
	bool IsEnabled = true;
};

struct ViewEntry // Of a list or a tree.
{
	std::string Label;
	std::string Remark = {}; // At the right.
	ViewIcon Icon = ViewIcon::None;
	TextTone Tone = TextTone::Plain;
};

// Its parts lie below each other, over the whole width of the panel. Each that can be used has an id, which stays the
// same while it is the same part; what is shown may be the same for two of them. It is not shown itself.
//
// What a panel uses wrongly throws, as everywhere in the interface.
class PanelView
{
public:
	static constexpr float s_IconButton = 28; // How wide a button without words is, for SideBySide.

	virtual ~PanelView() = default;

	virtual EditorHost& Host() = 0;
	// The way to change anything: runs a command by its name as soon as all panels are drawn, so that nothing of what
	// is being drawn changes meanwhile. What goes wrong is told to the user. All that is run while the mouse button
	// stays down is one step for Undo, as is all that one press leads to. (In a panel
	// EditorHost::Run does it at once and gives the answer back. What was read from the scene before that is out of
	// date afterwards.)
	virtual void Run(std::string_view command, const Json& arguments = Json::MakeObject()) = 0;
	virtual bool IsPlaying() const = 0; // The scene cannot be edited then.
	// The window is only drawn when something happens. Asks for the next picture so many seconds from now at the
	// latest, for what goes on by itself.
	virtual void DrawAgainIn(double seconds) = 0;

	// --- where things lie ---

	// The strip over a group, which folds what is below it. False: it is folded, so leave that out.
	virtual bool Section(
		std::string_view id, std::string_view label, ViewIcon icon = ViewIcon::None, std::string_view remark = {}) = 0;
	// The next `count` parts lie side by side and are equally wide. Only the last one is as wide as `last` says, in
	// points, if it is not 0. Sections and the rows of Fields always take the whole width.
	virtual void SideBySide(int count, float last = 0) = 0;

	// --- to read ---

	virtual void Text(std::string_view text, TextTone tone = TextTone::Plain) = 0; // In as many lines as it takes.
	virtual void Value(std::string_view label, std::string_view value, std::string_view note = {}) = 0;
	virtual void Progress(std::string_view label, double share, std::string_view text = {}) = 0; // From 0 to 1.
	// In the middle of what is left of the panel, in place of a list that is empty. Nothing comes after it.
	virtual void Nothing(ViewIcon icon, std::string_view text, std::string_view more = {}) = 0;
	// As wide as there is room but no higher than `height` in points, if it is not 0. The window keeps it on the
	// graphics card until other pixels are given. True: it was clicked.
	virtual bool Picture(std::string_view id, const Image& image, float height = 0) = 0;

	// --- to use ---

	// True: it was pressed. Without a label only its icon is shown.
	virtual bool Button(std::string_view id, std::string_view label, const ViewButton& look = {}) = 0;
	virtual bool CheckBox(std::string_view id, std::string_view label, bool& isOn, const ViewField& look = {}) = 0;
	// A number of any type, dragged or typed. It stays between the limits.
	template <class T>
		requires(std::is_arithmetic_v<T> && !std::is_same_v<T, bool>)
	ViewEdit Number(std::string_view id, std::string_view label, T& value, ViewNumber look = {})
	{
		if constexpr (std::is_integral_v<T>)
		{
			constexpr double most = 9007199254740992.0; // Up to here a double has every whole number.
			look.Low = std::max({look.Low, static_cast<double>(std::numeric_limits<T>::lowest()), -most});
			look.High = std::min({look.High, static_cast<double>(std::numeric_limits<T>::max()), most});
		}
		double number = static_cast<double>(value);
		const ViewEdit edit = DrawNumber(id, label, number, look, std::is_integral_v<T>);
		if (edit.IsChanged)
			value = static_cast<T>(std::is_integral_v<T> ? std::round(number) : number);
		return edit;
	}
	virtual ViewEdit TextField(
		std::string_view id, std::string_view label, std::string& text, const ViewField& look = {}) = 0;
	// `index`: which of the names, -1 for none of them.
	virtual bool Choice(std::string_view id, std::string_view label, int& index, std::span<const std::string> names,
		const ViewField& look = {}) = 0;
	// Linear, as everywhere in the engine.
	virtual ViewEdit Color(std::string_view id, std::string_view label, vec3& color, const ViewField& look = {}) = 0;
	virtual ViewEdit Color(std::string_view id, std::string_view label, vec4& color, const ViewField& look = {}) = 0;
	virtual bool Search(std::string_view id, std::string& words, std::string_view hint = "Search...") = 0;

	// Of which one can be chosen. It is only asked for those entries that can be seen, so there may be very many. It is
	// `rows` high, or with 0 as high as what is left of the panel.
	virtual ViewPick List(std::string_view id, size_t count, const std::function<ViewEntry(size_t index)>& entry,
		std::optional<size_t>& chosen, int rows = 0) = 0;
	// The same as a tree. Each entry has a number of its own that is not 0, as an EntityId has. `children` is asked for
	// those of an entry that is unfolded or can be seen, and with 0 for those at the top.
	virtual ViewPick Tree(std::string_view id, const std::function<std::vector<uint64_t>(uint64_t parent)>& children,
		const std::function<ViewEntry(uint64_t number)>& entry, uint64_t& chosen, int rows = 0) = 0;

	// A row for each field of a described struct, with what its description says about it: the rows that Details has of
	// a component. Changes the value itself and tells what it changed.
	template <class T>
	ViewFields Fields(std::string_view id, T& value, bool isEnabled = true)
	{
		return DrawFields(id, TypeOf<T>(), &value, isEnabled);
	}

protected:
	virtual ViewEdit DrawNumber(
		std::string_view id, std::string_view label, double& value, const ViewNumber& look, bool isWhole) = 0;
	virtual ViewFields DrawFields(std::string_view id, const Type& type, void* value, bool isEnabled) = 0;
};

// Draws one panel. EditorRegistrar::AddPanel takes it.
class EditorPanel
{
public:
	virtual ~EditorPanel() = default;
	// In every picture in which it can be seen. What it throws ends it until somebody tries it again.
	virtual void Draw(PanelView& view) = 0;
	// Somebody wants to work on this asset. Of a panel on a page that opens assets, and of one that says CanOpen.
	virtual void Open(AssetId) {}
	// Whether a double-click in the Content Browser opens this asset here: the panel comes to the front and Open is
	// called. Only asked about assets that are no files of the project and that no page opens. It may not have been
	// drawn before.
	virtual bool CanOpen(const AssetEntry&) const { return false; }
};

} // namespace Engine::Editor
