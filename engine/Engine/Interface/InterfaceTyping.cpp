// The part of InterfacePlay that is about InputFields: what keys, letters and the mouse do to the text in one.
#include "Engine/Core/Text.h"
#include "Engine/Interface/InterfacePlay.h"
#include "Engine/Reflect/Value.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine
{

namespace
{

constexpr double FirstRepeat = 0.4, NextRepeat = 0.033; // Seconds until a key that is held goes on, and again.
constexpr double NextMark = 0.05;                       // While the mouse is held beside the field.
constexpr double SecondClick = 0.4;                     // So soon it has to come after the first one,
constexpr float SameSpot = 5;                           // and no more pixels away.

char32_t LetterOf(const InputEvent& event) // From a to z: for shortcuts, which follow what is printed on the keys.
{
	const char32_t printed =
		event.Character >= U'A' && event.Character <= U'Z' ? event.Character + 32 : event.Character;
	if (printed >= U'a' && printed <= U'z')
		return printed;
	// On keys with Greek or Russian letters they are where they are on a US keyboard.
	return event.Control <= InputControl::Z ? U'a' + static_cast<char32_t>(event.Control) : U'\0';
}

} // namespace

const BoxPlace* InterfacePlay::FieldPlaceOf(Entity entity) const
{
	const BoxPlace* const box = entity == Entity::None ? nullptr : Layout().Find(entity);
	return box && box->Field ? box : nullptr;
}

std::string* InterfacePlay::TypedText() const
{
	if (m_Typing.Field == Entity::None || !m_World.IsAlive(m_Typing.Field) || !m_World.Has<InputField>(m_Typing.Field))
		return nullptr;
	Label* const label = m_World.TryGet<Label>(m_Typing.Field);
	return label ? &label->Text : nullptr;
}

Entity InterfacePlay::Focused() const
{
	return TypedText() ? m_Typing.Field : Entity::None; // It may have been removed since the last step.
}

// --- beginning and ending ---

bool InterfacePlay::Focus(Entity field)
{
	m_IsOld = true; // A script may have shown it just now.
	const BoxPlace* const box = field != Entity::None && m_World.IsAlive(field) ? FieldPlaceOf(field) : nullptr;
	if (!box || !CanUse(*box))
		return false;
	BeginTyping(field);
	m_Typing.Caret = {TypedText()->size(), 0};
	m_Chosen = field;
	m_UsesKeys = true;
	return true;
}

void InterfacePlay::BeginTyping(Entity field)
{
	if (field == m_Typing.Field)
	{
		HaveMoved();
		return;
	}
	EndTyping(false);
	m_Typing.Field = field;
	m_Typing.Before = m_Typing.Known = *TypedText();
	m_Typing.OldKey = m_LastKey;
	HaveMoved();
}

void InterfacePlay::EndTyping(bool isUndone)
{
	if (m_Typing.Field == Entity::None)
		return;
	std::string* const text = TypedText();
	if (isUndone && text && *text != m_Typing.Before)
	{
		*text = m_Typing.Before;
		HaveChanged();
	}
	const Entity field = std::exchange(m_Typing, {}).Field;
	m_IsOld = true;
	if (m_Chosen == field && MenuNow() < 0) // Only in a menu something is chosen while the mouse is elsewhere.
		m_Chosen = Entity::None;
}

void InterfacePlay::Submit()
{
	if (const std::string* const text = TypedText(); text && !m_World.TryGet<InputField>(m_Typing.Field)->IsReadOnly)
		m_Typed.push_back({m_Typing.Field, *text, true});
	EndTyping(false);
}

void InterfacePlay::HaveMoved(bool keepsPlace)
{
	m_Typing.HasMoved = true;
	m_Typing.IsAtLineEnd = false; // Whoever goes there says so afterwards.
	m_Typing.Rested = 0;
	if (!keepsPlace)
		m_Typing.Goes.reset();
	m_IsOld = true;
}

void InterfacePlay::HaveChanged()
{
	const std::string& text = *TypedText();
	m_Typing.Known = text;
	// Whoever listens hears of it once in a step, however much was typed.
	if (!m_Typed.empty() && m_Typed.back().Field == m_Typing.Field && !m_Typed.back().IsSubmitted)
		m_Typed.back().Text = text;
	else
		m_Typed.push_back({m_Typing.Field, text, false});
	HaveMoved();
}

// --- letters ---

void InterfacePlay::TypeCharacter(char32_t character)
{
	std::string* const text = TypedText();
	if (!text || m_Typing.OldKey != InputControl::Count)
		return;
	TakeWritten();
	const InputField& field = *m_World.TryGet<InputField>(m_Typing.Field);
	std::string typed;
	AppendUtf8(typed, character);
	if (!field.IsReadOnly && Insert(*text, m_Typing.Caret, typed, field))
		HaveChanged();
}

Result<void> InterfacePlay::Type(std::string_view typed)
{
	std::string* const text = TypedText();
	if (!text)
		return Error{"no InputField has the focus: click one first"};
	TakeWritten();
	const InputField& field = *m_World.TryGet<InputField>(m_Typing.Field);
	const auto name = [&] { return std::format("'{}'", m_World.NameOf(m_Typing.Field)); };
	if (field.IsReadOnly)
		return Error{name() + " is read-only"};
	if (typed.empty())
	{
		if (EraseSelected(*text, m_Typing.Caret))
			HaveChanged();
		return {};
	}
	if (!Insert(*text, m_Typing.Caret, typed, field))
		return Error{std::format("{} accepts nothing of this text: its ContentType is {}{}", name(),
			ToJson(field.ContentType).AsString(),
			field.MaxLength > 0 ? std::format(", and it holds {} characters at most", field.MaxLength) : "")};
	HaveChanged();
	return {};
}

// --- keys ---

std::optional<bool> InterfacePlay::TypeKey(const InputEvent& event)
{
	if (!TypedText()) // It has been removed since the last step.
	{
		EndTyping(false);
		return {};
	}
	TakeWritten();
	const InputControl key = event.Control;
	const bool isInMenu = MenuNow() >= 0;
	if (isInMenu) // The mouse may be over something else.
		m_Chosen = m_Typing.Field;
	if (key >= InputControl::MouseLeft) // Of a gamepad.
	{
		if (!isInMenu)
			return {};
		if (key == InputControl::GamepadSouth)
			Submit();
		else if (key == InputControl::GamepadEast)
			EndTyping(true);
		else
			return {};
		return true;
	}
	if (key >= InputControl::F1 && key <= InputControl::F12)
		return false;
	const InputField& field = *m_World.TryGet<InputField>(m_Typing.Field);
	const bool isCommand = m_IsControlHeld && !m_IsAltHeld; // Both together are AltGr, which types.
	switch (key)
	{
	case InputControl::Escape:
		EndTyping(true);
		return true;
	case InputControl::Enter:
	case InputControl::KeypadEnter:
		if (!field.IsMultiline || isCommand || field.IsReadOnly)
			Submit();
		else if (Insert(*TypedText(), m_Typing.Caret, "\n", field))
			HaveChanged();
		return true;
	case InputControl::Tab:
		if (isInMenu)
			return {};
		GoToField(m_IsShiftHeld ? -1 : 1);
		return true;
	case InputControl::Up:
	case InputControl::Down:
		if (!field.IsMultiline && isInMenu)
			return {};
		[[fallthrough]];
	case InputControl::Left:
	case InputControl::Right:
	case InputControl::Backspace:
	case InputControl::Delete:
		m_Typing.Repeats = key;
		m_Typing.RepeatsAgain = FirstRepeat;
		[[fallthrough]];
	case InputControl::Home:
	case InputControl::End:
		DoKey(key);
		return true;
	default:
		if (isCommand)
			DoShortcut(LetterOf(event));
		return true;
	}
}

// Outside of a menu: to the next field of the same Canvas.
void InterfacePlay::GoToField(int by)
{
	std::vector<Entity> fields;
	const BoxPlace* const now = FieldPlaceOf(m_Typing.Field);
	for (const BoxPlace& box : Layout().Boxes)
		if (now && box.Field && box.Canvas == now->Canvas && CanUse(box))
			fields.push_back(box.Source);
	const auto at = std::ranges::find(fields, m_Typing.Field);
	if (at == fields.end() || fields.size() < 2)
		return;
	const size_t next = (static_cast<size_t>(at - fields.begin()) + (by > 0 ? 1 : fields.size() - 1)) % fields.size();
	Focus(fields[next]);
}

void InterfacePlay::DoKey(InputControl key)
{
	std::string* const text = TypedText();
	if (!text)
		return;
	const InputField& field = *m_World.TryGet<InputField>(m_Typing.Field);
	TextCaret& caret = m_Typing.Caret;
	KeepWithin(caret, *text);
	const bool isWord = m_IsControlHeld, selects = m_IsShiftHeld;
	// Where words are would tell something about a password.
	const bool isHidden = field.ContentType == InputContent::Password;
	const size_t back = !isWord ? PreviousPlace(*text, caret.At) : isHidden ? 0 : PreviousWord(*text, caret.At);
	const size_t on = !isWord ? NextPlace(*text, caret.At) : isHidden ? text->size() : NextWord(*text, caret.At);
	const TextStop* const end = !isWord && (key == InputControl::Home || key == InputControl::End)
									? LineEnd(key == InputControl::Home)
									: nullptr;
	switch (key)
	{
	case InputControl::Left:
		caret.Put(caret.HasSelection() && !selects && !isWord ? caret.First() : back, selects);
		break;
	case InputControl::Right:
		caret.Put(caret.HasSelection() && !selects && !isWord ? caret.Last() : on, selects);
		break;
	case InputControl::Up:
	case InputControl::Down:
		if (field.IsMultiline)
			MoveLine(key == InputControl::Up ? -1 : 1);
		return;
	case InputControl::Home:
		caret.Put(end ? PlaceOf(*end) : 0, selects);
		break;
	case InputControl::End:
		caret.Put(end ? PlaceOf(*end) : text->size(), selects);
		break;
	case InputControl::Backspace:
	case InputControl::Delete:
		if (field.IsReadOnly)
			return;
		if (!caret.HasSelection())
			caret.At = key == InputControl::Backspace ? back : on;
		if (EraseSelected(*text, caret))
			HaveChanged();
		return;
	default:
		return;
	}
	const bool isAtLineEnd = end && IsLineEnd(*end);
	HaveMoved();
	m_Typing.IsAtLineEnd = isAtLineEnd;
}

void InterfacePlay::DoShortcut(char32_t letter)
{
	std::string& text = *TypedText();
	const InputField& field = *m_World.TryGet<InputField>(m_Typing.Field);
	TextCaret& caret = m_Typing.Caret;
	KeepWithin(caret, text);
	if (letter == U'a')
	{
		caret = {text.size(), 0};
		HaveMoved();
	}
	else if ((letter == U'c' || letter == U'x') && caret.HasSelection() && field.ContentType != InputContent::Password)
	{
		m_Clipboard->Write(text.substr(caret.First(), caret.Last() - caret.First()));
		if (letter == U'x' && !field.IsReadOnly && EraseSelected(text, caret))
			HaveChanged();
	}
	else if (letter == U'v' && !field.IsReadOnly && Insert(text, caret, m_Clipboard->Read(), field))
		HaveChanged();
}

// --- lines ---

const TextStop* InterfacePlay::LineEnd(bool isFirst) const // Null: it is not seen.
{
	const BoxPlace* const box = FieldPlaceOf(m_Typing.Field);
	if (!box || !box->Field->Typed)
		return nullptr;
	const TextLines& lines = *box->Field->Typed;
	const size_t caret = ToShown(*box->Field->Component, *TypedText(), m_Typing.Caret.At);
	const uint32_t line = lines.StopFor(caret, m_Typing.IsAtLineEnd).Line;
	const auto [low, high] = std::ranges::equal_range(lines.Stops, line, {}, &TextStop::Line);
	return isFirst ? &*low : &*std::prev(high);
}

size_t InterfacePlay::PlaceOf(const TextStop& stop) const
{
	return FromShown(*m_World.TryGet<InputField>(m_Typing.Field), *TypedText(), stop.Byte);
}

bool InterfacePlay::IsLineEnd(const TextStop& stop) const
{
	return FieldPlaceOf(m_Typing.Field)->Field->Typed->StopFor(stop.Byte).Line != stop.Line;
}

void InterfacePlay::MoveLine(int by)
{
	const std::string& text = *TypedText();
	const BoxPlace* const box = FieldPlaceOf(m_Typing.Field);
	if (!box || !box->Field->Caret)
		return;
	const FieldPlace& place = *box->Field;
	const TextLines& lines = *place.Typed;
	const float height = lines.Size.y / float(lines.Lines.size());
	const float x = m_Typing.Goes.value_or(place.Caret->Low.x + place.Caret->Size.x / 2);
	const float y = place.Caret->Low.y + place.Caret->Size.y / 2 + height * float(by);
	const float top = box->BeginOf(lines, lines.Lines.front()).y - lines.Lines.front().Baseline;
	const TextStop* const stop = box->StopAt(box->Place(vec2(x, y)));
	const bool isOutside = !stop || y < top || y > top + lines.Size.y, isAtLineEnd = !isOutside && IsLineEnd(*stop);
	m_Typing.Caret.Put(!isOutside ? PlaceOf(*stop) : by < 0 ? 0 : text.size(), m_IsShiftHeld);
	m_Typing.Goes = x;
	HaveMoved(true);
	m_Typing.IsAtLineEnd = isAtLineEnd;
}

// --- the mouse ---

void InterfacePlay::ClickField(Entity field)
{
	const bool isAgain = m_LastClick.Field == field && m_Time - m_LastClick.Time < SecondClick &&
						 glm::distance(m_LastClick.At, m_Pointer) < SameSpot;
	m_LastClick = {field, m_Pointer, m_Time, isAgain ? m_LastClick.Count % 3 + 1 : 1, m_LastClick.Sign};
	const bool wasThere = m_Typing.Field == field;
	BeginTyping(field);
	const std::string& text = *TypedText();
	const bool isHidden = m_World.TryGet<InputField>(field)->ContentType == InputContent::Password;
	if (m_LastClick.Count == 1)
	{
		m_LastClick.Sign = SignAtPointer();
		MarkToPointer();
		if (!wasThere || !m_IsShiftHeld)
			m_Typing.Caret.Anchor = m_Typing.Caret.At;
		m_Typing.IsMarking = true;
		m_Typing.MarksAgain = NextMark;
		return;
	}
	TextCaret sign{m_LastClick.Sign, 0};
	KeepWithin(sign, text);
	const auto [first, last] =
		m_LastClick.Count == 2 && !isHidden ? WordAt(text, sign.At) : std::pair{size_t(0), text.size()};
	m_Typing.Caret = {last, first};
	HaveMoved();
}

size_t InterfacePlay::SignAtPointer() const
{
	const BoxPlace* const box = FieldPlaceOf(m_Typing.Field);
	const TextStop* const stop = box ? box->StopAt(m_Pointer, true) : nullptr;
	if (!stop)
		return 0;
	// Behind the end of a line that one is meant, and not what begins the next one.
	return IsLineEnd(*stop) ? PreviousPlace(*TypedText(), PlaceOf(*stop)) : PlaceOf(*stop);
}

// What lies between where the button was pressed and the mouse is selected.
void InterfacePlay::MarkToPointer()
{
	const std::string* const text = TypedText();
	const BoxPlace* const box = FieldPlaceOf(m_Typing.Field);
	const std::optional<FlatPlace> back = box ? box->Place.Inverse() : std::nullopt;
	if (!text || !back)
		return;
	// From beside the field it goes on by a letter or a line at a time.
	const FieldPlace& place = *box->Field;
	const float more = box->Writing->Size * 0.6f;
	const vec2 low = place.Room.Low, high = low + glm::max(place.Room.Size, vec2(0));
	const vec2 at = glm::clamp((*back)(m_Pointer), low - more, high + more);
	const TextStop* const stop = box->StopAt(box->Place(at));
	if (!stop)
		return;
	const size_t to = PlaceOf(*stop);
	const bool isAtLineEnd = IsLineEnd(*stop);
	if (to == m_Typing.Caret.At && isAtLineEnd == m_Typing.IsAtLineEnd)
		return;
	m_Typing.Caret.At = to;
	HaveMoved();
	m_Typing.IsAtLineEnd = isAtLineEnd;
}

// --- a step ---

void InterfacePlay::KeepCaretSeen()
{
	const BoxPlace* const box = FieldPlaceOf(m_Typing.Field);
	if (!box || !box->Field->Caret)
		return;
	const FieldPlace& place = *box->Field;
	const vec2 room = glm::max(place.Room.Size, vec2(0));
	const vec2 low = place.Caret->Low - place.Room.Low, high = low + place.Caret->Size;
	vec2 scroll = place.Scroll, most(0);
	const auto settle = [&](int axis, float size)
	{
		// Letters that are gone leave no room behind the last one while others are hidden in front.
		most[axis] = std::max(size - room[axis], 0.0f);
		// One that is larger than the room always begins at its edge, or it would go to and fro.
		if (m_Typing.HasMoved && (low[axis] < 0 || high[axis] - low[axis] > room[axis]))
			scroll[axis] += low[axis];
		else if (m_Typing.HasMoved && high[axis] > room[axis])
			scroll[axis] += high[axis] - room[axis];
		scroll[axis] = std::clamp(scroll[axis], 0.0f, most[axis]);
	};
	if (place.Component->IsMultiline)
	{
		scroll.x = 0; // Its lines are broken.
		settle(1, place.Typed->Size.y);
	}
	else
	{
		scroll.y = 0;
		settle(0, std::max(place.Typed->Size.x + place.Caret->Size.x, high.x + place.Scroll.x));
	}
	m_Typing.Scroll = scroll;
	m_Typing.HasMoved = false;
	m_IsOld = true;
}

void InterfacePlay::TakeWritten()
{
	const std::string* const text = TypedText();
	if (!text || *text == m_Typing.Known)
		return;
	if (m_Typing.Before == m_Typing.Known) // Else Esc would bring back what a player has sent and a script removed.
		m_Typing.Before = *text;
	FollowChange(m_Typing.Caret, m_Typing.Known, *text);
	m_Typing.Known = *text;
	HaveMoved();
}

void InterfacePlay::StepTyping()
{
	if (!TypedText())
		return;
	if (m_UsesKeys) // Nothing else is chosen by them meanwhile.
		m_Chosen = m_Typing.Field;
	m_Typing.Rested += m_SecondsPerStep;
	TakeWritten();
	if (m_Typing.Repeats != InputControl::Count)
	{
		m_Typing.RepeatsAgain -= m_SecondsPerStep;
		for (; m_Typing.RepeatsAgain <= 0 && TypedText(); m_Typing.RepeatsAgain += NextRepeat)
			DoKey(m_Typing.Repeats);
	}
	// A click in the Padding moves the text, and would select what comes under the mouse then.
	const bool hasMoved = glm::distance(m_Pointer, m_LastClick.At) >= SameSpot;
	if (m_Typing.IsMarking && hasMoved && (m_Typing.MarksAgain -= m_SecondsPerStep) <= 0)
	{
		m_Typing.MarksAgain = NextMark;
		MarkToPointer();
	}
	KeepCaretSeen();
}

} // namespace Engine
