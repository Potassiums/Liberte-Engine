#pragma once
#include <cstdlib>

namespace Tests
{

// Which function of the plugin Faulty throws. Empty: none.
inline void SetFault(const char* place)
{
#ifdef _WIN32
	_putenv_s("FAULTY_PLUGIN", place);
#else
	setenv("FAULTY_PLUGIN", place, 1);
#endif
}

} // namespace Tests
