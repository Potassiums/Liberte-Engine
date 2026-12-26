#pragma once
// For a program that has a window and nothing else to say something with.
#include <string>

namespace Engine
{

// Why it cannot go on. Waits until the user has read it. Never to be called by what runs hidden: a test would wait for
// ever.
void TellInFront(const std::string& title, const std::string& text);
// Windows gives a console program a console also when it was started with a click. That one goes away again; one that
// it was started from stays.
void LeaveOwnConsole();

} // namespace Engine
