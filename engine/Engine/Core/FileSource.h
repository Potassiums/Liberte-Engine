#pragma once
// Files that are not looked for on the disk but in something that holds many of them: the pack of an exported game.
// Whoever reads the files of a project asks this if there is one, and the disk otherwise.
#include "Engine/Core/Result.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace Engine
{

// Where bytes lie on the disk just as they are: the whole of a file, or a part of one.
struct FilePart
{
	std::filesystem::path Path;
	uint64_t Offset = 0;
	uint64_t Size = 0;
	std::string Name; // Of the file, for messages: Path may be that of something with many files in it.
};

class FileSource
{
public:
	virtual ~FileSource() = default;
	// Paths begin at the project's folder. May be called on any thread, as the other one.
	virtual Result<std::vector<std::byte>> Read(const std::filesystem::path& path) const = 0;
	// For what is read little by little while it is used, such as music.
	virtual Result<FilePart> PlaceOf(const std::filesystem::path& path) const = 0;
};

} // namespace Engine
