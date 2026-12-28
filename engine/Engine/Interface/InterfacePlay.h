#pragma once
// The interface of a game that is played: what the mouse is over, which button is chosen, held down or was clicked, and
// which Canvases that opened.
//
// It sees every event before the game's actions do and keeps those that are for it. Which button the mouse is over is
// decided by where they lay in the last step, because that is what the player saw.
//
// An InputField is chosen like a button. Once somebody types into it, it keeps the whole keyboard from the game, except
// for F1 to F12. That is in InterfaceTyping.cpp.
#include "Engine/Input/Clipboard.h"
#include "Engine/Input/InputEvent.h"
#include "Engine/Interface/InterfaceLayout.h"
#include "Engine/Interface/TextEditing.h"

namespace Engine
{

class InterfacePlay
{
public:
	static constexpr vec2 UsualPixels = vec2(1280, 720);

	// The world and the assets have to be there for as long as this is.
	InterfacePlay(World& world, AssetView& assets, double secondsPerStep);

	// How large the picture is that the player sees. Whoever shows it says so.
	void SetPixels(vec2 pixels);
	vec2 Pixels() const { return m_Pixels; }

	// True: it was for the interface, and is not for the game.
	bool Push(const InputEvent& event);
	void ReleaseDevice(int device);
	// What was clicked since the last step is what Clicks says from now on.
	void Step();

	// In the order in which that happened. They may be gone by now.
	std::span<const Entity> Clicks() const { return m_Clicks; }
	bool WasClicked(Entity button) const;
	Entity Chosen() const { return m_Chosen; }             // None: no button or field is.
	Entity Held() const { return m_Held; }                 // Pressed and not let go yet.
	bool IsPointerOver() const { return m_IsPointerOver; } // Something that keeps the mouse from the game.
	bool IsMenuOpen() const { return MenuNow() >= 0; }     // The mouse is for that, and has to be seen.
	bool Choose(Entity button);                            // None: none. False: that is no button that can be seen.
	// As if somebody had clicked it. An error if nobody could. A field is typed into from then on.
	Result<void> Click(Entity button);
	// A link has opened a menu (CanvasLink), or a Pause Menu is open. Esc, or the right button of a gamepad, closes the
	// last one.
	bool CanGoBack() const;
	// It would close a menu, open the Pause Menu or end the typing.
	bool TakesEscape() const { return m_Typing.Field != Entity::None || CanGoBack() || CanPause(); }
	// A Pause Menu is open, or in its place a menu that it has opened: the game stands still. As of the last step.
	bool IsPaused() const { return m_IsPaused; }
	bool IsOnMenu(Entity entity) const; // On one that is shown. Its scripts go on while the game stands still.

	struct FieldNews // What a player has done to an InputField.
	{
		Entity Field = Entity::None;
		std::string Text;         // That was in it then.
		bool IsSubmitted = false; // With Enter. Else it was changed.
	};
	// False: that is no field that can be seen and typed into. All of its text is selected then.
	bool Focus(Entity field);
	void Unfocus() { EndTyping(false); }                       // What was typed stays.
	Entity Focused() const;                                    // None: nobody types.
	std::span<const FieldNews> News() const { return m_News; } // As with Clicks.
	Result<void> Type(std::string_view text);        // As if somebody had pasted it. An error if nothing of it fits.
	bool IsOverText() const { return m_IsOverText; } // The mouse is over a field: it is shown as a line.
	// While a game turns the view with the mouse nobody sees where the pointer is, and it can click nothing. Whoever
	// shows the game says so.
	void HidePointer(bool isHidden) { m_IsPointerHidden = isHidden; }
	// It has to be there for as long as this is.
	void UseClipboard(Clipboard& clipboard) { m_Clipboard = &clipboard; }

	// Where everything lies now, or would on a picture of another size.
	const InterfaceLayout& Layout() const;
	InterfaceLayout LayOutFor(vec2 pixels) const;

private:
	enum class Way : uint8_t
	{
		None,
		Left,
		Right,
		Up,
		Down,
		Next,
		Previous,
	};

	struct Opened // By a link or, if it is a Pause Menu, by whatever else, and not closed yet.
	{
		Entity From = Entity::None; // None: from the game itself.
		Entity To = Entity::None;
		Entity By = Entity::None;
		bool HidesFrom = false;
		int Layer = 0; // It had before.
	};

	struct Typing
	{
		Entity Field = Entity::None; // None: nobody types.
		TextCaret Caret;
		bool IsAtLineEnd = false; // As in FieldEdit.
		vec2 Scroll{0.0f};
		std::string Before;        // What Esc brings back.
		std::string Known;         // As of the last step: a script may have written something else.
		bool HasMoved = false;     // The caret has to be seen.
		double Rested = 0;         // Seconds since the last thing that happened. The caret blinks meanwhile.
		std::optional<float> Goes; // Up and down along this place of the lines, in units of the Canvas.
		// The key whose letters still come although it was pressed for something else: to begin this.
		InputControl OldKey = InputControl::Count;
		InputControl Repeats = InputControl::Count; // It is held.
		double RepeatsAgain = 0;
		bool IsMarking = false; // With the mouse.
		double MarksAgain = 0;
	};
	struct LastClick // Of the left button, on a field.
	{
		Entity Field = Entity::None;
		vec2 At{0.0f};
		double Time = -1;
		int Count = 0;
		size_t Sign = 0; // The one that was under the mouse at the first click. The text may have moved since then.
	};

