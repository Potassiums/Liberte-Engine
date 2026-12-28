#pragma once
// Where a text goes that is copied, and comes from when it is pasted. A game that somebody sees has the system's
// (Window::SystemClipboard); one that nobody sees keeps its own, so that no test touches what a person has copied.
#include <string>

namespace Engine
{

class Clipboard
{
public:
	virtual ~Clipboard() = default;
	virtual std::string Read() { return m_Text; } // Empty as well if there is something else than a text.
	virtual void Write(const std::string& text) { m_Text = text; }

private:
	std::string m_Text;
};

} // namespace Engine
