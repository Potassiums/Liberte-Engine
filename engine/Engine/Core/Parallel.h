#pragma once
// Work that is the same for many things and does not depend on one another.
#include <cstddef>
#include <functional>

namespace Engine
{

// Calls the function once for each number below `count`, on several threads at once and in no particular order, and
// comes back when all are done. It starts its threads each time, which costs about as much as a tenth of a millisecond
// of work: not for less. The function must not throw.
void ForEachInParallel(size_t count, const std::function<void(size_t)>& function);

} // namespace Engine
