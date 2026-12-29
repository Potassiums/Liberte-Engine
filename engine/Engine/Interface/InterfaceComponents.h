#pragma once
// The components of what is seen on the screen and not in the world: menus, health bars, texts. docs/INTERFACE.md tells
// how they go together.
//
// Below an entity with a Canvas, each entity with a Box is a rectangle. Its children lie in it and over it, and later
// ones in the outliner over earlier ones. Everything is measured in the units of the Canvas, from the upper left corner
// to the right and down.
#include "Engine/Core/Id.h"
#include "Engine/Core/Image.h"
#include "Engine/Math/Math.h"
#include "Engine/Reflect/Type.h"
#include "Engine/Render/SpriteComponents.h"

#include <string>
#include <vector>

namespace Engine
{

enum class CanvasOpening : uint8_t
{
	Replace,
	Overlay,
};
void Describe(EnumBuilder<CanvasOpening>& type);

struct CanvasLink // A click on something opens another Canvas.
{
	EntityId To;
	EntityId By; // Null: nobody has said yet what is clicked for that.
	CanvasOpening Opens = CanvasOpening::Replace;
};
void Describe(StructBuilder<CanvasLink>& type);

enum class CanvasPurpose : uint8_t // What it is for says how it behaves. Interface.SetPurpose sets what goes with it.
{
	NotSet,
	StartScreen,
	MainMenu,
	PauseMenu, // Esc opens it, and the game stands still behind it.
	Settings,
	Inventory,
	Dialogue,
	HeadsUpDisplay,
	GameOver,
	Custom, // As the fields below say.
};
void Describe(EnumBuilder<CanvasPurpose>& type);

struct CanvasUse // What is usual for a purpose.
{
	bool IsShown = true; // When the game begins.
	bool IsMenu = false;
	int Layer = 0;
};
CanvasUse UsualFor(CanvasPurpose purpose);

struct Canvas
{
	static constexpr vec2 UsualSize = vec2(1920, 1080);

	vec2 Size = UsualSize;
	vec4 Color{0.0f}; // Behind everything on it.
	CanvasPurpose Purpose = CanvasPurpose::NotSet;
	bool HasWholeSteps = false;
	int Layer = 0;
	bool IsShown = true;
	bool IsMenu = false;
	vec2 Place{0.0f}; // On the editor's page. A game does not care, nor for whether it has one.
	bool IsPlaced = false;
	std::vector<CanvasLink> Links;
};
void Describe(StructBuilder<Canvas>& type);

// Keeps Canvases together on the editor's page. A game does not care.
struct CanvasFolder
{
	vec3 Color{0.216f, 0.254f, 0.305f};
};
void Describe(StructBuilder<CanvasFolder>& type);

enum class BoxAnchor : uint8_t
{
	TopLeft,
	Top,
	TopRight,
	Left,
	Middle,
	Right,
	BottomLeft,
	Bottom,
	BottomRight,
	TopEdge, // From here on it is stretched, first to the sides,
	MiddleRow,
	BottomEdge,
	LeftEdge, // then up and down,
	MiddleColumn,
	RightEdge,
	Everything, // and both.
};
void Describe(EnumBuilder<BoxAnchor>& type);
inline constexpr int s_BoxAnchorCount = static_cast<int>(BoxAnchor::Everything) + 1;

struct AnchorSides // What an anchor says, for each direction.
{
	vec2 At{0.0f}; // 0: left or top, 0.5: the middle, 1: right or bottom.
	bool IsStretchedX = false;
	bool IsStretchedY = false;
};
AnchorSides SidesOf(BoxAnchor anchor);
BoxAnchor AnchorOf(const AnchorSides& sides); // The one that says that.

enum class BoxFit : uint8_t
{
	Nothing,
	Width,
	Height,
	Both,
};
void Describe(EnumBuilder<BoxFit>& type);
inline bool FitsWidth(BoxFit fit)
{
	return fit == BoxFit::Width || fit == BoxFit::Both;
}
inline bool FitsHeight(BoxFit fit)
{
	return fit == BoxFit::Height || fit == BoxFit::Both;
}

struct Box
{
	BoxAnchor Anchor = BoxAnchor::TopLeft;
	vec2 Position{0.0f};
	vec2 Size{200.0f, 100.0f};
	float Left = 0;
	float Top = 0;
	float Right = 0;
	float Bottom = 0;
	BoxFit SizeToContent = BoxFit::Nothing;
	float Grow = 0;
	float Rotation = 0;
	vec2 Scale{1.0f};
	vec2 Pivot{0.5f};
	float Opacity = 1;
	bool IsShown = true;
	bool Clips = false;
	bool BlocksPointer = false;
};
void Describe(StructBuilder<Box>& type);

enum class StackDirection : uint8_t
{
	Row,
	Column,
};
void Describe(EnumBuilder<StackDirection>& type);

enum class StackAlign : uint8_t
{
	Start,
	Middle,
	End,
	Stretched,
};
void Describe(EnumBuilder<StackAlign>& type);

enum class StackSpread : uint8_t
{
	Start,
	Middle,
	End,
	Apart,
};
void Describe(EnumBuilder<StackSpread>& type);

struct Stack
{
	StackDirection Direction = StackDirection::Column;
	float Gap = 10;
	vec2 Padding{0.0f};
	StackAlign Align = StackAlign::Start;
	StackSpread Distribute = StackSpread::Start;
	int PerLine = 0;
};
void Describe(StructBuilder<Stack>& type);

enum class PictureGradient : uint8_t
{
	Plain,
	Down,
	Right,
	Outward,
};
void Describe(EnumBuilder<PictureGradient>& type);

enum class PicturePart : uint8_t
{
	FromLeft,
	FromRight,
	FromTop,
	FromBottom,
	Around,
};
void Describe(EnumBuilder<PicturePart>& type);

enum class PictureBorder : uint8_t
{
	Inside,
	Middle,
	Outside,
};
void Describe(EnumBuilder<PictureBorder>& type);

// The component Image. In C++ that is the name of the pixels themselves (`Engine/Core/Image.h`).
struct Picture
{
	bool IsFilled = true;
	AssetId Texture;
	int Frame = 0;
	SpriteFill Fill = SpriteFill::Stretched;
	float PixelSize = 1;
	vec4 Color{1.0f};
	PictureGradient Gradient = PictureGradient::Plain;
	vec4 SecondColor{0.0f, 0.0f, 0.0f, 1.0f};
	float Radius = 0;
	float Border = 0;
	vec4 BorderColor{1.0f};
	PictureBorder BorderPlace = PictureBorder::Inside;
	float Shadow = 0;
	vec2 ShadowOffset{0.0f, 4.0f};
	float ShadowSpread = 0;
	vec4 ShadowColor{0.0f, 0.0f, 0.0f, 0.5f};
	float InnerShadow = 0;
	vec2 InnerShadowOffset{0.0f, 4.0f};
	vec4 InnerShadowColor{0.0f, 0.0f, 0.0f, 0.5f};
	float FillAmount = 1;
	PicturePart FillOrigin = PicturePart::FromLeft;

