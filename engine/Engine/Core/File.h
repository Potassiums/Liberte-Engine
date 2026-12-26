#pragma once
// Whole files at once. Paths given as text are UTF-8 on every platform.
#include "Engine/Core/FileSource.h"
#include "Engine/Core/Result.h"

#include <cstddef>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace Engine
{

std::filesystem::path PathFromUtf8(std::string_view text);
// With forward slashes.
std::string PathToUtf8(const std::filesystem::path& path);

// A name as the name of a file or folder, on every system: without the letters that no file may have, and none of the
// few names that Windows keeps for itself. `otherwise`: if nothing is left of it.
std::string FileNameFrom(std::string name, std::string_view otherwise);

// The whole path of something in a folder. `path` is relative to the folder, or a whole path that lies in it; one that
// leads out of it is an error. Neither has to exist.
Result<std::filesystem::path> FindInside(const std::filesystem::path& folder, const std::filesystem::path& path);

// `from`: where the path is looked for. Null: on the disk. The same goes for whatever else reads a file and takes one.
Result<std::vector<std::byte>> ReadFile(const std::filesystem::path& path, const FileSource* from = nullptr);
Result<std::string> ReadTextFile(const std::filesystem::path& path, const FileSource* from = nullptr);
// For what is read little by little.
Result<FilePart> PlaceOfFile(const std::filesystem::path& path, const FileSource* from = nullptr);

// Renames a file or a folder. A file that is there already is replaced. On Windows neither goes while somebody has the
// file open, or one in the folder, be it to look for viruses or for a small picture. So it tries for up to a second.
std::error_code RenameFile(const std::filesystem::path& from, const std::filesystem::path& to);

// Writes beside the target first and then puts it in its place, so that a crash or a full disk never leaves half a
// file where a good one was. Makes the folders on the way.
Result<void> WriteFile(const std::filesystem::path& path, std::span<const std::byte> bytes);
Result<void> WriteTextFile(const std::filesystem::path& path, std::string_view text);

} // namespace Engine
