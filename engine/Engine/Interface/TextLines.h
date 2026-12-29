#pragma once
// Where the letters of a text go: in lines, one after the other, with those that belong closer together closer
// together. Everything is in the units the text's size is given in, so its lines break at the same words however large
// it is shown.
#include "Engine/Interface/Font.h"
#include "Engine/Interface/InterfaceComponents.h"

#include <limits>
#include <memory>
#include <span>
#include <unordered_map>
#include <unordered_set>

namespace Engine
{

struct TextGlyph
{
	static constexpr uint32_t s_Emojis = ~0u; // In place of a Font: Glyph is the number of an emoji (Emojis.h).

	uint32_t Glyph = 0;
	uint32_t Font = 0; // In TextLines.Fonts.
	float X = 0;       // Where it begins, from the beginning of its line.
	uint32_t Byte = 0; // Which character of the text it is, by its first byte.
};

// Of the size of a text: an emoji is that large, with so much room at its left and right, and begins so far below the
// line that the letters stand on.
inline constexpr float s_EmojiMargin = 0.075f, s_EmojiDrop = 0.1f;

struct TextLine
{
	uint32_t First = 0; // Of the glyphs.
	uint32_t Count = 0;
	float Width = 0;
	float Baseline = 0; // On which its letters stand, from the top of the text.
};

struct TextStop // A place between signs (NextPlace in TextEditing.h), where one can be while the text is typed.
{
	uint32_t Byte = 0; // The sign behind it, or the end of the text.
	uint32_t Line = 0;
	float X = 0; // From the beginning of its line.
};

struct TextLines
{
	std::vector<std::shared_ptr<const Font>> Fonts;
	std::vector<TextGlyph> Glyphs;
	std::vector<TextLine> Lines;
	std::vector<TextStop> Stops; // If they were asked for: in the order of the text, one at least.
	vec2 Size{0.0f};

	// In front of that byte. Where a line is broken without a space there are two of them: the end of that line, and
	// the beginning of the next one.
	const TextStop& StopFor(size_t byte, bool isAtLineEnd = false) const;
};

struct TextLook // What of a Label decides where its letters go.
{
	float Size = 32;
	float LineHeight = 1.2f;
	float Spacing = 0;
	bool HasEvenDigits = false;
};

inline constexpr size_t s_LongestText = 20000; // Bytes. What is longer ends there.

// The first font that has a character is taken for it; if none has it, the first one's sign for that. There has to be
// one. Lines are no longer than `width` if there is a place in them where they can be broken.
TextLines SetText(std::string_view text, const TextLook& look, std::vector<std::shared_ptr<const Font>> fonts,
	float width = std::numeric_limits<float>::infinity(), bool hasStops = false);

// Remembers fonts and texts from one picture to the next. Assets keep one: assets.Kept<TextBook>().
class TextBook
{
public:
	static constexpr const char* s_KeptName = "TextBook";

	explicit TextBook(AssetView& assets)
		: m_Assets(assets)
	{
	}
	// `width`: what its Box has, for one that Wraps. Endless: as long as its lines are.
	std::shared_ptr<const TextLines> Get(const Label& label, float width);
	// Another text that looks like that. Its lines are broken at `width`, whether the Label Wraps or not.
	std::shared_ptr<const TextLines> Get(const Label& label, std::string_view text, float width, bool hasStops = false);
	// Inter if it has none, or one that cannot be read, which is said once in the log.
	std::shared_ptr<const Font> FontOf(AssetId id);

private:
	struct Entry
	{
		std::shared_ptr<const TextLines> Lines;
		uint64_t LastUse = 0;
	};
	void Refresh();
	void ForgetOldest();
	void Forget(uint64_t usedBefore);

	AssetView& m_Assets;
	uint64_t m_Revision = 0;
	uint64_t m_Uses = 0;
	uint64_t m_LastCleaned = 0;
	size_t m_Letters = 0; // In all of the texts, with their stops.
	std::unordered_map<AssetId, std::shared_ptr<const Font>> m_Fonts;
	std::unordered_map<uint64_t, Entry> m_Texts;
	std::unordered_set<AssetId> m_Complained;
};

} // namespace Engine
