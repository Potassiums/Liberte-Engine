#pragma once
// Work that is the same for many things and does not depend on one another.
#include <cstddef>
#include <functional>

namespace Engine
{

// Calls the function once for each number below `count`, on several threads at once and in no particular order, and
// comes back when all are done. The threads are kept and sleep in between, so a call costs no more than some 0.02 ms.
// It may be called from any thread, also by the function itself. The function must not throw.
void ForEachInParallel(size_t count, const std::function<void(size_t)>& function);

// The same for many small things, of which each thread takes a batch at a time: from `first` to before `end`, as many
// as `size`, only the last one has fewer. With no more than one batch no other thread is asked.
void ForEachBatchInParallel(size_t count, size_t size, const std::function<void(size_t first, size_t end)>& function);

} // namespace Engine
