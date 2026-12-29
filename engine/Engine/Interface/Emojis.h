#pragma once
// The pictures of the emojis, which are inside the program: those of Twemoji, packed by cmake/EmbedEmojis.cmake. Which
// characters of a text stand for one of them, and what it looks like.
#include "Engine/Core/Image.h"

#include <optional>
#include <string>
#include <string_view>

namespace Engine
{

struct FoundEmoji
{
	uint32_t Number = 0;
	size_t Length = 0; // Of what stands for it, in bytes.
};

// The longest one that a sign of a text begins with (NextPlace in TextEditing.h). `isInFont`: there is a letter for its
// first character. Then only what is a picture by itself becomes one, or what U+FE0F makes one: not every heart.
std::optional<FoundEmoji> FindEmoji(std::string_view sign, bool isInFont);

uint32_t EmojiCount();
std::string EmojiText(uint32_t number); // What stands for it, without U+FE0F.
Image EmojiPicture(uint32_t number);    // 72 x 72.

} // namespace Engine
