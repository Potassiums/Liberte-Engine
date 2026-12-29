#pragma once
// What happens to a text while somebody types it: where the next letter goes, what is selected, and what an InputField
// lets in. A place in a text is a number of bytes, and always lies in front of a whole sign or at the end.
#include "Engine/Interface/InterfaceComponents.h"

#include <string>
#include <string_view>
#include <utility>

namespace Engine
{

struct TextCaret
{
	size_t At = 0;     // Where the next letter goes.
	size_t Anchor = 0; // What lies between it and that is selected.

	bool HasSelection() const { return At != Anchor; }
	size_t First() const { return std::min(At, Anchor); }
	size_t Last() const { return std::max(At, Anchor); }
	void Put(size_t at, bool selects = false)
	{
		At = at;
		if (!selects)
			Anchor = at;
	}
	bool operator==(const TextCaret&) const = default;
};

// One sign further, or back. What is seen as one is one: a letter with its accents, a flag, a family of emojis.
size_t NextPlace(std::string_view text, size_t at);
size_t PreviousPlace(std::string_view text, size_t at);
size_t NextWord(std::string_view text, size_t at); // To where that begins.
size_t PreviousWord(std::string_view text, size_t at);
std::pair<size_t, size_t> WordAt(std::string_view text, size_t at); // From where to where.
size_t CountSigns(std::string_view text);
void KeepWithin(TextCaret& caret, std::string_view text); // In front of a whole character, or at the end.
// Somebody else has made `text` of `old`: it stays behind or in front of the letters that were beside it.
void FollowChange(TextCaret& caret, std::string_view old, std::string_view text);

// Puts it in place of what is selected, or as much of it as the field takes. False: it takes nothing of it.
bool Insert(std::string& text, TextCaret& caret, std::string_view typed, const InputField& field);
bool EraseSelected(std::string& text, TextCaret& caret); // False: nothing is selected.

// What is seen of a text in a field: dots of a password, and never a second line of one that has only one.
std::string ShownIn(const InputField& field, std::string_view text);
std::string InLinesOf(const InputField& field, std::string_view text);       // Without the dots: of the Placeholder.
size_t ToShown(const InputField& field, std::string_view text, size_t at);   // The same place in what is seen,
size_t FromShown(const InputField& field, std::string_view text, size_t at); // and back.

} // namespace Engine
