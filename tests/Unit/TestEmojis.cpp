#include "Engine/Assets/AssetDatabase.h"
#include "Engine/Core/Text.h"
#include "Engine/Interface/Emojis.h"
#include "Engine/Interface/TextEditing.h"
#include "Engine/Interface/TextLines.h"
#include "Engine/Render/GlyphStore.h"

#include <doctest/doctest.h>

#include <random>

using namespace Engine;

TEST_SUITE_BEGIN("Emojis");

namespace
{

constexpr const char *Thumb = "\U0001F44D", *Family = "\U0001F468\u200D\U0001F469\u200D\U0001F467",
					 *Crab = "\U0001F980", *Germany = "\U0001F1E9\U0001F1EA";

std::shared_ptr<const Font> Inter()
{
	static AssetDatabase s_Assets;
	static const std::shared_ptr<const Font> s_Font = TextBook(s_Assets).FontOf({});
	return s_Font;
}

TextLines Set(std::string_view text, float width = std::numeric_limits<float>::infinity(), TextLook look = {.Size = 20})
{
	return SetText(text, look, {Inter()}, width, true);
}

std::string Seen(std::string_view text, float width = std::numeric_limits<float>::infinity()) // "a(1f44d)", by line.
{
	const TextLines lines = Set(text, width);
	std::string out;
	for (const TextLine& line : lines.Lines)
	{
		if (&line != lines.Lines.data())
			out += '|';
		for (const TextGlyph& glyph : std::span(lines.Glyphs).subspan(line.First, line.Count))
			if (glyph.Font == TextGlyph::s_Emojis)
				out += "(" + EmojiText(glyph.Glyph) + ")";
			else
			{
				size_t at = glyph.Byte;
				if (glyph.Glyph == 0)
					out += '?';
				else
					AppendUtf8(out, NextCharacter(text, at));
			}
	}
	return out;
}

std::string In(const std::string& emoji)
{
	return "(" + emoji + ")";
}

} // namespace

TEST_CASE("Every emoji is there, is one sign, and is found by what stands for it")
{
	REQUIRE(EmojiCount() > 4000);
	for (uint32_t i = 0; i < EmojiCount(); i++)
	{
		const std::string text = EmojiText(i);
		CAPTURE(text);
		const Image picture = EmojiPicture(i);
		REQUIRE_EQ(picture.Width, 72u);
		REQUIRE_EQ(picture.Height, 72u);
		size_t seen = 0;
		for (size_t k = 3; k < picture.Pixels.size(); k += 4)
			seen += picture.Pixels[k] > 0;
		CHECK(seen > 100);

		CHECK_EQ(NextPlace(text, 0), text.size());
		size_t first = 0;
		const char32_t character = NextCharacter(text, first);
		CHECK((character < 0xe000 || character > 0xf8ff)); // Those are for pictures of a font's own.
		const std::string asPicture = text.substr(0, first) + "\uFE0F" + text.substr(first);
		for (const bool isInFont : {false, true})
		{
			const auto found = FindEmoji(asPicture, isInFont);
			REQUIRE(found);
			CHECK_EQ(found->Number, i);
			CHECK_EQ(found->Length, asPicture.size());
		}
		const auto plain = FindEmoji(text + "\uFE0F", false);
		REQUIRE(plain);
		CHECK_EQ(plain->Number, i);
		CHECK_EQ(plain->Length, text.size() + 3);
	}
}

TEST_CASE("What is a letter in a text stays one until it is said to be a picture")
{
	for (const char* letter : {"\u00A9", "\u2122", "\u2764", "\u2600", "\u2197", "1", "#"})
	{
		CAPTURE(letter);
		if (Inter()->GlyphOf(
				[&]
				{
					size_t at = 0;
					return NextCharacter(letter, at);
				}()) != 0)
			CHECK_EQ(Seen(letter), letter);
		if (std::string_view(letter).size() > 1)
			CHECK_EQ(Seen(letter + std::string("\uFE0F")), In(letter));
		else
			CHECK_EQ(Seen(letter + std::string("\uFE0F")), letter); // There is no picture of a digit alone,
	}
	CHECK_EQ(Seen("1\u20E3"), In("1\u20E3")); // but of its key, however it is written.
	CHECK_EQ(Seen("1\uFE0F\u20E3"), In("1\u20E3"));
	CHECK_EQ(Seen("\u2B1B\u2B1C"), In("\u2B1B") + In("\u2B1C")); // Both are pictures, though Inter has the second.
	REQUIRE(Inter()->GlyphOf(0x2b1c) != 0);
	CHECK_EQ(Seen("\u2B1C\uFE0E"), "\u2B1C");
	REQUIRE(Inter()->GlyphOf(0x2699) == 0);
	CHECK_EQ(Seen("\u2699"), In("\u2699")); // A letter by itself, but no font here has it.
	CHECK_EQ(Seen("\u2764\uFE0F\u200D\U0001F525"), In("\u2764\u200D\U0001F525"));
	CHECK_EQ(Seen("\uFE0F\u200D"), "");

	// A font of symbols has letters for many more.
	CHECK(FindEmoji("\U0001F980", true));
	CHECK_FALSE(FindEmoji("\U0001F980\uFE0E", true));
	CHECK_FALSE(FindEmoji("\U0001F5E1", true)); // A dagger, which Unicode calls a letter.
	CHECK(FindEmoji("\U0001F5E1\uFE0F", true));
	CHECK(FindEmoji("\U0001F5E1", false));
}

