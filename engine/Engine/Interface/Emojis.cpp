#include "Engine/Interface/Emojis.h"

#include "Engine/Core/Text.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <iterator>
#include <span>
#include <unordered_map>

#include "Embedded/Emojis.h"

namespace Engine
{

static_assert(std::endian::native == std::endian::little); // As the pictures are packed.

namespace
{

constexpr char32_t AsLetter = 0xfe0e, AsPicture = 0xfe0f;
constexpr size_t Longest = 9; // Characters of the longest one: two people who kiss, with the colors of their skins.

const std::unordered_map<std::u32string_view, uint32_t>& Numbers()
{
	static const auto numbers = []
	{
		std::unordered_map<std::u32string_view, uint32_t> found;
		found.reserve(EmojiCount());
		for (uint32_t i = 0; i < EmojiCount(); i++)
			found.emplace(Embedded::s_Emojis[i].Characters, i);
		return found;
	}();
	return numbers;
}

bool CanBeOne(char32_t first)
{
	return (first >= 0x203c && first < 0x3300) || (first >= 0x1f000 && first < 0x1fb00) || first == U'#' ||
		   first == U'*' || (first >= U'0' && first <= U'9') || first == 0xa9 || first == 0xae;
}

// Emoji_Presentation in Unicode 17. From 1f000 on nearly every emoji has it, so there the others are listed.
bool IsPictureByItself(char32_t character)
{
	using Range = std::pair<char32_t, char32_t>;
	constexpr Range Pictures[] = {{0x231a, 0x231b}, {0x23e9, 0x23ec}, {0x23f0, 0x23f0}, {0x23f3, 0x23f3},
		{0x25fd, 0x25fe}, {0x2614, 0x2615}, {0x2648, 0x2653}, {0x267f, 0x267f}, {0x2693, 0x2693}, {0x26a1, 0x26a1},
		{0x26aa, 0x26ab}, {0x26bd, 0x26be}, {0x26c4, 0x26c5}, {0x26ce, 0x26ce}, {0x26d4, 0x26d4}, {0x26ea, 0x26ea},
		{0x26f2, 0x26f3}, {0x26f5, 0x26f5}, {0x26fa, 0x26fa}, {0x26fd, 0x26fd}, {0x2705, 0x2705}, {0x270a, 0x270b},
		{0x2728, 0x2728}, {0x274c, 0x274c}, {0x274e, 0x274e}, {0x2753, 0x2755}, {0x2757, 0x2757}, {0x2795, 0x2797},
		{0x27b0, 0x27b0}, {0x27bf, 0x27bf}, {0x2b1b, 0x2b1c}, {0x2b50, 0x2b50}, {0x2b55, 0x2b55}};
	constexpr Range Letters[] = {{0x1f170, 0x1f171}, {0x1f17e, 0x1f17f}, {0x1f202, 0x1f202}, {0x1f237, 0x1f237},
		{0x1f321, 0x1f32c}, {0x1f336, 0x1f336}, {0x1f37d, 0x1f37d}, {0x1f396, 0x1f39f}, {0x1f3cb, 0x1f3ce},
		{0x1f3d4, 0x1f3df}, {0x1f3f3, 0x1f3f3}, {0x1f3f5, 0x1f3f7}, {0x1f43f, 0x1f43f}, {0x1f441, 0x1f441},
		{0x1f4fd, 0x1f4fd}, {0x1f549, 0x1f54a}, {0x1f56f, 0x1f579}, {0x1f587, 0x1f590}, {0x1f5a5, 0x1f5a8},
		{0x1f5b1, 0x1f5b2}, {0x1f5bc, 0x1f5c4}, {0x1f5d1, 0x1f5d3}, {0x1f5dc, 0x1f5fa}, {0x1f6cb, 0x1f6cb},
		{0x1f6cd, 0x1f6cf}, {0x1f6e0, 0x1f6e9}, {0x1f6f0, 0x1f6f3}};
	const bool isListed =
		std::ranges::any_of(character < 0x1f000 ? std::span<const Range>(Pictures) : std::span<const Range>(Letters),
			[&](const Range& range) { return character >= range.first && character <= range.second; });
	return isListed == (character < 0x1f000);
}

} // namespace

std::optional<FoundEmoji> FindEmoji(std::string_view sign, bool isInFont)
{
	std::array<char32_t, Longest> characters{};
	std::array<size_t, Longest> ends{}; // Where each of them does, in bytes.
	size_t count = 0;
	char32_t choice = 0; // What is said about the first one.
	for (size_t at = 0; at < sign.size();)
	{
		const char32_t character = NextCharacter(sign, at);
		if (count == 0 && !CanBeOne(character))
			return std::nullopt;
		if (character == AsLetter || character == AsPicture)
		{
			if (count == 1)
				choice = character;
			ends[count - 1] = at;
			continue;
		}
		if (count == Longest)
			break;
		characters[count] = character;
		ends[count++] = at;
	}
	for (; count > 0; count--)
	{
		if (count == 1 && choice != AsPicture && isInFont && (choice == AsLetter || !IsPictureByItself(characters[0])))
			break;
		if (const auto found = Numbers().find({characters.data(), count}); found != Numbers().end())
			return FoundEmoji{found->second, ends[count - 1]};
	}
	return std::nullopt;
}

uint32_t EmojiCount()
{
	return static_cast<uint32_t>(std::size(Embedded::s_Emojis)) - 1;
}

std::string EmojiText(uint32_t number)
{
	assert(number < EmojiCount());
	std::string text;
	for (const char32_t character : std::u32string_view(Embedded::s_Emojis[number].Characters))
		AppendUtf8(text, character);
	return text;
}

Image EmojiPicture(uint32_t number)
{
	assert(number < EmojiCount());
	const uint32_t first = Embedded::s_Emojis[number].First, end = Embedded::s_Emojis[number + 1].First;
	Result<Image> picture = DecodePng(std::as_bytes(std::span(Embedded::s_EmojiPictures).subspan(first, end - first)));
	assert(picture);
	return picture.Take();
}

} // namespace Engine
