#include "Engine/Platform/Message.h"

#ifdef _WIN32
#include <windows.h>
#endif

namespace Engine
{

#ifdef _WIN32

namespace
{

// Some messages come from the system in another form than UTF-8. Letters that are lost are better than no message.
std::wstring Wide(const std::string& text)
{
	const int size = static_cast<int>(text.size());
	std::wstring wide(static_cast<size_t>(MultiByteToWideChar(CP_UTF8, 0, text.data(), size, nullptr, 0)), L' ');
	MultiByteToWideChar(CP_UTF8, 0, text.data(), size, wide.data(), static_cast<int>(wide.size()));
	return wide;
}

} // namespace

void TellInFront(const std::string& title, const std::string& text)
{
	MessageBoxW(nullptr, Wide(text).c_str(), Wide(title).c_str(), MB_OK | MB_ICONERROR);
}

void LeaveOwnConsole()
{
	DWORD others[2];
	if (GetConsoleProcessList(others, 2) == 1)
		FreeConsole();
}

#else

void TellInFront(const std::string&, const std::string&) {} // It stands on the program's error output as well.

void LeaveOwnConsole() {}

#endif

} // namespace Engine