TEST_CASE("What has no picture of its own is seen in its parts, and is still one sign")
{
	const std::string x = "\U0001F1FD", d = "\U0001F1E9", e = "\U0001F1EA";
	CHECK_EQ(Seen(x + d + e), In(x) + In(d) + In(e)); // Not Germany: the first two belong together.
	CHECK_EQ(Set(x + d + e).Stops.size(), 3u);
	CHECK_EQ(Seen(Germany + e), In(Germany) + In(e));
	CHECK_EQ(Seen("\U0001F3F4\U000E0078\U000E0078\U000E007F!"), In("\U0001F3F4") + "!");
	const std::string unknown = std::string(Crab) + "\u200D" + Thumb + "\U0001F3FD";
	CHECK_EQ(Seen(unknown), In(Crab) + In(std::string(Thumb) + "\U0001F3FD"));
	CHECK_EQ(Set(unknown).Stops.size(), 2u);
}

TEST_CASE("An emoji is as wide as its text is high, and changes nothing around it")
{
	const TextLines plain = Set("ab"), with = Set("a" + std::string(Thumb) + "\U0001F3FD" + "b");
	REQUIRE_EQ(with.Glyphs.size(), 3u);
	CHECK(with.Glyphs[2].X - with.Glyphs[1].X == doctest::Approx(20 * 1.15));
	CHECK_EQ(with.Size.y, plain.Size.y);
	CHECK_EQ(with.Lines[0].Baseline, plain.Lines[0].Baseline);
	const TextLines apart = Set(std::string(Crab) + Crab + "a", 1e9f, {.Size = 20, .Spacing = 50});
	CHECK(apart.Glyphs[1].X == doctest::Approx(20 * 1.15 + 10));
	CHECK(apart.Glyphs[2].X == doctest::Approx(2 * (20 * 1.15 + 10)));
	CHECK(Set("1\u20E3"
			  "1",
			  1e9f, {.Size = 20, .HasEvenDigits = true})
			  .Stops[1]
			  .X == doctest::Approx(20 * 1.15));
}

TEST_CASE("Lines are broken beside emojis, but not in one and not between it and a mark")
{
	std::string many, lines;
	for (int i = 0; i < 10; i++)
	{
		many += Crab;
		lines += (i > 0 && i % 3 == 0 ? "|" : "") + In(Crab);
	}
	CHECK_EQ(Seen(many, 20 * 1.15f * 3.5f), lines);
	const std::string end = In(Crab) + "!";
	CHECK_EQ(Seen("Great" + std::string(Crab) + "!", 80), "Great|" + end);
	CHECK_EQ(Seen("Great " + std::string(Crab) + "!", 80), "Great|" + end);
	CHECK_EQ(Seen("Great (" + std::string(Crab) + ") now", 80), "Great|(" + In(Crab) + ")|now");
	CHECK_EQ(Seen(std::string(Crab) + "Great", 60), In(Crab) + "|Great");
	CHECK_FALSE(Seen(std::string(Crab) + "\u00A0" + "Great", 60).starts_with(In(Crab) + "|"));
	CHECK_EQ(Seen("Great \u00A1" + std::string(Crab) + "!", 80), "Great|\u00A1" + end);
	CHECK_EQ(Seen("Oh \u00AB\u202F" + std::string(Crab) + "\u202F\u00BB", 64),
		"Oh|\u00AB\u202F" + In(Crab) + "\u202F\u00BB");
	CHECK_EQ(Seen("Oh \u2039" + std::string(Crab) + "\u203A", 50), "Oh|\u2039" + In(Crab) + "\u203A");
	const std::string unknown = std::string(Crab) + "\u200D" + Crab;
	CHECK_EQ(Seen("x" + std::string(Crab) + "\u200D" + "ab", 1), "x|" + In(Crab) + "a|b");
	CHECK_EQ(Seen("a" + unknown + "b", 1), "a|" + In(Crab) + In(Crab) + "|b");
	CHECK_EQ(Seen("a" + std::string(Family) + "b", 1), "a|" + In(Family) + "|b");
}

