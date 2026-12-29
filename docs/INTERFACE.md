# The interface of a game

Menus, health bars, texts: what is on the screen and not in the world. (The editor's own window is described in
`WINDOW.md`.) It is made of ordinary entities with these components, so scenes, prefabs, undo, commands, scripts and plugins
work for it as they do for everything else.

| Component | |
|---|---|
| `Canvas` | A sheet over the game's picture. Everything lies on one. It says at what size it is designed: 1920 by 1080 unless set otherwise, what it is for (`Purpose`), and which `Color` fills the whole picture behind what is on it |
| `Box` | A rectangle on a Canvas or in another Box: where it lies, how large it is, whether it is shown |
| `Image` | Fills its Box with a texture, a frame of one, or a plain area with round corners and a gradient. Around and in it: a stroke inside, across or outside the edge, a shadow or a glow, an inner shadow. Without `IsFilled` its middle is transparent |
| `Text` | Writes a text into its Box |
| `Button` | Makes its Box something to be clicked, or chosen with keys and a gamepad |
| `InputField` | Lets the player type into the `Text` beside it, and shows a `Placeholder` while that is empty |
| `Stack` | Puts the Boxes in it side by side or one below the other |
| `CanvasFolder` | Groups Canvases in the editor. The game ignores it |

`Render.Screenshot` with `Interface` shows it as the player would see it.

## Where things are

- **Units.** A Canvas of 1920 by 1080 is 1920 units wide on every display. On a larger one all of it grows, text included, and
  a line breaks at the same word everywhere. If the display has another shape there is more space on two sides, never less.
  `HasWholeSteps` is for pixel art: a unit is always 1, 2, 3 or more pixels.
- **Anchors.** A Box is anchored to one of nine points of what it is in, or is stretched along it: `TopLeft`, `Bottom`,
  `RightEdge`, `Everything`. `Position` is measured from there, so what is anchored to the lower right corner is there on every
  display. Where it is stretched, `Left`, `Top`, `Right` and `Bottom` say how much space is kept free.
- **Stacks** arrange what is in them, in the order of the Outliner. `Grow` shares out the space that is left over. With
  `PerLine` it is a grid.
- **`SizeToContent`** makes a Box as large as its text or its Stack.
- **Order.** What comes later in the Outliner lies on top. Of several Canvases the one with the higher `Layer` does.

## The Interface page

The tab **Interface** below the viewport (`Shift+F4`) shows every Canvas of the scene on endless paper, as the game shows them. Drag
with the right button to move the paper, turn the wheel to zoom. In a scene without a Canvas it is empty paper: the right-click
menu has **New Canvas**, and so has the bar.

- **At the left** is an outliner of its own, for Canvases, folders and what lies on them, as long as the page has room for it. Drag
  its right edge to change its width, which the editor remembers. The Outliner of the world leaves those out, and has a line at its end
  that leads here.
- **At the bottom center** is the bar with the tools. Similar tools share a button: the arrow beside it has the others, and it
  shows the one that was used last. After them comes the magnet, which turns all snapping on and off. The arrow beside it
  sets what items snap to: other items, the edges and the center of the Canvas, a grid of 4 to 32 units. The grid is used
  only where nothing else is near. On a narrow page there is one button for all tools, and the magnet is in its menu.
- **At the upper left of a Canvas**, before its name, is a camera button. It shows what the game's camera sees behind this
  Canvas; when it is off, the background is dark. The scene does not store that. A Canvas that is shown very small has no
  such button.
- **In Details**, at the right of the window, is the selection: where it is, how large, what it is anchored to and how it looks.
- **At the upper right** are the shape in which the Canvases are shown, the zoom, and a menu that frames them and shows
  the minimap.

