#include "Engine/Network/OnlyThisComputer.h"

#include <cstddef>
#include <cstdlib>

namespace Engine
{

bool IsOnlyThisComputer()
{
#ifdef _MSC_VER
	size_t size = 0;
	return getenv_s(&size, nullptr, 0, s_OnlyHereVariable) == 0 && size > 0;
#else
	return std::getenv(s_OnlyHereVariable) != nullptr;
#endif
}

} // namespace Engine