TEST_CASE("Whatever is written, no place and no end of a line is inside of a sign")
{
	const char* const parts[] = {"\u200D", "\U0001F3FD", "\U0001F1E9", "\U0001F1EA", "\U000E0067", "\U000E007F",
		"\uFE0F", "\uFE0E", "\u20E3", "a", "1", " ", "\n", "!", "\u0301", "\U0001F468", "\U0001F469", "\u2764",
		"\u2B1C", "\U0001F3F4", "\u4E2D", "\u00A0"};
	std::mt19937 random(7);
	for (int run = 0; run < 1500; run++)
	{
		std::string text;
		for (uint32_t i = random() % 24; i > 0; i--)
			text += parts[random() % std::size(parts)];
		CAPTURE(text);
		const float width = float(random() % 120);
		const TextLines lines = Set(text, width);
		size_t place = 0;
		bool isGood = true;
		for (const TextStop& stop : lines.Stops)
		{
			while (place < stop.Byte)
				place = NextPlace(text, place);
			isGood = isGood && place == stop.Byte && stop.Line < lines.Lines.size();
		}
		CHECK(isGood);
		const auto signOf = [&](const TextGlyph& glyph) // By where it ends.
		{
			size_t end = 0;
			while (end <= glyph.Byte)
				end = NextPlace(text, end);
			return end;
		};
		for (size_t i = 1; i < lines.Lines.size(); i++)
		{
			const TextLine &above = lines.Lines[i - 1], &below = lines.Lines[i];
			if (above.Count > 0 && below.Count > 0)
				CHECK_NE(signOf(lines.Glyphs[above.First + above.Count - 1]), signOf(lines.Glyphs[below.First]));
		}
		CHECK_EQ(lines.Lines.size(), SetText(text, {.Size = 20}, {Inter()}, width).Lines.size());
	}
}

TEST_CASE("The store of letters keeps what is used as it is, letters and emojis alike")
{
	GlyphStore store;
	const std::shared_ptr<const Font> font = Inter();
	const uint32_t letter = font->GlyphOf(U'g'), crab = FindEmoji(Crab, false)->Number;
	const auto pixelsOf = [&](const GlyphOnCard& glyph, size_t each)
	{
		REQUIRE_EQ(glyph.First % 4, 0u);
		const std::span<const uint8_t> found =
			store.Pixels().subspan(glyph.First, size_t(glyph.Size.x) * glyph.Size.y * each);
		return std::vector(found.begin(), found.end());
	};
	const auto letterNow = [&](float size) { return pixelsOf(store.Get(font, letter, size), 1); };
	const auto emojiNow = [&](uint32_t side) { return pixelsOf(store.GetEmoji(crab, side), 4); };
	store.Begin();
	for (uint32_t i = 0; i < 60; i++) // In between, so that there is something to close up.
	{
		static_cast<void>(store.GetEmoji(i, 144));
		if (i % 20 == 0)
		{
			static_cast<void>(letterNow(17 + float(i)));
			static_cast<void>(emojiNow(21 + i));
		}
	}
	const std::vector<uint8_t> emoji = emojiNow(21), other = emojiNow(41), small = letterNow(17), large = letterNow(57);
	CHECK(emoji == Scaled(EmojiPicture(crab), 21, 21).Pixels);
	const auto isAsBefore = [&]
	{ return emojiNow(21) == emoji && emojiNow(41) == other && letterNow(17) == small && letterNow(57) == large; };
	for (uint64_t i = 0; i < GlyphStore::s_KeptPictures + 5;
		i++) // The others get old, and there is still room for them.
	{
		store.Begin();
		CHECK(isAsBefore());
	}
	for (uint32_t i = 60; i < 160; i++)
		static_cast<void>(store.GetEmoji(i, 144));
	const size_t before = store.Pixels().size();
	REQUIRE(before > GlyphStore::s_Plenty);
	store.Begin(); // Now there is none.
	CHECK(isAsBefore());
	CHECK(store.Pixels().size() < before * 7 / 10);
}

TEST_SUITE_END();