	// --- while a game is played; not saved ---
	// Drawn in place of the Texture, stretched, until there are others or none: a film, or whatever else is made anew
	// all the time. Whoever changes them gives them another number: only then they are brought to the card.
	Image Pixels = {};
	uint64_t PixelsNumber = 0;
};
void Describe(StructBuilder<Picture>& type);

enum class TextAlign : uint8_t
{
	Left,
	Middle,
	Right,
};
void Describe(EnumBuilder<TextAlign>& type);

enum class TextPlace : uint8_t
{
	Top,
	Middle,
	Bottom,
};
void Describe(EnumBuilder<TextPlace>& type);

// The component Text.
struct Label
{
	std::string Text = "Text";
	AssetId Font;
	float Size = 32;
	vec4 Color{1.0f};
	TextAlign Align = TextAlign::Left;
	TextPlace Place = TextPlace::Top;
	bool Wraps = false;
	float LineHeight = 1.2f;
	float Spacing = 0;
	bool HasEvenDigits = false;
	float Outline = 0;
	vec4 OutlineColor{0.0f, 0.0f, 0.0f, 1.0f};
	vec2 ShadowOffset{0.0f};
	vec4 ShadowColor{0.0f, 0.0f, 0.0f, 0.75f};
};
void Describe(StructBuilder<Label>& type);

struct Button
{
	bool IsEnabled = true;
	bool SelectedFirst = false;
	vec4 HighlightedColor{1.25f, 1.25f, 1.25f, 1.0f};
	vec4 PressedColor{0.75f, 0.75f, 0.75f, 1.0f};
	vec4 DisabledColor{0.6f, 0.6f, 0.6f, 0.5f};
	float HighlightedScale = 1;
	float PressedScale = 1;
	int HighlightedFrame = -1;
	int PressedFrame = -1;
	int DisabledFrame = -1;
	float FadeSeconds = 0.1f;
};
void Describe(StructBuilder<Button>& type);

enum class InputContent : uint8_t
{
	Text,
	Integer,
	Decimal,
	Alphanumeric,
	Password,
};
void Describe(EnumBuilder<InputContent>& type);

// Lets the player type into the Text of the same entity.
struct InputField
{
	std::string Placeholder;
	InputContent ContentType = InputContent::Text;
	int MaxLength = 0; // 0: as long as a text can be.
	bool IsMultiline = false;
	bool IsReadOnly = false;
	bool IsEnabled = true;
	bool SelectedFirst = false;
	vec2 Padding{12.0f, 8.0f};
	vec4 PlaceholderColor{1.0f, 1.0f, 1.0f, 0.4f};
	vec4 CaretColor{1.0f};
	vec4 SelectionColor{0.05f, 0.3f, 1.0f, 0.6f};
	vec4 HighlightedColor{1.25f, 1.25f, 1.25f, 1.0f};
	vec4 DisabledColor{0.6f, 0.6f, 0.6f, 0.5f};
	vec4 FocusedBorderColor{0.1f, 0.45f, 1.0f, 1.0f};
};
void Describe(StructBuilder<InputField>& type);

} // namespace Engine
