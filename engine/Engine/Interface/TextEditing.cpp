#include "Engine/Interface/TextEditing.h"

#include "Engine/Core/Text.h"
#include "Engine/Interface/TextLines.h"

#include <algorithm>

namespace Engine
{

namespace
{

constexpr char32_t Joiner = 0x200d; // Makes one emoji of two.
constexpr std::string_view Dot = "\xe2\x80\xa2";

// It belongs to the sign before it: accents, the colour of a skin, what makes a picture of a letter.
bool IsAddition(char32_t character)
{
	return (character >= 0x300 && character < 0x370) || (character >= 0x1ab0 && character < 0x1b00) ||
		   (character >= 0x1dc0 && character < 0x1e00) || (character >= 0x20d0 && character < 0x2100) ||
		   (character >= 0xfe00 && character < 0xfe10) || (character >= 0xfe20 && character < 0xfe30) ||
		   (character >= 0x1f3fb && character < 0x1f400) || (character >= 0xe0020 && character < 0xe0080) ||
		   character == Joiner;
}

bool IsHalfFlag(char32_t character)
{
	return character >= 0x1f1e6 && character < 0x1f200;
}

char32_t CharacterAt(std::string_view text, size_t at) // 0: that is the end.
{
	return at < text.size() ? NextCharacter(text, at) : U'\0';
}

size_t CharacterBefore(std::string_view text, size_t at)
{
	do
		at--;
	while (at > 0 && (static_cast<uint8_t>(text[at]) & 0xc0) == 0x80);
	return at;
}

enum class SignKind : uint8_t
{
	Space,
	Mark,
	Letter
};
SignKind KindAt(std::string_view text, size_t at)
{
	const char32_t character = CharacterAt(text, at);
	if (character <= U' ' || character == 0xa0 || character == 0x3000 || (character >= 0x2000 && character < 0x200c))
		return SignKind::Space;
	const bool isLetter = character >= 0x80 || character == U'_' || (character >= U'0' && character <= U'9') ||
						  (character >= U'A' && character <= U'Z') || (character >= U'a' && character <= U'z');
	return isLetter ? SignKind::Letter : SignKind::Mark;
}

// What of it may be in the field, between what is there before and after it.
std::string Allowed(std::string_view typed, const InputField& field, std::string_view before, std::string_view after)
{
	std::string out;
	const bool isNumber = field.ContentType == InputContent::Integer || field.ContentType == InputContent::Decimal;
	const auto has = [&](char sign)
	{ return before.find(sign) != before.npos || after.find(sign) != after.npos || out.find(sign) != out.npos; };
	if (!field.IsMultiline) // Most of what is copied from a list or a table ends with one.
		while (typed.ends_with('\n') || typed.ends_with('\r'))
			typed.remove_suffix(1);
	for (size_t at = 0; at < typed.size();)
	{
		const size_t first = at;
		const char32_t character = NextCharacter(typed, at);
		if (isNumber)
		{
			const bool isFirst = before.empty() && out.empty();
			const bool isBeforeMinus = isFirst && after.starts_with('-');
			if (character >= U'0' && character <= U'9' && !isBeforeMinus)
				out += static_cast<char>(character);
			else if (character == U'-' && isFirst && !has('-'))
				out += '-';
			else if ((character == U'.' || character == U',') && field.ContentType == InputContent::Decimal &&
					 !has('.') && !isBeforeMinus)
				out += '.';
			continue;
		}
		if (character == U'\r' || character == U'\n')
		{
			if (character == U'\r' && at < typed.size() && typed[at] == '\n')
				at++;
			if (field.ContentType != InputContent::Alphanumeric)
				out += field.IsMultiline ? '\n' : ' ';
			continue;
		}
		if (field.ContentType == InputContent::Alphanumeric)
		{
			if (character < 0x80 && character != U'_' && KindAt(typed, first) == SignKind::Letter)
				out += static_cast<char>(character);
			continue;
		}
		if (character == U'\t')
			out += ' ';
		else if (character >= 32 && (character < 0x7f || character >= 0xa0))
			out += typed.substr(first, at - first);
	}
	return out;
}

} // namespace

size_t NextPlace(std::string_view text, size_t at)
{
	if (at >= text.size())
		return text.size();
	char32_t last = NextCharacter(text, at);
	if (last == U'\n')
		return at;
	if (IsHalfFlag(last) && IsHalfFlag(CharacterAt(text, at)))
		last = NextCharacter(text, at);
	while (
		at < text.size() && (IsAddition(CharacterAt(text, at)) || (last == Joiner && CharacterAt(text, at) != U'\n')))
		last = NextCharacter(text, at);
	return at;
}

size_t PreviousPlace(std::string_view text, size_t at)
{
	at = std::min(at, text.size());
	if (at == 0)
		return 0;
	// To where a sign begins for certain, and from there on again: half a flag does not say whether it is the first.
	size_t begin = CharacterBefore(text, at);
	while (begin > 0)
	{
		const size_t before = CharacterBefore(text, begin);
		const char32_t character = CharacterAt(text, begin), last = CharacterAt(text, before);
		if (!IsAddition(character) && last != Joiner && !(IsHalfFlag(character) && IsHalfFlag(last)))
			break;
		begin = before;
	}
	for (size_t next = NextPlace(text, begin); next < at; next = NextPlace(text, begin))
		begin = next;
	return begin;
}

size_t NextWord(std::string_view text, size_t at)
{
	if (at >= text.size())
		return text.size();
	for (const SignKind kind = KindAt(text, at);
		at < text.size() && kind != SignKind::Space && KindAt(text, at) == kind;)
		at = NextPlace(text, at);
	while (at < text.size() && KindAt(text, at) == SignKind::Space)
		at = NextPlace(text, at);
	return at;
}

size_t PreviousWord(std::string_view text, size_t at)
{
	at = std::min(at, text.size());
	size_t before = PreviousPlace(text, at);
	while (at > 0 && KindAt(text, before) == SignKind::Space)
	{
		at = before;
		before = PreviousPlace(text, at);
	}
	for (const SignKind kind = KindAt(text, before); at > 0 && KindAt(text, before) == kind;)
	{
		at = before;
		before = PreviousPlace(text, at);
	}
	return at;
}

std::pair<size_t, size_t> WordAt(std::string_view text, size_t at)
{
	if (text.empty())
		return {0, 0};
	size_t begin = std::min(at, text.size());
	if (begin == text.size() || text[begin] == '\n') // Behind the last sign of a line that one is meant.
		begin = begin == 0 || text[begin - 1] == '\n' ? begin : PreviousPlace(text, begin);
	size_t end = begin;
	const SignKind kind = KindAt(text, begin);
	const auto isSame = [&](size_t place) { return text[place] != '\n' && KindAt(text, place) == kind; };
	while (begin > 0 && isSame(PreviousPlace(text, begin)))
		begin = PreviousPlace(text, begin);
	while (end < text.size() && isSame(end))
		end = NextPlace(text, end);
	return {begin, end};
}

size_t CountSigns(std::string_view text)
{
	size_t count = 0;
	for (size_t at = 0; at < text.size(); at = NextPlace(text, at))
		count++;
	return count;
}

void KeepWithin(TextCaret& caret, std::string_view text)
{
	for (size_t* const place : {&caret.At, &caret.Anchor})
	{
		*place = std::min(*place, text.size());
		while (*place > 0 && *place < text.size() && (static_cast<uint8_t>(text[*place]) & 0xc0) == 0x80)
			--*place;
	}
}

void FollowChange(TextCaret& caret, std::string_view old, std::string_view text)
{
	// While somebody types a family of emojis in front of a letter, it is inside of a sign for a moment.
	const auto isWhole = [](std::string_view in, size_t at)
	{ return at >= in.size() || PreviousPlace(in, at + 1) == at; };
	for (size_t* const place : {&caret.At, &caret.Anchor})
	{
		const size_t at = std::min(*place, old.size());
		const std::string_view after = old.substr(at);
		if (!text.starts_with(old.substr(0, at)) && text.ends_with(after))
			*place = text.size() - after.size();
		if (isWhole(old, at) && !isWhole(text, *place))
			*place = NextPlace(text, PreviousPlace(text, *place + 1));
	}
	KeepWithin(caret, text);
}

bool Insert(std::string& text, TextCaret& caret, std::string_view typed, const InputField& field)
{
	KeepWithin(caret, text);
	const std::string good = RepairUtf8(typed), after = text.substr(caret.Last());
	std::string before = text.substr(0, caret.First());
	const size_t begin = before.size();
	const std::string more = Allowed(good, field, before, after);
	if (more.empty())
		return false;
	before += more;
	size_t end = before.size();
	if (field.MaxLength > 0) // Counted together with what is before it: an accent makes nothing longer.
	{
		const size_t others = CountSigns(after), most = static_cast<size_t>(field.MaxLength);
		end = 0;
		for (size_t count = others; count < most && end < before.size(); count++)
			end = NextPlace(before, end);
	}
	if (const size_t room = s_LongestText - std::min(s_LongestText, after.size()); end > room)
		end = PreviousPlace(before, room + 1);
	if (end <= begin)
		return false;
	before.resize(end);
	caret.Put(before.size());
	text = std::move(before) + after;
	return true;
}

bool EraseSelected(std::string& text, TextCaret& caret)
{
	if (!caret.HasSelection())
		return false;
	const size_t first = caret.First();
	text.erase(first, caret.Last() - first);
	caret.Put(first);
	return true;
}

std::string ShownIn(const InputField& field, std::string_view text)
{
	if (field.ContentType != InputContent::Password)
		return InLinesOf(field, text);
	std::string shown;
	for (size_t count = CountSigns(text); count > 0; count--)
		shown += Dot;
	return shown;
}

std::string InLinesOf(const InputField& field, std::string_view text)
{
	std::string lines(text);
	if (!field.IsMultiline)
		std::ranges::replace_if(lines, [](char c) { return c == '\n' || c == '\r'; }, ' ');
	return lines;
}

size_t ToShown(const InputField& field, std::string_view text, size_t at)
{
	return field.ContentType == InputContent::Password ? CountSigns(text.substr(0, at)) * Dot.size() : at;
}

size_t FromShown(const InputField& field, std::string_view text, size_t at)
{
	if (field.ContentType != InputContent::Password)
		return at;
	size_t place = 0;
	for (size_t left = at / Dot.size(); left > 0; left--)
		place = NextPlace(text, place);
	return place;
}

} // namespace Engine
