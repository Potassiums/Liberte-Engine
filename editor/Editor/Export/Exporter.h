#pragma once
// Makes a folder out of the open project that is played on a computer without the editor (docs/EXPORT.md).
#include "Engine/Core/Result.h"

#include <cstdint>
#include <filesystem>
#include <vector>

namespace Engine::Editor
{

class Session;

struct ExportedGame
{
	std::filesystem::path Folder, Program;
	size_t Files = 0;
	uint64_t Bytes = 0;
	std::vector<Error> Problems; // What is wrong with it but did not stop it.
};

// Takes what lies in the project's folder, so everything has to be saved. The folder is there as a whole or, after an
// error, just as it was before. `folder`: its whole path. `mayReplace`: if a game was exported there before, this one
// takes its place. What somebody else put into that folder stays there.
Result<ExportedGame> ExportProject(Session& session, const std::filesystem::path& folder, bool mayReplace);

// Whether a game was exported there before.
bool HoldsExportedGame(const std::filesystem::path& folder);

} // namespace Engine::Editor
