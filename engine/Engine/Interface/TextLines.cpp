#include "Engine/Interface/TextLines.h"

#include "Engine/Assets/BuiltIn.h"
#include "Engine/Core/Log.h"
#include "Engine/Core/Text.h"
#include "Engine/Interface/Emojis.h"
#include "Engine/Interface/TextEditing.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <format>

namespace Engine
{

namespace
{

constexpr size_t s_MostLetters = 2'000'000; // About 30 MB.

size_t LettersOf(const TextLines& lines)
{
	return lines.Glyphs.size() + lines.Stops.size();
}

bool IsSpace(char32_t character)
{
	return character == U' ' || character == U'\t' || character == 0x200b || character == 0x3000 ||
		   (character >= 0x2000 && character <= 0x200a && character != 0x2007);
}

// Signs that say something about others and are nothing themselves.
bool IsUnseen(char32_t character)
{
	return (character < 32 && character != U'\t') || (character >= 0x7f && character < 0xa0) || character == 0xad ||
		   (character >= 0x200b && character <= 0x200f) || (character >= 0x202a && character <= 0x202e) ||
		   (character >= 0xfe00 && character <= 0xfe0f) || character == 0xfeff ||
		   (character >= 0xe0020 && character < 0xe0080);
}

// It does not leave the emoji beside it at the end of a line: marks, quotes and the spaces that are for that.
bool IsMark(char32_t character)
{
	constexpr char32_t Others[] = {0xa0, 0xa1, 0xab, 0xbb, 0xbf, 0x2026, 0x202f, 0x2039, 0x203a};
	const bool isLetter = (character >= U'0' && character <= U'9') || (character >= U'A' && character <= U'Z') ||
						  (character >= U'a' && character <= U'z');
	return (character > U' ' && character < 0x7f && !isLetter) || (character >= 0x2018 && character < 0x2020) ||
		   std::ranges::find(Others, character) != std::end(Others);
}

// Chinese and Japanese are written without spaces, and a line may end after nearly every sign.
bool IsLikeAWord(char32_t character)
{
	return (character >= 0x2e80 && character < 0xa000) || (character >= 0xf900 && character < 0xfb00) ||
		   (character >= 0xff00 && character < 0xff61) || (character >= 0x20000 && character < 0x32000);
}

struct Letter
{
	TextGlyph Glyph;
	uint32_t Sign = 0; // Where what is seen as one begins: a letter with its accents, a flag. No line is broken in it.
	char32_t Character = 0; // 0: an emoji.
	float Advance = 0;
	bool IsSpace = false;
	bool MayEndAfter = false;
};

} // namespace

const TextStop& TextLines::StopFor(size_t byte, bool isAtLineEnd) const
{
	// Some characters have none, because nothing is seen of them: in front of the next one is the same place.
	const auto first = std::ranges::lower_bound(Stops, byte, {}, &TextStop::Byte);
	if (first == Stops.end())
		return Stops.back();
	const auto next = std::next(first);
	return isAtLineEnd || next == Stops.end() || next->Byte != first->Byte ? *first : *next;
}

TextLines SetText(std::string_view text, const TextLook& look, std::vector<std::shared_ptr<const Font>> fonts,
	float width, bool hasStops)
{
	TextLines out;
	out.Fonts = std::move(fonts);
	const Font& first = *out.Fonts.front();
	const float height = look.LineHeight * look.Size, spacing = look.Spacing * look.Size / 100;
	const float toBaseline = (height + (first.Ascent() - first.Descent()) * look.Size) / 2;
	const auto endLine = [&](std::span<const Letter> letters, std::optional<size_t> end) // Where one can be behind it.
	{
		const auto number = static_cast<uint32_t>(out.Lines.size());
		TextLine line{static_cast<uint32_t>(out.Glyphs.size()), 0, 0, height * float(out.Lines.size()) + toBaseline};
		float x = 0;
		for (const Letter& letter : letters)
		{
			TextGlyph glyph = letter.Glyph;
			glyph.X = x;
			if (hasStops && (&letter == letters.data() || (&letter - 1)->Sign != letter.Sign))
				out.Stops.push_back({letter.Sign, number, x});
			// In the middle of the room that the widest digit needs.
			if (look.HasEvenDigits && letter.Character >= U'0' && letter.Character <= U'9')
			{
				const Font& font = *out.Fonts[glyph.Font];
				glyph.X += (font.DigitAdvance() - font.AdvanceOf(glyph.Glyph)) * look.Size / 2;
			}
			x += letter.Advance;
			if (!letter.IsSpace)
			{
				out.Glyphs.push_back(glyph);
				line.Width = x - spacing;
			}
		}
		if (hasStops && end)
			out.Stops.push_back({static_cast<uint32_t>(*end), number, x});
		line.Count = static_cast<uint32_t>(out.Glyphs.size()) - line.First;
		out.Lines.push_back(line);
		out.Size.x = std::max(out.Size.x, line.Width);
	};

	if (text.size() > s_LongestText)
		text = text.substr(0, PreviousPlace(text, s_LongestText + 1));
	std::vector<Letter> letters;
	const auto endParagraph = [&](size_t endByte)
	{
		size_t begin = 0;
		do
		{
			float x = 0;
			size_t end = begin, lastPlace = begin, sign = begin;
			for (; end < letters.size(); end++)
			{
				const Letter& letter = letters[end];
				if (letter.Sign != letters[sign].Sign)
					sign = end;
				if (!letter.IsSpace && sign > begin && x + letter.Advance - spacing > width * 1.00001f)
				{
					end = lastPlace > begin ? lastPlace : sign;
					break;
				}
				x += letter.Advance;
				if (letter.MayEndAfter)
					lastPlace = end + 1;
			}
			// The spaces at the end of a line reach out of it: one is behind the last word there, not behind them.
			std::optional<size_t> stop;
			if (end == letters.size())
				stop = endByte;
			else if (!letters[end - 1].IsSpace)
				stop = letters[end].Sign;
			endLine(std::span(letters).subspan(begin, end - begin), stop);
			begin = end;
		} while (begin < letters.size());
		letters.clear();
	};

	size_t sign = 0, signEnd = 0;
	for (size_t at = 0; at < text.size();)
	{
		const size_t byte = at;
		const char32_t character = NextCharacter(text, at);
		if (character == U'\n')
		{
			endParagraph(byte);
			continue;
		}
		if (byte >= signEnd)
		{
			// Nothing of ASCII belongs to the sign before it, and most of what is written is that.
			const auto isPlain = [&](size_t place) { return static_cast<uint8_t>(text[place]) < 0x80; };
			sign = byte;
			signEnd = isPlain(byte) && (at == text.size() || isPlain(at)) ? at : NextPlace(text, byte);
		}
		if (character != 0x200b && IsUnseen(character))
			continue;
		Letter letter{.Character = character, .IsSpace = IsSpace(character)};
		letter.Glyph.Byte = static_cast<uint32_t>(byte);
		letter.Sign = static_cast<uint32_t>(sign);
		const char32_t drawn = character == U'\t' || character == 0xa0 ? U' ' : character;
		for (uint32_t i = 0; i < out.Fonts.size() && letter.Glyph.Glyph == 0; i++)
			if (const uint32_t glyph = out.Fonts[i]->GlyphOf(drawn))
			{
				letter.Glyph.Glyph = glyph;
				letter.Glyph.Font = i;
			}
		const std::optional<FoundEmoji> emoji =
			signEnd - byte > 1 ? FindEmoji(text.substr(byte, signEnd - byte), letter.Glyph.Glyph != 0) : std::nullopt;
		if (emoji)
		{
			at = byte + emoji->Length;
			letter.Glyph.Glyph = emoji->Number;
			letter.Glyph.Font = TextGlyph::s_Emojis;
			letter.Character = 0;
			letter.Advance = (1 + s_EmojiMargin * 2) * look.Size + spacing;
			letter.MayEndAfter = true;
			if (!letters.empty())
			{
				Letter& before = letters.back();
				before.MayEndAfter = before.Sign != letter.Sign && (before.MayEndAfter || !IsMark(before.Character));
			}
			letters.push_back(letter);
			continue;
		}
		const Font& font = *out.Fonts[letter.Glyph.Font];
		letter.Advance = character == 0x200b ? 0 : font.AdvanceOf(letter.Glyph.Glyph) * look.Size + spacing;
		if (look.HasEvenDigits && character >= U'0' && character <= U'9')
			letter.Advance = font.DigitAdvance() * look.Size + spacing;
		if (character == U'\t')
			letter.Advance *= 4;
		letter.IsSpace |= character == 0xa0;
		letter.MayEndAfter =
			(letter.IsSpace && character != 0xa0) || character == U'-' || character == 0x2014 || IsLikeAWord(character);
		if (!letters.empty())
		{
			Letter& before = letters.back();
			if (IsLikeAWord(character))
				before.MayEndAfter = before.Character != 0xa0;
			else if (before.Character == 0 && IsMark(character))
				before.MayEndAfter = false;
			if (before.Sign == letter.Sign)
				before.MayEndAfter = false;
			if (before.Glyph.Font == letter.Glyph.Font)
				before.Advance += font.KerningOf(before.Glyph.Glyph, letter.Glyph.Glyph) * look.Size;
		}
		letters.push_back(letter);
	}
	endParagraph(text.size());
	out.Size.y = height * float(out.Lines.size());
	return out;
}

// --- the book ---

void TextBook::Refresh()
{
	if (const uint64_t revision = m_Assets.Revision(); revision != m_Revision)
	{
		m_Revision = revision;
		m_Fonts.clear();
		m_Texts.clear();
		m_Letters = 0;
		m_Complained.clear();
	}
}

void TextBook::Forget(uint64_t usedBefore)
{
	std::erase_if(m_Texts,
		[&](const auto& text)
		{
			const bool isOld = text.second.LastUse < usedBefore;
			if (isOld)
				m_Letters -= LettersOf(*text.second.Lines);
			return isOld;
		});
}

void TextBook::ForgetOldest()
{
	std::vector<std::pair<uint64_t, size_t>> uses;
	for (const auto& [key, entry] : m_Texts)
		uses.emplace_back(entry.LastUse, LettersOf(*entry.Lines));
	std::ranges::sort(uses);
	size_t left = m_Letters;
	uint64_t usedBefore = 0;
	for (const auto& [use, letters] : uses)
	{
		if (left <= s_MostLetters / 2)
			break;
		left -= letters;
		usedBefore = use + 1;
	}
	Forget(usedBefore);
}

std::shared_ptr<const Font> TextBook::FontOf(AssetId id)
{
	Refresh();
	if (!id)
		id = BuiltInFont("Inter");
	if (const auto found = m_Fonts.find(id); found != m_Fonts.end())
		return found->second;
	Result<std::shared_ptr<const Font>> font = m_Assets.Load<Font>(id);
	if (!font && m_Complained.insert(id).second)
		Log::Write(LogLevel::Warning, "Interface",
			std::format("a Font cannot be used, so Inter is used instead: {}", font.GetError().Describe()));
	const std::shared_ptr<const Font> loaded = font ? font.Take() : FontOf({});
	return m_Fonts[id] = loaded;
}

std::shared_ptr<const TextLines> TextBook::Get(const Label& label, float width)
{
	return Get(label, label.Text, label.Wraps ? width : std::numeric_limits<float>::infinity());
}

std::shared_ptr<const TextLines> TextBook::Get(const Label& label, std::string_view text, float width, bool hasStops)
{
	Refresh();
	const float shown = std::max(width, 1.0f);
	uint64_t key = HashText(text);
	for (const uint64_t part : {label.Font.Value, uint64_t(std::bit_cast<uint32_t>(label.Size)),
			 uint64_t(std::bit_cast<uint32_t>(label.LineHeight)), uint64_t(std::bit_cast<uint32_t>(label.Spacing)),
			 uint64_t(std::bit_cast<uint32_t>(shown)), uint64_t(label.HasEvenDigits), uint64_t(hasStops)})
		key = (key ^ part) * 0x9e3779b97f4a7c15ull ^ (key >> 29);

	Entry& entry = m_Texts[key];
	entry.LastUse = ++m_Uses;
	if (entry.Lines)
		return entry.Lines;
	std::vector<std::shared_ptr<const Font>> fonts = {FontOf(label.Font)};
	if (const std::shared_ptr<const Font> inter = FontOf({}); inter != fonts.front())
		fonts.push_back(inter);
	std::shared_ptr<const TextLines> lines = std::make_shared<const TextLines>(SetText(
		text, {label.Size, label.LineHeight, label.Spacing, label.HasEvenDigits}, std::move(fonts), shown, hasStops));
	entry.Lines = lines;
	m_Letters += LettersOf(*lines);
	// A number that counts is another text each time: what nobody has asked for in a long time goes.
	constexpr size_t Many = 2048;
	if (m_Texts.size() > Many && m_Uses > m_LastCleaned + Many)
	{
		Forget(m_Uses - std::min<uint64_t>(m_Uses, 4 * Many));
		m_LastCleaned = m_Uses;
	}
	if (m_Letters > s_MostLetters) // So is a long one that somebody types, with every key.
		ForgetOldest();
	return lines;
}

} // namespace Engine
