#include "Engine/Core/Parallel.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <condition_variable>
#include <exception>
#include <mutex>
#include <thread>
#include <vector>

namespace Engine
{

namespace
{

constexpr size_t MostThreads = 16;

// Each thread begins with a share of its own, the same one each time, and then helps the others with theirs. Work on
// the same things is mostly done in several steps, and so a thread finds in its cache what it had before: with 100,000
// sprites that saves up to a tenth.
struct Job
{
	struct Share
	{
		std::atomic<size_t> Next = 0;
		size_t End = 0;
		std::array<size_t, 6> Apart{}; // So that no two threads count in the same line of the cache.
	};

	const std::function<void(size_t)>& Function;
	const size_t Threads;
	std::array<Share, MostThreads> Shares;
	int Helpers = 0; // Threads that are in it besides the one that asked for it. Behind the lock.

	Job(const std::function<void(size_t)>& function, size_t count, size_t threads)
		: Function(function),
		  Threads(threads)
	{
		for (size_t i = 0; i < threads; i++)
		{
			Shares[i].Next = count * i / threads;
			Shares[i].End = count * (i + 1) / threads;
		}
	}
	bool HasMore() const
	{
		return std::any_of(Shares.begin(), Shares.begin() + static_cast<ptrdiff_t>(Threads),
			[](const Share& share) { return share.Next.load(std::memory_order_relaxed) < share.End; });
	}
	void Work(size_t thread)
	{
		for (size_t i = 0; i < Threads; i++)
		{
			Share& share = Shares[(thread + i) % Threads];
			for (size_t number = share.Next++; number < share.End; number = share.Next++)
				Function(number);
		}
	}
};

// The threads are there from the first call to the end of the program.
class Helpers
{
public:
	Helpers()
	{
		// Not all there are: a game or the window goes on beside it.
		const size_t cores = std::max(std::thread::hardware_concurrency(), 2u);
		const size_t threads = std::clamp<size_t>(cores / 2, 1, MostThreads);
		try
		{
			for (size_t i = 1; i < threads; i++)
				m_Threads.emplace_back([this, i] { Help(i); });
		}
		catch (const std::exception&)
		{
			// The system has no more of them. It works with any number, also with none.
		}
	}
	~Helpers()
	{
		{
			const std::lock_guard lock(m_Lock);
			m_IsOver = true;
		}
		m_Wake.notify_all();
	}
	Helpers(const Helpers&) = delete;
	Helpers& operator=(const Helpers&) = delete;

	void Run(size_t count, const std::function<void(size_t)>& function)
	{
		Job job(function, count, m_Threads.size() + 1);
		{
			const std::lock_guard lock(m_Lock);
			m_Jobs.push_back(&job);
		}
		if (count > m_Threads.size())
			m_Wake.notify_all();
		else
			for (size_t i = 1; i < count; i++)
				m_Wake.notify_one();
		// Whoever asks works as well, and so it gets done even if all the others are busy: one job may wait for another
		// that it asked for itself.
		job.Work(0);
		std::unique_lock lock(m_Lock);
		std::erase(m_Jobs, &job);
		m_Done.wait(lock, [&] { return job.Helpers == 0; });
	}

private:
	Job* FindJob() const
	{
		const auto found = std::ranges::find_if(m_Jobs, &Job::HasMore);
		return found == m_Jobs.end() ? nullptr : *found;
	}
	void Help(size_t thread)
	{
		std::unique_lock lock(m_Lock);
		while (true)
		{
			Job* job = nullptr;
			m_Wake.wait(lock, [&] { return m_IsOver || (job = FindJob()) != nullptr; });
			if (m_IsOver)
				return;
			job->Helpers++;
			lock.unlock();
			job->Work(thread);
			lock.lock();
			if (--job->Helpers == 0)
				m_Done.notify_all();
		}
	}

	std::mutex m_Lock;
	std::condition_variable m_Wake, m_Done;
	std::vector<Job*> m_Jobs;
	bool m_IsOver = false;
	std::vector<std::jthread> m_Threads; // The last, so that they are gone before the rest is.
};

} // namespace

void ForEachInParallel(size_t count, const std::function<void(size_t)>& function)
{
	if (count <= 1)
	{
		if (count == 1)
			function(0);
		return;
	}
	static Helpers helpers;
	helpers.Run(count, function);
}

void ForEachBatchInParallel(size_t count, size_t size, const std::function<void(size_t first, size_t end)>& function)
{
	ForEachInParallel(
		(count + size - 1) / size, [&](size_t batch) { function(batch * size, std::min(count, (batch + 1) * size)); });
}

} // namespace Engine