	// Buttons and fields: a click or Enter would do something.
	bool CanUse(const BoxPlace& box) const;
	const BoxPlace* FieldPlaceOf(Entity entity) const; // Null: it is no InputField, or is not there.
	int MenuNow() const; // The Canvas on top that is a menu, by its place in the layout. -1: there is none.
	void FindPointer(vec2 pointer);
	void Go(Way way);
	void GoOn(Way way, bool isKeyboard); // The same, and begins to type if that leads to a field.
	bool PushKey(const InputEvent& event);
	void LetGo(bool isClick);
	void Forget(); // What is gone or cannot be pressed any more.
	void Fade();
	const BoxPlace* First(uint32_t canvas) const;
	Canvas* CanvasOf(Entity entity) const; // Null: it has none, or is gone.
	void FollowLink(Entity button);
	void GoBack();
	void ForgetClosed(); // What somebody else has hidden is not open any more.
	void PutAbove(Entity canvas, Entity other);
	bool IsPauseMenu(Entity entity) const;
	bool HasPaused() const; // One is open, also if a menu that it has opened is shown in its place.
	bool CanPause() const;  // There is one, and no menu is open.
	void Pause();
	void FindPause(); // One that somebody else has shown is open as well.

	void BeginTyping(Entity field);
	void EndTyping(bool isUndone);
	std::string* TypedText() const;                       // Null: nobody types.
	std::optional<bool> TypeKey(const InputEvent& event); // Kept from the game or not. Nothing: it is for the menu.
	void DoKey(InputControl key);                         // Moves the caret, or removes something.
	void DoShortcut(char32_t letter);
	void TypeCharacter(char32_t character);
	void MoveLine(int by);
	void GoToField(int by);
	const TextStop* LineEnd(bool isFirst) const;
	size_t PlaceOf(const TextStop& stop) const; // In the text, of a stop of what is seen.
	bool IsLineEnd(const TextStop& stop) const; // It is, and not the beginning of the next line as well.
	size_t SignAtPointer() const;
	void Submit();
	void HaveMoved(bool keepsPlace = false);
	void HaveChanged();
	void ClickField(Entity field);
	void MarkToPointer();
	void KeepCaretSeen();
	void StepTyping();
	void TakeWritten(); // What a script has written into the field since the last key.

	World& m_World;
	TextBook& m_Texts;
	double m_SecondsPerStep;
	vec2 m_Pixels = UsualPixels;
	vec2 m_Pointer{-1.0f};
	mutable InterfaceLayout m_Layout;
	mutable bool m_IsOld = true;
	mutable uint64_t m_Revision = 0; // Of the world, when it was laid out: the layout points at components.

	Entity m_Chosen = Entity::None;
	Entity m_Held = Entity::None;
	InputControl m_HeldBy = InputControl::Count;
	int m_HeldDevice = 0, m_GoingDevice = 0;
	bool m_IsPointerOver = false;
	bool m_IsPointerHidden = false;
	Entity m_Under = Entity::None; // What is seen where the mouse is, also while keys have chosen something else.
	bool m_UsesKeys = false;       // They, or a gamepad, were used later than the mouse.
	bool m_HasPointer = false;
	Entity m_LastMenu = Entity::None;
	Way m_Going = Way::None; // An arrow or the stick is held.
	InputControl m_GoingBy = InputControl::Count;
	double m_GoesAgain = 0; // Seconds until it goes on.
	struct Stick
	{
		vec2 Now{0.0f}, InGame{0.0f};
	};
	std::unordered_map<int, Stick> m_Sticks;
	bool m_IsShiftHeld = false, m_IsControlHeld = false, m_IsAltHeld = false;
	InputControl m_LastKey = InputControl::Count; // Of those that are held.
	bool m_IsOverText = false;
	double m_Time = 0; // Seconds, of the steps.
	Typing m_Typing;
	LastClick m_LastClick;
	std::vector<FieldNews> m_Typed, m_News;
	Clipboard m_OwnClipboard;
	Clipboard* m_Clipboard = &m_OwnClipboard;
	std::unordered_map<Entity, ButtonLook> m_Looks;
	std::vector<Entity> m_Clicked, m_Clicks;
	std::vector<Opened> m_Opened; // The last one at the end.
	bool m_WantsBack = false;
	bool m_WantsPause = false;
	bool m_IsPaused = false;
	Entity m_Returned = Entity::None; // What had opened the Canvas that was closed just now.
	std::vector<std::pair<int, InputControl>> m_Taken;
};

} // namespace Engine
