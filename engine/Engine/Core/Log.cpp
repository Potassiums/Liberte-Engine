#include "Engine/Core/Log.h"

#include "Engine/Core/File.h"
#include "Engine/Core/Text.h"

#include <chrono>
#include <cstdio>
#include <deque>
#include <fstream>
#include <mutex>

namespace Engine
{
namespace
{

struct LogState
{
	std::mutex Gate;
	std::deque<LogEntry> Entries;
	uint64_t Last = 0;
	bool Echo = true;
	std::ofstream File;
	size_t FileBytes = 0;
	std::chrono::steady_clock::time_point Start = std::chrono::steady_clock::now();
};

thread_local int s_Silences = 0;

LogState& State()
{
	// Never destroyed: threads and other static objects may still log while the program ends.
	static LogState* s_State = new LogState;
	return *s_State;
}

std::string LineOf(const LogEntry& entry)
{
	return std::format("[{:9.3f}] {:7} {}: {}\n", entry.Seconds, ToString(entry.Level), entry.Source, entry.Message);
}

void WriteToFile(LogState& state, const std::string& line)
{
	if (!state.File.is_open())
		return;
	state.FileBytes += line.size();
	const bool isFull = state.FileBytes > Log::MostBytesInFile;
	state.File << (isFull ? "This file has reached its maximum size, so nothing more is written.\n" : line)
			   << std::flush;
	if (isFull)
		state.File.close();
}

} // namespace

const char* ToString(LogLevel level)
{
	switch (level)
	{
	case LogLevel::Debug:
		return "Debug";
	case LogLevel::Info:
		return "Info";
	case LogLevel::Warning:
		return "Warning";
	case LogLevel::Error:
		return "Error";
	}
	return "";
}

namespace Log
{

void Write(LogLevel level, std::string_view source, std::string_view message)
{
	if (s_Silences > 0)
		return;
	LogState& state = State();
	const std::lock_guard lock(state.Gate);
	const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - state.Start).count();
	// What comes from Windows or a driver may be in any encoding, and whoever reads the log is not to stumble over it.
	state.Entries.push_back({++state.Last, level, seconds, RepairUtf8(source), RepairUtf8(message)});
	if (state.Entries.size() > MostEntries)
		state.Entries.pop_front();
	const std::string line = LineOf(state.Entries.back());
	if (state.Echo)
		std::fwrite(line.data(), 1, line.size(), stderr);
	WriteToFile(state, line);
}

Silence::Silence()
{
	s_Silences++;
}

Silence::~Silence()
{
	s_Silences--;
}

std::vector<LogEntry> ReadAfter(uint64_t after)
{
	LogState& state = State();
	const std::lock_guard lock(state.Gate);
	const uint64_t oldest = state.Last - state.Entries.size(); // The number before the first one that is kept.
	if (after >= state.Last)
		return {};
	const size_t skip = after > oldest ? size_t(after - oldest) : 0;
	return {state.Entries.begin() + ptrdiff_t(skip), state.Entries.end()};
}

uint64_t LastNumber()
{
	LogState& state = State();
	const std::lock_guard lock(state.Gate);
	return state.Last;
}

void SetEcho(bool echo)
{
	LogState& state = State();
	const std::lock_guard lock(state.Gate);
	state.Echo = echo;
}

Result<void> WriteTo(const std::filesystem::path& path)
{
	LogState& state = State();
	const std::lock_guard lock(state.Gate);
	state.File.close();
	if (path.empty())
		return {};
	std::error_code code;
	std::filesystem::create_directories(path.parent_path(), code);
	if (std::filesystem::exists(path, code))
	{
		const std::string name = PathToUtf8(path.stem()) + " before" + PathToUtf8(path.extension());
		std::filesystem::rename(path, path.parent_path() / PathFromUtf8(name), code);
		if (code)
			return Engine::Error{"cannot be created: " + code.message(), PathToUtf8(path)};
	}
	state.File.open(path, std::ios::binary);
	if (!state.File)
		return Engine::Error{"cannot be written", PathToUtf8(path)};
	state.FileBytes = 0;
	for (const LogEntry& entry : state.Entries)
		WriteToFile(state, LineOf(entry));
	return {};
}

} // namespace Log
} // namespace Engine
