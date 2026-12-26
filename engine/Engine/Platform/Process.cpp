#include "Engine/Platform/Process.h"

#include "Engine/Core/File.h"

#include <cstdio>
#include <format>
#include <thread>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#else
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstring>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;
#endif

namespace Engine
{

namespace
{

Error TookTooLong(const std::filesystem::path& program, double seconds)
{
	return {std::format("did not end within {} seconds and was stopped", seconds), PathToUtf8(program)};
}

#ifdef _WIN32

// As CommandLineToArgvW takes it apart again.
void AppendArgument(std::wstring& line, const std::wstring& argument)
{
	line += L" \"";
	size_t slashes = 0;
	for (const wchar_t letter : argument)
	{
		if (letter == L'"')
			line.append(slashes + 1, L'\\');
		slashes = letter == L'\\' ? slashes + 1 : 0;
		line += letter;
	}
	line.append(slashes, L'\\');
	line += L'"';
}

struct Pipe
{
	HANDLE Read = nullptr, Write = nullptr;

	Pipe()
	{
		SECURITY_ATTRIBUTES inherited{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
		if (CreatePipe(&Read, &Write, &inherited, 0))
			SetHandleInformation(Read, HANDLE_FLAG_INHERIT, 0);
	}
	~Pipe()
	{
		CloseWrite();
		if (Read)
			CloseHandle(Read);
	}
	Pipe(const Pipe&) = delete;
	Pipe& operator=(const Pipe&) = delete;
	void CloseWrite()
	{
		if (Write)
			CloseHandle(std::exchange(Write, nullptr));
	}
	void ReadAll(std::string& text) const
	{
		char buffer[4096];
		for (DWORD count = 0; ::ReadFile(Read, buffer, sizeof(buffer), &count, nullptr) && count > 0;)
			text.append(buffer, count);
	}
};

#else

struct Pipe
{
	int Ends[2] = {-1, -1};