| | |
|---|---|
| `V` | Select. A click selects the outer item, a double click what is in it, `Ctrl` what is on top |
| `S` | A Canvas: a click asks for its size, a drag gives it one. It is placed where it is drawn |
| A Canvas | Moved by its title, or by its background once it is selected; resized at its corners. It keeps the place it is given, also in the scene file. `Ctrl+D` or `Alt`+drag copies it with all that is on it |
| Folders | `Ctrl+G` on Canvases puts them into one, and so do their menu and the outliner. A folder has a name and a color, and dragging its label moves all that is in it. **Ungroup** leaves the Canvases where they are |
| `L` | A link: drag from a button, or from a Canvas, to the Canvas that it opens. Without the tool, drag the dot beside the selection. Dropped on empty paper it makes a Canvas there |
| The arrow of a link | A click on it asks what the player clicks for that: an existing button, a new one, or anything else on the Canvas but an input field, on which a click begins to type. It also sets whether the other Canvas replaces this one or opens on top. To link a button to another Canvas, drag a new link from it: it replaces the old one. `Del` removes a link |
| `R` `P` `T` `B` `I` | Panel, Image, Text, Button, Input Field: click where it goes, or drag to give it a size. It becomes a child of what it is drawn on, with `Ctrl` of the Canvas itself, and is anchored to the nearest edges. In a row a line shows where it goes. Bars, rows, columns and empty Boxes have no key |
| Drag | Moves it. It snaps to what is set in the menu beside the magnet (`Ctrl` turns snapping off, or on if it is off). Dropped on another Box it becomes a child of that one; `Space` keeps its parent |
| In a row or a column | A line shows between which two it goes |
| Handles | Its size. `Shift` keeps the proportions, `Alt` resizes both sides. Dragging beside a corner rotates it; a click there selects what is there |
| `Alt`+drag, `Ctrl+D` | A copy |
| `Ctrl+C` `X` `V` | Pasted beside the selection, or, with **Paste** in the menu, where one clicked |
| `G` | It follows the mouse until a click |
| `Alt` held | Shows how far it is from the edges, or from what the mouse is over |
| Arrow keys | One unit, ten with `Shift`. In a row they change its place, in a grid also from line to line |
| `[` `]` | Behind or in front of its neighbors, with `Shift` all of them |
| `Ctrl+G` | A Box around the selection, or a folder around Canvases. **Wrap In** in the menu makes a row, a column or a panel around it |
| `F2` | Its name. A double click on the title of a Canvas or the label of a folder does the same |
| `Enter`, `Shift+Enter`, `Tab` | Selects what is in it, what it lies in, its neighbor |
| Double click on a text, a button or an input field | Edits its text, or the placeholder of a field that is empty. `Enter` finishes, `Shift+Enter` starts a new line, `Esc` cancels |
| `Esc` | Cancels the drag, puts the tool away, clears the selection: one after the other |
| From the Content Browser | A texture becomes an Image, a font goes to the text it is dropped on, a prefab with a Box becomes an instance, and one that is a Canvas is placed beside the others. Hover over the button "Interface" at the bottom while dragging, and this page comes to the front |

**Details.** X, Y, W and H have the colors that they have everywhere in the page. *Anchor Point* is what an item is anchored
to: a click on one of the sixteen changes that and leaves the item where it is, `Shift` moves it there. An item in a row
or a column has no anchor, and does not have that part. *Auto Layout* makes a row or a column of an item.
*Fill*, *Stroke* and *Effects* are added with a plus and removed with a minus; what one of them needs, such as an `Image`, comes
with it. For a text they color the letters, and *Background* is the area behind them. A color can be chosen, typed as six
digits, and made transparent. What is typed or dragged applies to the whole selection. `Esc` restores a number that is being
dragged, with all that followed from it. After that the keys belong to the page again, so that the arrow keys move the selection.

For a Canvas, *Fill* is the color behind everything on it, over the whole picture on a display of any shape. A new Canvas has none;
the first color that is chosen is seen at once. *Used For* says what the Canvas is for, and with that when it is shown and what it
covers:

| Used For | Shown when the game starts | A menu | Layer |
|---|---|---|---|
| Settings Menu | | yes | 50 |
| Start Screen | yes | yes | 40 |
| Main Menu | yes, unless there is a Start Screen | yes | 30 |
| Game Over | | yes | 30 |
| Pause Menu | | yes | 20 |
| Inventory, Dialogue | | yes | 10 |
| Heads-Up Display | yes | | 0 |
| Custom | set in the rows below | | |

A Canvas that a link opens stays hidden until then, unless the link comes from one that is shown later: a Pause Menu that leads
back to the Main Menu does not hide that at the start.

Below that are the values that have no place in the design, such as the `Pivot` of a Box and the colors of a Button, under the names
of their components. The search and the filter "Show only modified properties" list all values by their names instead, those of the design
too, with the arrow that reverts a change. X and Y are measured from the upper left corner of what something lies in; the
`Position` that the search finds is measured from its Anchor Point.

