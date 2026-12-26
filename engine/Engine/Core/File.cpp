#include "Engine/Core/File.h"

#include <algorithm>
#include <chrono>
#include <format>
#include <fstream>
#include <thread>

namespace Engine
{
namespace
{

template <class Container>
Result<Container> ReadWhole(const std::filesystem::path& path)
{
	std::error_code code;
	if (std::filesystem::is_directory(path, code))
		return Error{"is a folder, not a file", PathToUtf8(path)};
	std::ifstream stream(path, std::ios::binary | std::ios::ate);
	if (!stream)
		return Error{"cannot be opened", PathToUtf8(path)};
	const std::streamoff size = stream.tellg();
	Container content(size_t(size), typename Container::value_type{});
	stream.seekg(0);
	stream.read(reinterpret_cast<char*>(content.data()), size);
	if (!stream)
		return Error{"cannot be read to its end", PathToUtf8(path)};
	return content;
}

} // namespace

std::filesystem::path PathFromUtf8(std::string_view text)
{
	return std::filesystem::path(std::u8string(text.begin(), text.end()));
}

std::string PathToUtf8(const std::filesystem::path& path)
{
	const std::u8string text = path.generic_u8string();
	return std::string(text.begin(), text.end());
}

std::string FileNameFrom(std::string name, std::string_view otherwise)
{
	for (char& letter : name)
		if (static_cast<unsigned char>(letter) < 32 ||
			std::string_view("<>:\"/\\|?*").find(letter) != std::string::npos)
			letter = '-';
	// Longer ones leave no room for the folders before them. Not in the middle of a letter of several bytes.
	size_t length = std::min<size_t>(name.size(), 100);
	while (length < name.size() && length > 0 && (static_cast<unsigned char>(name[length]) & 0xc0) == 0x80)
		length--;
	name.resize(length);
	const size_t first = name.find_first_not_of(" ."), last = name.find_last_not_of(" .");
	name = first == std::string::npos ? std::string(otherwise) : name.substr(first, last - first + 1);
	// Windows takes these for devices, also with an ending.
	std::string stem = name.substr(0, name.find('.'));
	std::ranges::transform(stem, stem.begin(), [](char c) { return c >= 'a' && c <= 'z' ? char(c - 'a' + 'A') : c; });
	const bool isNumbered =
		stem.size() == 4 && (stem.starts_with("COM") || stem.starts_with("LPT")) && stem[3] >= '0' && stem[3] <= '9';
	if (isNumbered || stem == "CON" || stem == "PRN" || stem == "AUX" || stem == "NUL")
		name.insert(stem.size(), "-");
	return name;
}

Result<std::filesystem::path> FindInside(const std::filesystem::path& folder, const std::filesystem::path& path)
{
	// Links are followed first, so that none leads out of the folder either.
	std::error_code code;
	const std::filesystem::path whole = std::filesystem::weakly_canonical(folder, code);
	const std::filesystem::path wanted =
		code ? std::filesystem::path() : std::filesystem::weakly_canonical(whole / path, code);
	const std::filesystem::path within = code ? std::filesystem::path() : wanted.lexically_relative(whole);
	if (within.empty() || within == "." || *within.begin() == "..")
		return Error{std::format("has to be something inside {}", PathToUtf8(folder)), PathToUtf8(path)};
	return whole / within;
}

Result<std::vector<std::byte>> ReadFile(const std::filesystem::path& path, const FileSource* from)
{
	return from ? from->Read(path) : ReadWhole<std::vector<std::byte>>(path);
}

Result<std::string> ReadTextFile(const std::filesystem::path& path, const FileSource* from)
{
	if (!from)
		return ReadWhole<std::string>(path);
	const Result<std::vector<std::byte>> bytes = from->Read(path);
	if (!bytes)
		return bytes.GetError();
	return std::string(reinterpret_cast<const char*>(bytes->data()), bytes->size());
}

Result<FilePart> PlaceOfFile(const std::filesystem::path& path, const FileSource* from)
{
	if (from)
		return from->PlaceOf(path);
	std::error_code code;
	const uint64_t size = std::filesystem::file_size(path, code);
	if (code)
		return Error{"cannot be read: " + code.message(), PathToUtf8(path)};
	return FilePart{path, 0, size, PathToUtf8(path)};
}

std::error_code RenameFile(const std::filesystem::path& from, const std::filesystem::path& to)
{
	std::error_code code, ignored;
	for (int i = 0; i < 40; i++)
	{
		std::filesystem::rename(from, to, code);
		if (code != std::errc::permission_denied)
			break;
		// These do not go away: a folder where a file should go, and a file that nobody may write.
		if (std::filesystem::is_directory(to, ignored) && !std::filesystem::equivalent(from, to, ignored))
			break;
		using std::filesystem::perms;
		if ((std::filesystem::status(to, ignored).permissions() & perms::owner_write) == perms::none)
			break;
		std::this_thread::sleep_for(std::chrono::milliseconds(25));
	}
	return code;
}

Result<void> WriteFile(const std::filesystem::path& path, std::span<const std::byte> bytes)
{
	std::error_code code;
	if (path.has_parent_path())
		std::filesystem::create_directories(path.parent_path(), code);

	std::filesystem::path beside = path;
	beside += ".writing";
	{
		std::ofstream stream(beside, std::ios::binary | std::ios::trunc);
		stream.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
		stream.close();
		if (!stream)
		{
			std::filesystem::remove(beside, code);
			return Error{"cannot be written", PathToUtf8(path)};
		}
	}
	if (const std::error_code problem = RenameFile(beside, path))
	{
		const std::string reason = problem.message();
		std::filesystem::remove(beside, code);
		return Error{"cannot be replaced: " + reason, PathToUtf8(path)};
	}
	return {};
}

Result<void> WriteTextFile(const std::filesystem::path& path, std::string_view text)
{
	return WriteFile(path, std::as_bytes(std::span(text.data(), text.size())));
}

} // namespace Engine