	Pipe()
	{
		if (pipe(Ends) != 0)
			Ends[0] = Ends[1] = -1;
	}
	~Pipe()
	{
		CloseWrite();
		if (Ends[0] >= 0)
			close(Ends[0]);
	}
	Pipe(const Pipe&) = delete;
	Pipe& operator=(const Pipe&) = delete;
	void CloseWrite()
	{
		if (Ends[1] >= 0)
			close(std::exchange(Ends[1], -1));
	}
	void ReadAll(std::string& text) const
	{
		char buffer[4096];
		while (true)
		{
			const ssize_t count = read(Ends[0], buffer, sizeof(buffer));
			if (count > 0)
				text.append(buffer, static_cast<size_t>(count));
			else if (count == 0 || errno != EINTR)
				return;
		}
	}
};

#endif

} // namespace

#ifdef _WIN32

Result<ProgramEnd> RunToEnd(
	const std::filesystem::path& program, const std::vector<std::string>& arguments, double mostSeconds)
{
	std::wstring line = L"\"" + program.wstring() + L"\"";
	for (const std::string& argument : arguments)
		AppendArgument(line, PathFromUtf8(argument).wstring());
	Pipe output, errors;
	// Only these two: whoever talks to this program through its own would otherwise wait for that one as well.
	HANDLE given[] = {output.Write, errors.Write};
	SIZE_T size = 0;
	InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
	std::vector<std::byte> memory(size);
	const auto list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(memory.data());
	const bool hasList =
		InitializeProcThreadAttributeList(list, 1, 0, &size) &&
		UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, given, sizeof(given), nullptr, nullptr);
	STARTUPINFOEXW startup{};
	startup.StartupInfo.cb = sizeof(startup);
	startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
	startup.StartupInfo.hStdOutput = output.Write;
	startup.StartupInfo.hStdError = errors.Write;
	startup.lpAttributeList = list;
	PROCESS_INFORMATION process{};
	const BOOL isStarted = hasList && CreateProcessW(program.c_str(), line.data(), nullptr, nullptr, TRUE,
										  CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT, nullptr, nullptr,
										  &startup.StartupInfo, &process);
	const DWORD problem = GetLastError();
	if (hasList)
		DeleteProcThreadAttributeList(list);
	if (!isStarted)
		return Error{
			"cannot be started: " + std::system_category().message(static_cast<int>(problem)), PathToUtf8(program)};
	CloseHandle(process.hThread);
	output.CloseWrite();
	errors.CloseWrite();
	ProgramEnd end;
	DWORD code = 0;
	bool hasEnded = false;
	{
		const std::jthread first([&] { output.ReadAll(end.Output); }), second([&] { errors.ReadAll(end.Errors); });
		hasEnded = WaitForSingleObject(process.hProcess, static_cast<DWORD>(mostSeconds * 1000)) == WAIT_OBJECT_0;
		if (!hasEnded)
		{
			TerminateProcess(process.hProcess, 1);
			WaitForSingleObject(process.hProcess, 10'000); // Until then its files cannot be deleted.
		}
	}
	GetExitCodeProcess(process.hProcess, &code);
	CloseHandle(process.hProcess);
	if (!hasEnded)
		return TookTooLong(program, mostSeconds);
	end.Code = static_cast<int>(code);
	return end;
}

#else

Result<ProgramEnd> RunToEnd(
	const std::filesystem::path& program, const std::vector<std::string>& arguments, double mostSeconds)
{
	std::vector<std::string> words = {program.string()};
	words.insert(words.end(), arguments.begin(), arguments.end());
	std::vector<char*> given;
	for (std::string& word : words)
		given.push_back(word.data());
	given.push_back(nullptr);
	Pipe output, errors;
	posix_spawn_file_actions_t actions;
	posix_spawn_file_actions_init(&actions);
	posix_spawn_file_actions_adddup2(&actions, output.Ends[1], 1);
	posix_spawn_file_actions_adddup2(&actions, errors.Ends[1], 2);
	for (const int end : {output.Ends[0], output.Ends[1], errors.Ends[0], errors.Ends[1]})
		posix_spawn_file_actions_addclose(&actions, end);
	pid_t process = 0;
	const int problem = posix_spawn(&process, program.c_str(), &actions, nullptr, given.data(), environ);
	posix_spawn_file_actions_destroy(&actions);
	if (problem != 0)
		return Error{std::string("cannot be started: ") + std::strerror(problem), PathToUtf8(program)};
	output.CloseWrite();
	errors.CloseWrite();
	ProgramEnd end;
	int status = 0;
	bool hasEnded = false;
	{
		std::thread first([&] { output.ReadAll(end.Output); }), second([&] { errors.ReadAll(end.Errors); });
		const auto last = std::chrono::steady_clock::now() + std::chrono::duration<double>(mostSeconds);
		while (!(hasEnded = waitpid(process, &status, WNOHANG) == process) && std::chrono::steady_clock::now() < last)
			std::this_thread::sleep_for(std::chrono::milliseconds(5));
		if (!hasEnded)
		{
			kill(process, SIGKILL);
			waitpid(process, &status, 0);
		}
		first.join();
		second.join();
	}
	if (!hasEnded)
		return TookTooLong(program, mostSeconds);
	end.Code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
	return end;
}

#endif

namespace
{

int s_Answers = 1; // The number of the output that they go to.

} // namespace

#ifdef _WIN32

void KeepOutputForAnswers()
{
	std::fflush(stdout);
	const int kept = _dup(1);
	if (s_Answers != 1 || kept < 0) // Nobody reads it.
		return;
	// Else every \n would become \r\n.
	_setmode(kept, _O_BINARY);
	_dup2(2, 1);
	s_Answers = kept;
}

void PrintAnswer(std::string_view text)
{
	std::fflush(stdout);
	const std::string line = std::string(text) + '\n';
	for (size_t done = 0; done < line.size();)
	{
		const int written = _write(s_Answers, line.data() + done, static_cast<unsigned>(line.size() - done));
		if (written <= 0)
			return;
		done += static_cast<size_t>(written);
	}
}

#else

void KeepOutputForAnswers()
{
	std::fflush(stdout);
	const int kept = dup(1);
	if (s_Answers != 1 || kept < 0)
		return;
	dup2(2, 1);
	s_Answers = kept;
}

void PrintAnswer(std::string_view text)
{
	std::fflush(stdout);
	const std::string line = std::string(text) + '\n';
	for (size_t done = 0; done < line.size();)
	{
		const ssize_t written = write(s_Answers, line.data() + done, line.size() - done);
		if (written <= 0)
			return;
		done += static_cast<size_t>(written);
	}
}

#endif

} // namespace Engine