**Screen Shape** at the upper right shows the Canvases in other shapes: as on a phone or a wide display. One can keep
working in that view.

What is hidden (`IsShown`) appears for as long as it or something in it is selected. While the game is running the page shows
that game and changes nothing.

## Scripts

```lua
function Hud:Update()
	self.Health.Image.FillAmount = Shared.Health / 100
	self.Words.Text.Text = Shared.Coins .. " coins"
end

function Menu:OnClick(button)
	if button.Name == "Leave" then Game.Quit() end
end
```

The components are changed like all others. `OnClick` is called on the scripts of the button and of all that it lies in, so one
script on the Canvas handles a whole menu. The table `Interface` (`LUA_API.md`) has what cannot be read from a component: what is
where, for a slider or something that is dragged, and `FromWorld` for a name over somebody's head.

- **A click on a button does not shoot.** Neither the click nor the wheel reaches the game's actions while the mouse is over a
  Button or a Box that `BlocksPointer`.
- **A Canvas that `IsMenu`** takes the mouse and the navigation keys, for as long as it is shown. Arrows, D-pad and stick move
  from button to button by position; `Enter`, `Space` and the lower button of a gamepad press one. All else reaches the game,
  `Esc` too, unless it closes a menu that a link has opened or a Pause Menu.
- **Links need no script.** `Canvas.Links` says what is clicked, which Canvas opens and whether it replaces the first or
  opens on top. `Esc` and the right button of a gamepad go back, as long as what was opened is a menu, and the button that
  had led there is chosen again. Scripts are notified of the click as well.
- **Input fields.** See below.
- Show and hide a menu with `Canvas.IsShown`. The game keeps running behind it, unless it is a Pause Menu.
- **A Pause Menu needs no script.** `Esc` or the menu button of a gamepad opens the first Canvas with the `Purpose`
  `PauseMenu` on top of all others, if no menu is open, and closes it again; the game's actions are not notified of that. What it
  has opened by a link goes back to it first, and a link to a `HeadsUpDisplay`, or to whatever else was shown, leads back to the
  game. Until then the game is paused, and of all scripts only those on the menu that is shown keep running (`LUA.md`, "A step").
  Sounds that are already playing continue. It is the same if a script shows it, or if it is shown when the game starts.

## Plugins

The entities of an interface are changed through `PluginStep::World` like all others. `PluginStep::Interface`
(`InterfaceAccess` in `Engine/PluginApi/InterfaceView.h`) answers the same questions as the table `Interface` does for scripts: how
large something is, where on a Canvas a pixel or a place in the world is, which button is chosen, held or was clicked. A system that
uses `FromWorld` has to come after whatever moves the camera, or what it places lags one step behind.

**Pictures that are made while the game is running**, such as a film, are put into `Picture::Pixels` with another `PixelsNumber` each
time: they are drawn in place of the `Texture`. They are not saved, and gone when the game stops. Only what has a new number is sent to
the graphics card. One with 1280 x 720 pixels is 3.5 MB each time.

## Input fields

An entity with a `Text` and an `InputField`; the tool makes both, with an `Image` behind them. What the player types is the `Text`
itself, so a script reads it there and can also change it:

```lua
function Chat:OnSubmit(field, text) -- Enter was pressed in it.
	Network.Send("Say", { Text = text })
	field.Text.Text = ""
	field.InputField:Focus()        -- Otherwise the typing is over.
end
```

`OnTextChanged(field, text)` is called when the player has changed the text, `OnSubmit` when they press `Enter`. Like `OnClick`,
both are called on the scripts of the field and of all that it lies in. If a script changes the text there, the caret stays beside
the same letters: behind the emoji that was made of `:)`, for example.

- **What it accepts** is set by `ContentType`: any text, whole or decimal numbers, letters and digits, or a password, which is
  shown as dots and cannot be copied. `MaxLength` limits the number of characters. An accent, a skin tone or a flag is one character
  with what it belongs to, for the caret as well. Whatever a field does not accept is left out, also of what is pasted.
- **Typing begins** with a click, with the arrow keys or `Tab` in a menu, or with `InputField:Focus()`. A field that is
  highlighted because a menu has opened, or by a gamepad, begins with `Enter` or the gamepad's lower button. Until the typing
  ends, the game gets nothing from the keyboard but `F1` to `F12`. If it turns the view with the mouse, the pointer is seen again
  meanwhile; while it is hidden it clicks nothing.
