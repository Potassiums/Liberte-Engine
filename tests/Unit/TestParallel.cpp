#include "Engine/Core/Parallel.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <mutex>
#include <set>
#include <thread>
#include <vector>

using namespace Engine;

TEST_SUITE_BEGIN("Parallel");

TEST_CASE("Everything is done once, however much there is")
{
	for (const size_t count : {0, 1, 2, 7, 1000})
	{
		CAPTURE(count);
		std::vector<int> done(count);
		ForEachInParallel(count, [&](size_t i) { done[i]++; });
		CHECK(std::ranges::all_of(done, [](int times) { return times == 1; }));
	}
}

TEST_CASE("Batches are as large as asked and cover everything")
{
	std::vector<int> done(1000);
	std::mutex lock;
	std::set<size_t> sizes;
	ForEachBatchInParallel(done.size(), 300,
		[&](size_t first, size_t end)
		{
			for (size_t i = first; i < end; i++)
				done[i]++;
			const std::lock_guard held(lock);
			sizes.insert(end - first);
		});
	CHECK(std::ranges::all_of(done, [](int times) { return times == 1; }));
	CHECK_EQ(sizes, std::set<size_t>{100, 300});

	// One batch is not worth waking anybody.
	std::thread::id where;
	ForEachBatchInParallel(300, 300, [&](size_t, size_t) { where = std::this_thread::get_id(); });
	CHECK_EQ(where, std::this_thread::get_id());
	ForEachBatchInParallel(0, 300, [&](size_t, size_t) { FAIL("there is nothing to do"); });
}

TEST_CASE("The threads are kept")
{
	std::mutex lock;
	std::set<std::thread::id> threads;
	for (int round = 0; round < 200; round++)
		ForEachInParallel(64,
			[&](size_t)
			{
				const std::lock_guard held(lock);
				threads.insert(std::this_thread::get_id());
			});
	CHECK_LE(threads.size(), std::max<size_t>(std::thread::hardware_concurrency(), 2));
}

TEST_CASE("Work asks for work, and several ask at the same time")
{
	std::atomic<int> done = 0;
	const auto ask = [&]
	{
		for (int round = 0; round < 50; round++)
			ForEachInParallel(8, [&](size_t) { ForEachInParallel(8, [&](size_t) { done++; }); });
	};
	{
		std::vector<std::jthread> others;
		for (int i = 0; i < 4; i++)
			others.emplace_back(ask);
	}
	CHECK_EQ(done, 4 * 50 * 64);
}

TEST_SUITE_END();
