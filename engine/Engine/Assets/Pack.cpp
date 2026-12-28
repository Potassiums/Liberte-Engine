#include "Engine/Assets/Pack.h"

#include "Engine/Core/Deflate.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Hash.h"
#include "Engine/Core/Id.h"

#include <algorithm>
#include <cstring>
#include <format>
#ifdef _WIN32
#include <windows.h>
#endif

namespace Engine
{

namespace
{

constexpr uint32_t s_Mark = 0x4b434150; // "PACK"
constexpr uint32_t s_Format = 1;
constexpr uint64_t s_LargestList = 1 << 30;

struct Header // At the beginning. The list stands at the end, because it is only known then.
{
	uint32_t Mark = s_Mark;
	uint32_t Format = s_Format;
	uint64_t ListOffset = 0;
	uint64_t ListStored = 0;
	uint64_t ListSize = 0;
	uint64_t ListHash = 0;
};

Result<std::vector<std::byte>> ReadPart(const std::filesystem::path& path, uint64_t offset, uint64_t size)
{
	std::ifstream stream(path, std::ios::binary);
	std::vector<std::byte> bytes(static_cast<size_t>(size));
	stream.seekg(static_cast<std::streamoff>(offset));
	stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size));
	if (!stream)
		return Error{"cannot be read completely", PathToUtf8(path)};
	return bytes;
}

std::span<const std::byte> BytesOf(const Header& header)
{
	return std::as_bytes(std::span(&header, 1));
}

} // namespace

std::string Pack::KeyOf(const std::filesystem::path& path)
{
#ifdef _WIN32
	// As its file system does it, which knows more letters than those of English.
	const std::wstring text = path.lexically_normal().wstring();
	const int size = static_cast<int>(text.size());
	std::wstring key(text.size(), L' ');
	LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_UPPERCASE, text.data(), size, key.data(), size, nullptr, nullptr, 0);
	return PathToUtf8(key);
#else
	std::string key = PathToUtf8(path.lexically_normal());
	std::ranges::transform(key, key.begin(), [](char c) { return c >= 'a' && c <= 'z' ? char(c - 'a' + 'A') : c; });
	return key;
#endif
}

Result<std::shared_ptr<const Pack>> Pack::Open(const std::filesystem::path& path)
{
	const std::string name = PathToUtf8(path);
	std::error_code code;
	const uint64_t whole = std::filesystem::file_size(path, code);
	if (code)
		return Error{"cannot be opened: " + code.message(), name};
	const Error broken{"is damaged or incomplete", name};
	Header header;
	if (whole < sizeof(header))
		return broken;
	const Result<std::vector<std::byte>> first = ReadPart(path, 0, sizeof(header));
	if (!first)
		return first.GetError();
	std::memcpy(&header, first->data(), sizeof(header));
	if (header.Mark != s_Mark)
		return Error{"is not a pack file", name};
	if (header.Format != s_Format)
		return Error{std::format("has format {}, but this program reads {}", header.Format, s_Format), name};
	if (header.ListOffset > whole || header.ListStored > whole - header.ListOffset || header.ListSize > s_LargestList)
		return broken;
	const Result<std::vector<std::byte>> stored = ReadPart(path, header.ListOffset, header.ListStored);
	if (!stored || HashBytes(*stored) != header.ListHash)
		return broken;
	const Result<std::vector<std::byte>> list = ZlibDecompress(*stored, static_cast<size_t>(header.ListSize));
	if (!list)
		return broken;
	Result<Json> json = ReadJson({reinterpret_cast<const char*>(list->data()), list->size()}, name);
	const Json* const files = json ? json->Find("files") : nullptr;
	if (!files || !files->IsArray())
		return broken;

	const std::shared_ptr<Pack> pack(new Pack);
	pack->m_Path = path;
	for (const Json& file : files->AsArray())
	{
		const Json *const at = file.Find("path"), *const hash = file.Find("hash");
		const auto number = [&](const char* what) -> uint64_t
		{
			const Json* const value = file.Find(what);
			return value && value->IsInteger() ? static_cast<uint64_t>(value->AsInteger()) : ~0ull;
		};
		Place place{.Offset = number("offset"), .Stored = number("stored"), .Size = number("size")};
		if (!at || !at->IsString() || !hash || !hash->IsString() || place.Size == ~0ull || place.Offset > whole ||
			place.Stored > whole - place.Offset)
			return broken;
		place.Path = at->AsString();
		place.Hash = ParseId(hash->AsString()).value_or(0);
		pack->m_Places.emplace(KeyOf(PathFromUtf8(place.Path)), std::move(place));
	}
	if (const Json* const notes = json->Find("notes"))
		pack->m_Notes = *notes;
	return std::shared_ptr<const Pack>(pack);
}

const Pack::Place* Pack::Find(const std::filesystem::path& path) const
{
	const auto found = m_Places.find(KeyOf(path));
	return found == m_Places.end() ? nullptr : &found->second;
}

Error Pack::NotIn(const std::filesystem::path& path) const
{
	return {std::format("is not in {}", PathToUtf8(m_Path.filename())), PathToUtf8(path)};
}

