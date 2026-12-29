#include "Engine/Interface/InterfaceComponents.h"

#include <array>

namespace Engine
{

namespace
{

constexpr FieldOptions s_Tint = {
	.Note = "Linear, with the opacity last. Multiplied by the texture", .Min = 0, .IsColor = true};
constexpr FieldOptions s_Color = {.Note = "Linear, with the opacity last", .Min = 0, .IsColor = true};

FieldOptions TintWhile(std::string_view note, std::string_view formerName = {})
{
	return {.Note = note, .Min = 0, .IsColor = true, .FormerName = formerName};
}

} // namespace

AnchorSides SidesOf(BoxAnchor anchor)
{
	const int number = static_cast<int>(anchor);
	if (anchor < BoxAnchor::TopEdge)
		return {vec2(number % 3, number / 3) * 0.5f};
	if (anchor < BoxAnchor::LeftEdge)
		return {vec2(0, number - static_cast<int>(BoxAnchor::TopEdge)) * 0.5f, true, false};
	if (anchor < BoxAnchor::Everything)
		return {vec2(number - static_cast<int>(BoxAnchor::LeftEdge), 0) * 0.5f, false, true};
	return {vec2(0), true, true};
}

BoxAnchor AnchorOf(const AnchorSides& sides)
{
	const auto third = [](float at) { return at < 0.25f ? 0 : at > 0.75f ? 2 : 1; };
	const int x = third(sides.At.x), y = third(sides.At.y);
	if (sides.IsStretchedX && sides.IsStretchedY)
		return BoxAnchor::Everything;
	if (sides.IsStretchedX)
		return static_cast<BoxAnchor>(static_cast<int>(BoxAnchor::TopEdge) + y);
	if (sides.IsStretchedY)
		return static_cast<BoxAnchor>(static_cast<int>(BoxAnchor::LeftEdge) + x);
	return static_cast<BoxAnchor>(y * 3 + x);
}

void Describe(EnumBuilder<CanvasOpening>& type)
{
	type.Name("CanvasOpening");
	type.Value("Replace", CanvasOpening::Replace, "The Canvas with the link is hidden meanwhile", "InItsPlace");
	type.Value("Overlay", CanvasOpening::Overlay, "The Canvas with the link stays visible behind it", "OnTop");
}

void Describe(StructBuilder<CanvasLink>& type)
{
	type.Name("CanvasLink");
	type.Field("To", &CanvasLink::To, {.Note = "The Canvas that is opened"});
	type.Field("By", &CanvasLink::By,
		{.Note = "The item that opens it when it is clicked: something with a Button on the Canvas with this link. "
				 "Null: nothing yet"});
	type.Field("Opens", &CanvasLink::Opens);
}

void Describe(EnumBuilder<CanvasPurpose>& type)
{
	type.Name("CanvasPurpose");
	type.Value("NotSet", CanvasPurpose::NotSet).Value("StartScreen", CanvasPurpose::StartScreen);
	type.Value("MainMenu", CanvasPurpose::MainMenu);
	type.Value("PauseMenu", CanvasPurpose::PauseMenu,
		"Opened and closed with Esc or the menu button of a gamepad. The game is paused while it is open");
	type.Value("Settings", CanvasPurpose::Settings).Value("Inventory", CanvasPurpose::Inventory);
	type.Value("Dialogue", CanvasPurpose::Dialogue).Value("HeadsUpDisplay", CanvasPurpose::HeadsUpDisplay);
	type.Value("GameOver", CanvasPurpose::GameOver).Value("Custom", CanvasPurpose::Custom);
}

CanvasUse UsualFor(CanvasPurpose purpose)
{
	switch (purpose)
	{
	case CanvasPurpose::StartScreen:
		return {.IsShown = true, .IsMenu = true, .Layer = 40};
	case CanvasPurpose::MainMenu:
		return {.IsShown = true, .IsMenu = true, .Layer = 30};
	case CanvasPurpose::PauseMenu:
		return {.IsShown = false, .IsMenu = true, .Layer = 20};
	case CanvasPurpose::Settings:
		return {.IsShown = false, .IsMenu = true, .Layer = 50};
	case CanvasPurpose::Inventory:
	case CanvasPurpose::Dialogue:
		return {.IsShown = false, .IsMenu = true, .Layer = 10};
	case CanvasPurpose::GameOver:
		return {.IsShown = false, .IsMenu = true, .Layer = 30};
	case CanvasPurpose::NotSet:
	case CanvasPurpose::HeadsUpDisplay:
	case CanvasPurpose::Custom:
		break;
	}
	return {};
}

void Describe(StructBuilder<Canvas>& type)
{
	type.Name("Canvas").FormerName("Screen").Note("The entities below this one are shown on the screen and not in the "
												  "world: a menu, or a display of health and points. They need a Box");
	type.Field("Size", &Canvas::Size,
		{.Note = "In its own units, which are used for everything below it. An area of this size always fits onto the "
				 "screen; a screen of another shape shows more of it on two sides",
			.Min = 16,
			.Max = 16384});
	type.Field("Color", &Canvas::Color,
		{.Note = "Linear, with the opacity last. The background behind everything on it, over the whole screen",
			.Min = 0,
			.IsColor = true});
	type.Field("Purpose", &Canvas::Purpose,
		{.Note =
				"What it is used for. Interface.SetPurpose sets it together with the usual IsShown, IsMenu and Layer"});
	type.Field("HasWholeSteps", &Canvas::HasWholeSteps,
		{.Note = "For pixel art: a unit is always a whole number of pixels. This can leave more space at the sides"});
	type.Field("Layer", &Canvas::Layer,
		{.Note = "Higher ones are drawn over lower ones. In the same layer, later ones in the Outliner are drawn over "
				 "earlier ones"});
	type.Field("IsShown", &Canvas::IsShown);
	type.Field("IsMenu", &Canvas::IsMenu,
		{.Note = "While it is shown, the mouse and the keys that select and press buttons (arrows, Tab, Enter, Space; "
				 "D-pad, left stick and bottom face button of a gamepad) only control this menu, and not the game or "
				 "Canvases below it. Other keys still reach the game, including Escape, unless it closes a menu that "
				 "was opened by a link, or a Pause Menu"});
	type.Field("Place", &Canvas::Place,
		{.Note = "The position of its top left corner on the editor's Interface page, to the right and down, if it "
				 "IsPlaced. It has no effect in the game",
			.Min = -1e7,
			.Max = 1e7});
	type.Field("IsPlaced", &Canvas::IsPlaced, {.Note = "False: the page places it to the right of the others"});
	type.Field("Links", &Canvas::Links,
		{.Note = "The Canvases that its buttons open. A link that leads back closes them again, and so do Esc and the "
				 "right face button of a gamepad if they are menus. Interface.Link creates a complete link"});
}

void Describe(StructBuilder<CanvasFolder>& type)
{
	type.Name("CanvasFolder")
		.Note("Groups the Canvases below this entity on the editor's Interface page. It has no effect in the game");
	type.Field("Color", &CanvasFolder::Color,
		{.Note = "Linear. The color of its frame on the page", .Min = 0, .IsColor = true});
}

void Describe(EnumBuilder<BoxAnchor>& type)
{
	type.Name("BoxAnchor");
	type.Value("TopLeft", BoxAnchor::TopLeft).Value("Top", BoxAnchor::Top).Value("TopRight", BoxAnchor::TopRight);
	type.Value("Left", BoxAnchor::Left).Value("Middle", BoxAnchor::Middle).Value("Right", BoxAnchor::Right);
	type.Value("BottomLeft", BoxAnchor::BottomLeft).Value("Bottom", BoxAnchor::Bottom);
	type.Value("BottomRight", BoxAnchor::BottomRight);
	type.Value("TopEdge", BoxAnchor::TopEdge, "Along the top edge: as wide as its parent, minus Left and Right");
	type.Value("MiddleRow", BoxAnchor::MiddleRow, "Across the center, minus Left and Right");
	type.Value("BottomEdge", BoxAnchor::BottomEdge, "Along the bottom edge, minus Left and Right");
	type.Value("LeftEdge", BoxAnchor::LeftEdge, "Along the left edge: as high as its parent, minus Top and Bottom");
	type.Value("MiddleColumn", BoxAnchor::MiddleColumn, "Down the center, minus Top and Bottom");
	type.Value("RightEdge", BoxAnchor::RightEdge, "Along the right edge, minus Top and Bottom");
	type.Value("Everything", BoxAnchor::Everything, "The whole parent, minus Left, Top, Right and Bottom");
}

void Describe(EnumBuilder<BoxFit>& type)
{
	type.Name("BoxFit");
	type.Value("Nothing", BoxFit::Nothing, "Uses its Size");
	type.Value("Width", BoxFit::Width, "As wide as its Text or its Stack");
	type.Value("Height", BoxFit::Height, "As high as its Text or its Stack");
	type.Value("Both", BoxFit::Both);
}

void Describe(StructBuilder<Box>& type)
{
	constexpr std::string_view Wide = "Anchor: TopEdge, MiddleRow, BottomEdge, Everything",
							   High = "Anchor: LeftEdge, MiddleColumn, RightEdge, Everything";
	type.Name("Box").Note("A rectangle on the screen, below an entity with a Canvas or in another Box. A child of a "
						  "Stack is positioned by the Stack, which ignores its Anchor and Position");
	type.Field("Anchor", &Box::Anchor, {.Note = "The point or edge of its parent that it keeps to"});
	type.Field("Position", &Box::Position,
		{.Note = "The offset of its own corner, edge or center with that name from the anchor, to the right and down. "
				 "Ignored in a direction in which it is stretched"});
	type.Field("Size", &Box::Size,
		{.Note = "Ignored in a direction in which it is stretched, or that SizeToContent controls", .Min = 0});
	type.Field("Left", &Box::Left, {.Note = "The distance to this edge", .GoesWith = Wide});
	type.Field("Top", &Box::Top, {.Note = "The distance to this edge", .GoesWith = High});
	type.Field("Right", &Box::Right, {.Note = "The distance to this edge", .GoesWith = Wide});
	type.Field("Bottom", &Box::Bottom, {.Note = "The distance to this edge", .GoesWith = High});
	type.Field("SizeToContent", &Box::SizeToContent,
		{.Note = "Whether it takes the size of its contents: its Text or its Stack", .FormerName = "Fits"});
	type.Field("Grow", &Box::Grow,
		{.Note = "In a Stack: its share of the remaining space. Two with 1 get half each", .Min = 0});
	type.Field("Rotation", &Box::Rotation,
		{.Note = "Clockwise, around its Pivot, including its contents", .Unit = "degrees", .FormerName = "Turn"});
	type.Field("Scale", &Box::Scale,
		{.Note = "Around its Pivot, including its contents. Its place in a Stack stays the same"});
	type.Field("Pivot", &Box::Pivot, {.Note = "The center of rotation and scaling: 0, 0 is the top left corner"});
	type.Field("Opacity", &Box::Opacity, {.Note = "Includes its contents", .Min = 0, .Max = 1});
	type.Field("IsShown", &Box::IsShown,
		{.Note = "Includes its contents. A hidden Box takes up no space in a Stack and cannot be clicked"});
	type.Field("Clips", &Box::Clips, {.Note = "Its contents are cut off at its edges"});
	type.Field("BlocksPointer", &Box::BlocksPointer,
		{.Note = "Mouse input on it does not reach the game: for windows. Buttons always block the mouse"});
}

void Describe(EnumBuilder<StackDirection>& type)
{
	type.Name("StackDirection").Value("Row", StackDirection::Row).Value("Column", StackDirection::Column);
}

void Describe(EnumBuilder<StackAlign>& type)
{
	type.Name("StackAlign").Value("Start", StackAlign::Start, "Left in a column, at the top in a row");
	type.Value("Middle", StackAlign::Middle).Value("End", StackAlign::End);
	type.Value("Stretched", StackAlign::Stretched, "All as wide as the column, or as high as the row");
}

void Describe(EnumBuilder<StackSpread>& type)
{
	type.Name("StackSpread").Value("Start", StackSpread::Start);
	type.Value("Middle", StackSpread::Middle).Value("End", StackSpread::End);
	type.Value("Apart", StackSpread::Apart, "From the first edge to the last, with equal space between them");
}

void Describe(StructBuilder<Stack>& type)
{
	type.Name("Stack").Note(
		"Arranges the Boxes directly below this one side by side or from top to bottom, in the order of the Outliner: "
		"for the buttons of a menu, or, with PerLine, for the slots of an inventory");
	type.Field("Direction", &Stack::Direction);
	type.Field("Gap", &Stack::Gap, {.Note = "The space between them"});
	type.Field(
		"Padding", &Stack::Padding, {.Note = "The space between them and the edges: left and right, top and bottom"});
	type.Field("Align", &Stack::Align, {.Note = "Their alignment across the direction"});
	type.Field("Distribute", &Stack::Distribute,
		{.Note = "Their distribution along the direction if there is space left over", .FormerName = "Spread"});
	type.Field("PerLine", &Stack::PerLine,
		{.Note = "The number of items in a line. 0: all in one line", .Min = 0, .Max = 1000});
}

void Describe(EnumBuilder<PictureGradient>& type)
{
	type.Name("PictureGradient").Value("Plain", PictureGradient::Plain, "Only Color");
	type.Value("Down", PictureGradient::Down, "From Color at the top to SecondColor at the bottom");
	type.Value("Right", PictureGradient::Right, "From Color at the left to SecondColor at the right");
	type.Value("Outward", PictureGradient::Outward, "From Color in the center to SecondColor at the edges");
}

void Describe(EnumBuilder<PicturePart>& type)
{
	type.Name("PicturePart");
	type.Value("FromLeft", PicturePart::FromLeft).Value("FromRight", PicturePart::FromRight);
	type.Value("FromTop", PicturePart::FromTop).Value("FromBottom", PicturePart::FromBottom);
	type.Value("Around", PicturePart::Around, "Clockwise around the center, from the top: for cooldowns");
}

void Describe(EnumBuilder<PictureBorder>& type)
{
	type.Name("PictureBorder").Value("Inside", PictureBorder::Inside, "Inside the edge of the Box");
	type.Value("Middle", PictureBorder::Middle, "Centered on the edge of the Box");
	type.Value("Outside", PictureBorder::Outside, "Outside the Box");
}

void Describe(StructBuilder<Picture>& type)
{
	type.Name("Image").FormerName("Picture").Note(
		"Fills its Box: with a texture or one of its frames, or without a texture with a plain color, which makes "
		"panels, bars and buttons together with Radius, Border, Gradient and Shadow");
	type.Field("IsFilled", &Picture::IsFilled,
		{.Note = "Whether its area is visible. If not, only its Border and its shadows are drawn"});
	type.Field("Texture", &Picture::Texture, {.Note = "None: a plain area", .AssetKind = "Texture"});
	type.Field("Frame", &Picture::Frame, {.Note = "The frame's number in the texture's Sheet", .Min = 0});
	type.Field("Fill", &Picture::Fill, {.Note = "How the frame is fitted if the Box has a different size"});
	type.Field("PixelSize", &Picture::PixelSize,
		{.Note = "The size of a pixel of the texture where it is not stretched",
			.Min = 0.01,
			.GoesWith = "Fill: Sliced, Tiled"});
	type.Field("Color", &Picture::Color, s_Tint);
	type.Field("Gradient", &Picture::Gradient);
	type.Field("SecondColor", &Picture::SecondColor,
		{.Note = "Linear, with the opacity last",
			.Min = 0,
			.IsColor = true,
			.GoesWith = "Gradient: Down, Right, Outward"});
	type.Field("Radius", &Picture::Radius,
		{.Note = "The radius of its corners. More than half its height makes it round", .Min = 0});
	type.Field("Border", &Picture::Border, {.Note = "The width of the line along its edge", .Min = 0});
	type.Field("BorderColor", &Picture::BorderColor, s_Color);
	type.Field("BorderPlace", &Picture::BorderPlace);
	type.Field("Shadow", &Picture::Shadow,
		{.Note = "The blur of its shadow, in units. 0: no shadow. With a bright color and no offset it is a glow",
			.Min = 0});
	type.Field("ShadowOffset", &Picture::ShadowOffset, {.Note = "To the right and down"});
	type.Field("ShadowSpread", &Picture::ShadowSpread,
		{.Note = "How much larger the shadow is on every side. Negative: smaller"});
	type.Field("ShadowColor", &Picture::ShadowColor, s_Color);
	type.Field("InnerShadow", &Picture::InnerShadow,
		{.Note = "The blur of an inner shadow along its edge, as if it were sunk in. 0: no inner shadow", .Min = 0});
	type.Field("InnerShadowOffset", &Picture::InnerShadowOffset, {.Note = "To the right and down"});
	type.Field("InnerShadowColor", &Picture::InnerShadowColor, s_Color);
	type.Field("FillAmount", &Picture::FillAmount,
		{.Note = "The visible part of it, from 0 to 1, while its shape stays the same: for health and loading bars",
			.Min = 0,
			.Max = 1,
			.FormerName = "Part"});
	type.Field("FillOrigin", &Picture::FillOrigin,
		{.Note = "The side where the visible part starts", .FormerName = "PartFrom"});
}

void Describe(EnumBuilder<TextAlign>& type)
{
	type.Name("TextAlign").Value("Left", TextAlign::Left).Value("Middle", TextAlign::Middle);
	type.Value("Right", TextAlign::Right);
}

void Describe(EnumBuilder<TextPlace>& type)
{
	type.Name("TextPlace").Value("Top", TextPlace::Top).Value("Middle", TextPlace::Middle);
	type.Value("Bottom", TextPlace::Bottom);
}

void Describe(StructBuilder<Label>& type)
{
	type.Name("Text").FormerName("Label").Note("Writes a text into its Box, over its Image if it has one");
	type.Field("Text", &Label::Text,
		{.Note = "Emojis are written like letters and keep their own colors: only the opacity of Color changes them"});
	type.Field("Font", &Label::Font, {.Note = "None: Inter, the built-in font", .AssetKind = "Font"});
	type.Field("Size", &Label::Size, {.Note = "The font size", .Min = 1, .Max = 2000});
	type.Field("Color", &Label::Color, s_Color);
	type.Field("Align", &Label::Align, {.Note = "The horizontal alignment of its lines"});
	type.Field(
		"Place", &Label::Place, {.Note = "The vertical alignment in its Box if there is more space than it needs"});
	type.Field("Wraps", &Label::Wraps,
		{.Note = "Whether a line that is longer than its Box is wrapped. An InputField wraps if it IsMultiline "
				 "instead"});
	type.Field("LineHeight", &Label::LineHeight,
		{.Note = "The distance from one line to the next, relative to the font size", .Min = 0.5, .Max = 5});
	type.Field("Spacing", &Label::Spacing,
		{.Note = "The space between letters, in hundredths of the font size. Negative: closer together"});
	type.Field("HasEvenDigits", &Label::HasEvenDigits,
		{.Note = "All digits have the same width: for changing numbers, so that nothing jumps"});
	type.Field(
		"Outline", &Label::Outline, {.Note = "The width of the outline around the letters", .Min = 0, .Max = 100});
	type.Field("OutlineColor", &Label::OutlineColor, s_Color);
	type.Field("ShadowOffset", &Label::ShadowOffset, {.Note = "To the right and down. 0, 0: no shadow"});
	type.Field("ShadowColor", &Label::ShadowColor, s_Color);
}

void Describe(StructBuilder<Button>& type)
{
	type.Name("Button").Note(
		"Turns its Box into a button that can be clicked, or selected and pressed with the keyboard or a gamepad. "
		"Scripts on it and on the entities above it receive OnClick. It has no look of its own: that comes from its "
		"Image and its contents, such as a Text, which are multiplied by the colors here");
	type.Field("IsEnabled", &Button::IsEnabled);
	type.Field("SelectedFirst", &Button::SelectedFirst,
		{.Note = "In a Canvas that IsMenu: it is selected when the menu is opened with the keyboard or a gamepad. If "
				 "there is none, the first button is used",
			.FormerName = "IsFirst"});
	type.Field("HighlightedColor", &Button::HighlightedColor,
		TintWhile("While the mouse is over it, or it is selected with the keyboard. Values above 1 make it brighter",
			"ChosenColor"));
	type.Field("PressedColor", &Button::PressedColor, TintWhile("While it is held down"));
	type.Field("DisabledColor", &Button::DisabledColor, TintWhile("While it is not enabled"));
	type.Field("HighlightedScale", &Button::HighlightedScale,
		{.Note = "Its scale while it is selected", .Min = 0, .Max = 10, .FormerName = "ChosenScale"});
	type.Field("PressedScale", &Button::PressedScale, {.Note = "Its scale while it is held down", .Min = 0, .Max = 10});
	type.Field("HighlightedFrame", &Button::HighlightedFrame,
		{.Note = "Another frame of its Image for this state. -1: the same", .Min = -1, .FormerName = "ChosenFrame"});
	type.Field("PressedFrame", &Button::PressedFrame, {.Min = -1});
	type.Field("DisabledFrame", &Button::DisabledFrame, {.Min = -1});
	type.Field("FadeSeconds", &Button::FadeSeconds,
		{.Note = "The duration of the transition from one state to another", .Unit = "s", .Min = 0, .Max = 10});
}

void Describe(EnumBuilder<InputContent>& type)
{
	type.Name("InputContent");
	type.Value("Text", InputContent::Text, "Anything");
	type.Value("Integer", InputContent::Integer, "Whole numbers, such as -12");
	type.Value("Decimal", InputContent::Decimal, "Numbers with a decimal point, such as 0.5. A comma becomes one");
	type.Value("Alphanumeric", InputContent::Alphanumeric, "The letters A to Z and digits, for example for a code");
	type.Value("Password", InputContent::Password, "Anything. It is shown as dots and cannot be copied");
}

void Describe(StructBuilder<InputField>& type)
{
	type.Name("InputField")
		.Note("Lets the player type into its Box. What is typed is the Text of the same entity, which it needs: that "
			  "also gives the font and the alignment. Its background is the entity's Image. Scripts on it and on the "
			  "entities above it receive OnTextChanged, and OnSubmit when Enter is pressed");
	type.Field("Placeholder", &InputField::Placeholder, {.Note = "Shown while nothing has been entered"});
	type.Field("ContentType", &InputField::ContentType, {.Note = "Characters that do not fit are not accepted"});
	type.Field("MaxLength", &InputField::MaxLength, {.Note = "How many characters fit in. 0: no limit", .Min = 0});
	type.Field("IsMultiline", &InputField::IsMultiline,
		{.Note = "Long lines are wrapped, and Enter begins a new one. Ctrl+Enter submits"});
	type.Field("IsReadOnly", &InputField::IsReadOnly, {.Note = "The text can be selected and copied, but not changed"});
	type.Field("IsEnabled", &InputField::IsEnabled);
	type.Field("SelectedFirst", &InputField::SelectedFirst,
		{.Note = "In a Canvas that IsMenu: it is selected when the menu is opened with the keyboard or a gamepad"});
	type.Field("Padding", &InputField::Padding,
		{.Note = "The space between the edges of the Box and the text: left and right, top and bottom", .Min = 0});
	type.Field("PlaceholderColor", &InputField::PlaceholderColor, s_Color);
	type.Field("CaretColor", &InputField::CaretColor, s_Color);
	type.Field(
		"SelectionColor", &InputField::SelectionColor, {.Note = "Behind selected text", .Min = 0, .IsColor = true});
	type.Field("HighlightedColor", &InputField::HighlightedColor,
		TintWhile("While the mouse is over it. Values above 1 make it brighter"));
	type.Field("DisabledColor", &InputField::DisabledColor, TintWhile("While it is not enabled"));
	type.Field("FocusedBorderColor", &InputField::FocusedBorderColor,
		{.Note = "The color of the Border of its Image while the player types in it", .Min = 0, .IsColor = true});
}

} // namespace Engine
