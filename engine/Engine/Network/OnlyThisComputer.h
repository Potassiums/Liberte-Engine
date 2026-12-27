#pragma once

namespace Engine
{

// With this environment variable nothing reaches another computer, or is reached by one. The tests set it, also for the
// programs that they start: nobody's network hears of them, Windows does not ask whether that is allowed, and no friend
// of whoever works here sees them play. Whatever opens a way to others keeps to it, that of a plugin too.
inline constexpr const char* s_OnlyHereVariable = "ENGINE_ONLY_THIS_COMPUTER";
bool IsOnlyThisComputer();

} // namespace Engine
