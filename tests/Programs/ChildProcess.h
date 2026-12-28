#pragma once
// Another program, started without a window, that is talked to through its standard input and output. Windows only.
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace Tests
{

class ChildProcess
{
public:
	ChildProcess(const std::filesystem::path& program, const std::vector<std::string>& arguments);
	~ChildProcess(); // Ends it if it still runs.
	ChildProcess(const ChildProcess&) = delete;
	ChildProcess& operator=(const ChildProcess&) = delete;

	void WriteLine(std::string_view line);
	// Waits for it. Without the line's end; empty when there will be no more.
	std::string ReadLine();
	void CloseInput();
	int
	WaitForEnd(); // Its exit code; -1 if it does not end within half a minute: graphics drivers may block for a while.
	void Kill();

private:
	void* m_Process = nullptr;
	void* m_Input = nullptr;
	void* m_Output = nullptr;
	std::string m_Read;
};

} // namespace Tests
