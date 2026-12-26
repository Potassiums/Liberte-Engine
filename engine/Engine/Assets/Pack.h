#pragma once
// Many files in one, as an exported game carries them. Each is compressed where that is worth it, has a checksum, and
// is found by the path that it had.
#include "Engine/Core/FileSource.h"
#include "Engine/Core/Json.h"

#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <span>
#include <string>

namespace Engine
{

class Pack final : public FileSource
{
public:
	// Reads only the list of what is in it.
	static Result<std::shared_ptr<const Pack>> Open(const std::filesystem::path& path);

	Result<std::vector<std::byte>> Read(const std::filesystem::path& path) const override;
	Result<FilePart> PlaceOf(const std::filesystem::path& path) const override;
	bool Has(const std::filesystem::path& path) const { return Find(path) != nullptr; }
	std::vector<std::string> Paths() const;
	// What its maker has written into it besides the files.
	const Json& Notes() const { return m_Notes; }
	// Equal for all ways to write the same path: in other letters, or with "..", as a disk of Windows finds it.
	static std::string KeyOf(const std::filesystem::path& path);

private:
	struct Place
	{
		std::string Path;
		uint64_t Offset = 0;
		uint64_t Stored = 0; // Bytes in the pack.
		uint64_t Size = 0;   // Of the file. More than that: it is compressed.
		uint64_t Hash = 0;   // Of the bytes in the pack.
	};
	const Place* Find(const std::filesystem::path& path) const;
	Error NotIn(const std::filesystem::path& path) const;

	std::filesystem::path m_Path;
	std::map<std::string, Place, std::less<>> m_Places;
	Json m_Notes;
};

enum class PackHow : uint8_t
{
	Smallest,
	AsItIs, // For what is read little by little.
};

class PackWriter
{
public:
	// Beside the target until Finish, so that a pack is there as a whole or not at all.
	static Result<std::unique_ptr<PackWriter>> Begin(const std::filesystem::path& path);
	~PackWriter();
	PackWriter(const PackWriter&) = delete;
	PackWriter& operator=(const PackWriter&) = delete;

	// Whether there is one with this path already, as a pack finds it.
	bool Has(const std::filesystem::path& path) const { return m_Keys.contains(Pack::KeyOf(path)); }
	// Returns how many bytes it takes in the pack. No path may come twice.
	Result<uint64_t> Add(const std::string& path, std::span<const std::byte> bytes, PackHow how = PackHow::Smallest);
	Result<void> Finish(const Json& notes);

private:
	PackWriter() = default;
	Result<void> Write(std::span<const std::byte> bytes);

	std::filesystem::path m_Path, m_Beside;
	std::ofstream m_Stream;
	uint64_t m_Size = 0;
	Json m_Files = Json::MakeArray();
	std::set<std::string> m_Keys;
	bool m_IsFinished = false;
};

} // namespace Engine
