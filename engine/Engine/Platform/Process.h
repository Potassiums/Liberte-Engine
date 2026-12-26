#pragma once
// Another program, started by this one.
#include "Engine/Core/Result.h"

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace Engine
{

struct ProgramEnd
{
	int Code = 0;
	std::string Output; // What it wrote to its standard output,
	std::string Errors; // and to the one for errors.
};

// Runs it to its end and waits for that, without a console. An error: it could not be started, or took longer than
// that and was stopped.
Result<ProgramEnd> RunToEnd(
	const std::filesystem::path& program, const std::vector<std::string>& arguments, double mostSeconds);

// For when another program reads what this one writes. Plugins, and the libraries they use, print what they like: from
// now on that goes to the error output, and only what PrintAnswer gets goes to the output.
void KeepOutputForAnswers();
void PrintAnswer(std::string_view text); // And a line's end.

} // namespace Engine
