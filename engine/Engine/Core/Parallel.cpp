#include "Engine/Core/Parallel.h"

#include <algorithm>
#include <atomic>
#include <thread>
#include <vector>

namespace Engine
{

void ForEachInParallel(size_t count, const std::function<void(size_t)>& function)
{
	// Not all there are: a game or the window goes on beside it.
	const size_t cores = std::max(std::thread::hardware_concurrency(), 2u);
	const size_t threads = std::min(count, std::clamp<size_t>(cores / 2, 1, 16));
	std::atomic<size_t> next = 0;
	const auto work = [&]
	{
		for (size_t i = next++; i < count; i = next++)
			function(i);
	};
	std::vector<std::jthread> others;
	others.reserve(threads);
	for (size_t i = 1; i < threads; i++)
		others.emplace_back(work);
	work();
}

} // namespace Engine