Result<std::vector<std::byte>> Pack::Read(const std::filesystem::path& path) const
{
	const Place* const place = Find(path);
	if (!place)
		return NotIn(path);
	Result<std::vector<std::byte>> stored = ReadPart(m_Path, place->Offset, place->Stored);
	if (!stored)
		return stored;
	if (HashBytes(*stored) != place->Hash)
		return Error{std::format("is damaged in {}", PathToUtf8(m_Path.filename())), place->Path};
	if (place->Stored == place->Size)
		return stored;
	Result<std::vector<std::byte>> bytes = ZlibDecompress(*stored, static_cast<size_t>(place->Size));
	if (!bytes || bytes->size() != place->Size)
		return Error{std::format("is damaged in {}", PathToUtf8(m_Path.filename())), place->Path};
	return bytes;
}

Result<FilePart> Pack::PlaceOf(const std::filesystem::path& path) const
{
	const Place* const place = Find(path);
	if (!place)
		return NotIn(path);
	if (place->Stored != place->Size)
		return Error{
			std::format("is compressed in {}, so it can only be read completely", PathToUtf8(m_Path.filename())),
			place->Path};
	return FilePart{m_Path, place->Offset, place->Size, place->Path};
}

std::vector<std::string> Pack::Paths() const
{
	std::vector<std::string> paths;
	for (const auto& [key, place] : m_Places)
		paths.push_back(place.Path);
	return paths;
}

// ---------------------------------------------------------------------------------------------------------------------

Result<std::unique_ptr<PackWriter>> PackWriter::Begin(const std::filesystem::path& path)
{
	std::unique_ptr<PackWriter> writer(new PackWriter);
	writer->m_Path = writer->m_Beside = path;
	writer->m_Beside += ".writing";
	std::error_code code;
	if (path.has_parent_path())
		std::filesystem::create_directories(path.parent_path(), code);
	writer->m_Stream.open(writer->m_Beside, std::ios::binary | std::ios::trunc);
	if (const Result<void> good = writer->Write(BytesOf(Header())); !good)
		return good.GetError();
	return writer;
}

PackWriter::~PackWriter()
{
	if (m_IsFinished)
		return;
	m_Stream.close();
	std::error_code ignored;
	std::filesystem::remove(m_Beside, ignored);
}

Result<void> PackWriter::Write(std::span<const std::byte> bytes)
{
	m_Stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
	m_Size += bytes.size();
	if (!m_Stream)
		return Error{"cannot be written. The disk may be full", PathToUtf8(m_Path)};
	return {};
}

Result<uint64_t> PackWriter::Add(const std::string& path, std::span<const std::byte> bytes, PackHow how)
{
	// Pictures and most sounds are compressed already. That shows in a small part, and nothing is gained by doing it
	// again but a longer wait when the game reads them.
	constexpr size_t sample = 64 * 1024;
	const auto isWorthIt = [](size_t before, size_t after) { return after < before - before / 10; };
	std::vector<std::byte> small;
	if (how == PackHow::Smallest && !bytes.empty())
	{
		small = ZlibCompress(bytes.first(std::min(bytes.size(), sample)));
		if (bytes.size() > sample && isWorthIt(sample, small.size()))
			small = ZlibCompress(bytes);
		else if (bytes.size() > sample)
			small.clear();
		if (!isWorthIt(bytes.size(), small.size()))
			small.clear();
	}
	if (!m_Keys.insert(Pack::KeyOf(PathFromUtf8(path))).second)
		return Error{"is already in the pack", path};
	const std::span<const std::byte> stored = small.empty() ? bytes : std::span<const std::byte>(small);
	m_Files.Append(Json::MakeObject(
		{{"path", path}, {"offset", static_cast<int64_t>(m_Size)}, {"stored", static_cast<int64_t>(stored.size())},
			{"size", static_cast<int64_t>(bytes.size())}, {"hash", IdToText(HashBytes(stored))}}));
	if (const Result<void> good = Write(stored); !good)
		return good.GetError();
	return stored.size();
}

Result<void> PackWriter::Finish(const Json& notes)
{
	const std::string list = WriteJson(Json::MakeObject({{"files", m_Files}, {"notes", notes}}), JsonStyle::Compact);
	const std::vector<std::byte> stored = ZlibCompress(std::as_bytes(std::span(list)));
	Header header;
	header.ListOffset = m_Size;
	header.ListStored = stored.size();
	header.ListSize = list.size();
	header.ListHash = HashBytes(stored);
	if (const Result<void> good = Write(stored); !good)
		return good;
	m_Stream.seekp(0);
	if (const Result<void> good = Write(BytesOf(header)); !good)
		return good;
	m_Stream.close();
	std::error_code code;
	if (m_Stream)
		std::filesystem::rename(m_Beside, m_Path, code);
	if (!m_Stream || code)
		return Error{"cannot be written" + (code ? ": " + code.message() : std::string()), PathToUtf8(m_Path)};
	m_IsFinished = true;
	return {};
}

} // namespace Engine
