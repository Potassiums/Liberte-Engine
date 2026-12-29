#include "Editor/Window/EmojiFont.h"

#include "Engine/Core/Text.h"
#include "Engine/Interface/Emojis.h"
#include "Engine/Interface/TextLines.h"

#include <algorithm>
#include <cmath>

#include <imgui.h>
#include <imgui_internal.h>

namespace Engine::Editor::Ui
{

namespace
{

constexpr float InterHeight = 1.21f; // From the highest letter of Inter to the lowest, which is what a size is here.

// A glyph is a number above 0 here. Dear ImGui draws one for each character, so what joins several of them has one of
// no width instead of a question mark.
int UnseenGlyph()
{
	return static_cast<int>(EmojiCount()) + 1;
}

int GlyphOf(ImFontAtlas*, ImFontConfig*, ImWchar character)
{
	if (character == 0x200d || character == 0x20e3 || (character >= 0xfe00 && character < 0xfe10) ||
		(character >= 0xe0020 && character < 0xe0080))
		return UnseenGlyph();
	std::string text;
	AppendUtf8(text, character);
	const std::optional<FoundEmoji> emoji = FindEmoji(text, false);
	return emoji ? static_cast<int>(emoji->Number) + 1 : 0;
}

bool LoadGlyph(ImFontAtlas* atlas, ImFontConfig* source, ImFontBaked* baked, void*, int number, ImFontGlyph* glyph,
	float* onlyAdvance)
{
	const float size = baked->Size / InterHeight;
	const float advance = number == UnseenGlyph() ? 0 : (1 + s_EmojiMargin * 2) * size;
	if (onlyAdvance)
	{
		*onlyAdvance = advance;
		return true;
	}
	glyph->AdvanceX = advance;
	if (number == UnseenGlyph())
		return true;
	const float density = source->RasterizerDensity * baked->RasterizerDensity;
	const int side = std::max(static_cast<int>(size * density + 0.5f), 1);
	const ImFontAtlasRectId place = ImFontAtlasPackAddRect(atlas, side, side);
	if (place == ImFontAtlasRectId_Invalid)
		return false;
	const Image picture = Scaled(EmojiPicture(static_cast<uint32_t>(number) - 1), uint32_t(side), uint32_t(side));
	const float shown = float(side) / density;
	glyph->X0 = std::floor(s_EmojiMargin * size + 0.5f);
	glyph->X1 = glyph->X0 + shown;
	glyph->Y1 = std::floor(baked->Ascent + s_EmojiDrop * size + 0.5f);
	glyph->Y0 = glyph->Y1 - shown;
	glyph->Visible = true;
	glyph->Colored = true; // It keeps its colors, whatever the text has.
	glyph->PackId = place;
	ImFontAtlasBakedSetFontGlyphBitmap(atlas, baked, source, glyph, ImFontAtlasPackGetRect(atlas, place),
		picture.Pixels.data(), ImTextureFormat_RGBA32, side * 4);
	return true;
}

} // namespace

const ImFontLoader* EmojiFontLoader()
{
	static const ImFontLoader loader = []
	{
		ImFontLoader made;
		made.Name = "Emojis";
		made.FontSrcGetGlyphIndexFromCodepoint = GlyphOf;
		made.FontBakedLoadGlyph = LoadGlyph;
		return made;
	}();
	return &loader;
}

} // namespace Engine::Editor::Ui