- **It ends** with `Enter`, with a click elsewhere, which the game still gets, and with `Esc`, which brings back the text from
  before: what a script had written into the field last when the player changed it for the first time. `Tab` goes on to the next item in a menu, or to the next field of the Canvas outside of one.
- **With `IsMultiline`** `Enter` starts a new line and `Ctrl+Enter` submits. Lines wrap, and what has no room scrolls.
- **Keys** are those of every text field: arrows, `Home`, `End`, with `Shift` to select, with `Ctrl` by words; `Ctrl+A`, `C`, `X`,
  `V`; a double click selects a word, a third one all of it.
- **The look** is that of the `Image` and the `Text`, `Align` included. The colors of the `InputField` are for the placeholder, the
  caret, the selection, and for the stroke of the `Image` while somebody types.

## Commands

| | |
|---|---|
| `Interface.Create` | A Canvas, Folder, Panel, Image, Text, Button, InputField, Bar, Row, Column or Box with everything it needs. Without a `Parent` it goes on the existing Canvas, or on a new one |
| `Interface.Read` | What is where on a display of any size, in pixels: the way to check a layout without a picture |
| `Interface.Place` | Sets where Boxes are and how large, whatever they are anchored to. For a Canvas: where it is on the paper |
| `Interface.SetPurpose` | Sets what a Canvas is for, with all that the table above says about it. The answer has the result for each Canvas |
| `Interface.Link`, `.Unlink` | Which Canvas opens, by what, and how: a new link, a changed one, or a removed one |
| `Interface.Anchor`, `.Align`, `.Wrap` | As on the page. `Wrap` with the kind `Folder` puts Canvases into a folder |
| `Play.Click` | Clicks a button or an input field of the running game, or says why that is not possible |
| `Play.Type` | Types into an input field of the running game, and returns what is in it then |

Everything else is `Component.Set`, `Entity.Reparent` and so on.

## Fonts

TrueType files (`.ttf`, and `.otf` with outlines of that kind) are assets. Without one a Text is written in Inter, which
comes with the engine in two weights. Letters are drawn from their outlines at the size at which they are seen, and kerned in
pairs as the font says (`kern`, `GPOS`). Not supported: right-to-left writing, letters whose shape depends on their neighbors
(Arabic, Devanagari), and the colored glyphs of a font.

**Emojis** are written like letters, in every Text and input field, and are seen the same on every computer, because the engine
brings their pictures: [Twemoji](https://github.com/jdecked/twemoji) 17.0.3, with all of Unicode 17. A family, a flag or a thumb
with a skin tone is one sign, which the arrows and `Backspace` take as a whole. An emoji is as large as the text, and has its own colors:
of `Color` only the opacity counts for it. It throws the shadow of its text, but has no outline. Some characters are letters in
one text and pictures in another, as ❤ or ©: they are letters if a font has them, and pictures with U+FE0F behind them, which is
what a phone or `Win` and `.` write. U+FE0E makes letters of others.

Whoever publishes a game has to name Twemoji (CC BY 4.0). `Licenses.txt` beside the game does that.

## In code

| | Where | |
|---|---|---|
| `InterfaceComponents` | `Engine/Interface` | The components and their descriptions |
| `Font`, `GlyphPicture`, `TextLines` | the same | Reads TrueType, draws one letter, breaks a text into lines |
| `Emojis` | the same | Which characters stand for an emoji, and its picture |
| `InterfaceLayout` | the same | `LayOut`: where everything lies on a display of a given size. It stores nothing. Drawing, clicking, the commands and the page all ask this |
| `GameInterface` | the same | Where something is on the screen, for scripts and plugins |
| `InterfacePlay` | the same | Which button is chosen, held or was clicked while the game is running, which menus that opened, and the pause. `InterfaceTyping.cpp` is the part of it for input fields |
| `TextEditing` | the same | What typing does to a text and its caret, without a screen: where characters and words begin, what a field accepts |
| `InterfacePainter`, `GlyphStore` | `Engine/Render` | Draw a layout, after everything else and in the display's own colors |
| `InterfaceMap` | `Editor/GameInterface` | All Canvases of a scene as the editor sees them, and back: which values put a Box somewhere |
| `CanvasPaper` | the same | Which entities belong to an interface, and where its Canvases lie on the paper |
| `CanvasLinks` | the same | What is known about links without a window: what a click on something means, what a Canvas waits for |
| `BoxTools` | the same | What a click selects, what a handle does, guide lines, places in a row. No window |
| `InterfacePanel` | `Editor/Window/GameInterface` | The page, in one file each: `…Canvas` the mouse and the keys, `…Sheets` whole Canvases and folders, `…Links` the arrows, `…Look` what is drawn, `…Bar` the tools |
| `InterfaceDetails` | the same | What Details shows of it: numbers and anchors, in `InterfaceStyle.cpp` fill, stroke, effects and text, and in `InterfaceDetailsLinks.cpp` what a click opens |
| `OutlinerPanel` | `Editor/Window` | Both outliners: that of the world and that of the page |
| `InterfacePictures` | the same | The picture of all Canvases on the paper |

**How it is drawn.** A layout becomes one list of areas and letters, in the order in which they cover each other, and is one draw
call. The pixel shader works out how much of a pixel each of them covers, so edges, round corners, borders, shadows and what a
Box clips are smooth at every size and angle. Each letter is drawn once on the processor, from its outline and at the exact size
at which it is seen, and kept in a buffer for as long as it is used. An emoji is a letter there that has colors. Colors are blended in the display's own values, after
exposure and glow, so half-transparent white over black is the gray that drawing programs show (178).

**A section of the design in Details** is a method in `InterfaceStyle.cpp` that draws with `Rows` and says with `NumberOf`,
`ChoiceOf` or `DrawPaint` which field of which component it means. Multiple selection, `Esc` and the history come with those.
A field that is in the design is also named in `InterfaceDetails::FieldsOf`; any other gets a row below it by itself.

Tests: `Fonts`, `Emojis`, `InterfaceLayout`, `InterfacePlay`, `InputField`, `InterfaceCommands`, `CanvasPaper`, `BoxTools`, `InterfacePage`, `InterfaceSheets`,
`InterfaceLinks` and `InterfaceLooks` (the page with a mouse and keys), and with a graphics card `InterfacePictures` and the page's pictures in `Interface`.

## Speed

Release, 1920 x 1080, on 24 December 2026, on a GeForce RTX 5070 and a Ryzen 7 7800X3D. The first two lines are from
`TestStarter RenderTests --test-case="How long an interface takes" --no-skip`, the others from `UnitTests` with
`--test-case="How long*takes" --no-skip`:

| | Processor | Card |
|---|---|---|
| Ten panels with a border, a shadow and a text | up to 0.05 ms | 0.02 ms |
| 510 of them | 0.33 ms | 0.35 ms |
| To lay out 550 Boxes with texts, which is part of that | 0.17 ms | |
| To break a text of 86 letters into lines, once | 0.013 ms | |
| To draw a letter from its outline, once: 16, 48, 200 pixels high | 0.002, 0.005, 0.04 ms | |
| The same with a line around it | 0.006, 0.02, 0.3 ms | |
| To bring an emoji to its size, once: 16 to 72, 144 pixels high (28 December, while the computer had other work) | 0.14, 0.4 ms | |

A text that grows or shrinks smoothly has a new size in every frame, so all its letters are drawn again. For something that
pulses, that is only a few letters. An emoji takes as long as twenty of them.

## Limits

- No scrolling lists, no ready-made sliders. A slider is a Box, an Image and `Interface.FromPixels`.
- Input fields: no undo while typing, no keyboard on the screen for a gamepad, and what is composed with an input method, as for
  Chinese or Japanese, is seen only once it is finished. The arrows on the keypad do nothing in them.
- The pictures of the emojis have 72 pixels, and look soft where they are much larger. The editor's own text boxes show each part of a
  family beside the other, and hearts as letters; the page shows what the game does.
- One text has one font, one size and one color.
- The game is seen behind Canvases of three different sizes at once; those of a fourth have a plain background.
- One fill, one stroke, one shadow and one inner shadow for each Box. For more, lay Boxes over each other. No blur of what is behind.
- A component called `Screen` is a Canvas from before 25 December 2026. Scenes, prefabs and scripts that use that name still
  work, and are saved with the new name.
- An interface in the world, such as a sign that can be clicked, does not exist.
