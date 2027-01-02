#include "Engine/Render/CompressedTexture.h"

#include "Engine/Core/File.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <format>

namespace Engine
{
namespace
{

constexpr uint32_t s_Mark = 0x52555854; // TXUR
struct Header
{
	uint32_t Mark = s_Mark;
	uint32_t Version = s_TextureVersion;
	TextureDescription Description;
	uint64_t Hash = 0;
};
static_assert(sizeof(Header) == 56 && std::is_trivially_copyable_v<Header>);

bool IsValid(const TextureDescription& desc, size_t bytes)
{
	if (desc.Use > TextureUse::Sprite || desc.Filter > TextureFilter::Pixelated || desc.WrapU > TextureWrap::Clamp ||
		desc.WrapV > TextureWrap::Clamp ||
		(desc.Format != TextureFormat::Rgba8 &&
			desc.Format != (desc.Use == TextureUse::Normal ? TextureFormat::Bc5 : TextureFormat::Bc7)))
		return false;
	for (int i = 0; i < 2; i++)
		if (!desc.Size[i] || desc.Size[i] > desc.Original[i] || desc.Original[i] > 16384)
			return false;
	return bytes == desc.Bytes();
}

uint64_t Checksum(const TextureDescription& description, std::span<const std::byte> data)
{
	return HashBytes(data, HashBytes(std::as_bytes(std::span(&description, 1))));
}

} // namespace

const char* UseName(TextureUse use)
{
	constexpr const char* names[] = {"Color", "Data", "Normal", "Sprite"};
	return names[static_cast<size_t>(use)];
}

std::filesystem::path TexturePath(const std::filesystem::path& project, TextureCopy copy)
{
	return project / s_TexturesFolder / std::format("{}.{}.texture", copy.Id.ToText(), UseName(copy.Use));
}

const char* TextureDescription::FormatName() const
{
	if (Format == TextureFormat::Bc5)
		return "BC5";
	if (Format == TextureFormat::Bc7)
		return IsSrgb() ? "BC7 sRGB" : "BC7";
	return IsSrgb() ? "RGBA8 sRGB" : "RGBA8";
}

size_t TextureDescription::RowBytes(uint32_t mip) const
{
	const size_t width = std::max(Size.x >> mip, 1u);
	return Format == TextureFormat::Rgba8 ? width * 4 : ((width + 3) / 4) * 16;
}

size_t TextureDescription::MipBytes(uint32_t mip) const
{
	const size_t height = std::max(Size.y >> mip, 1u);
	return RowBytes(mip) * (Format == TextureFormat::Rgba8 ? height : (height + 3) / 4);
}

uint32_t TextureDescription::Levels() const
{
	return static_cast<uint32_t>(std::bit_width(std::max(Size.x, Size.y)));
}

size_t TextureDescription::Bytes() const
{
	size_t bytes = 0;
	for (uint32_t level = 0; level < Levels(); level++)
		bytes += MipBytes(level);
	return bytes;
}

Result<void> SaveTextureCopy(const std::filesystem::path& path, const CompressedTexture& texture)
{
	if (!IsValid(texture.Description, texture.Data.size()))
		return Error{"expected a complete texture with all mip levels", PathToUtf8(path)};
	Header header;
	header.Description = texture.Description;
	header.Hash = Checksum(texture.Description, texture.Data);
	std::vector<std::byte> bytes(sizeof(header) + texture.Data.size());
	std::memcpy(bytes.data(), &header, sizeof(header));
	std::memcpy(bytes.data() + sizeof(header), texture.Data.data(), texture.Data.size());
	return WriteFile(path, bytes);
}

Result<CompressedTexture> LoadTextureCopy(const std::filesystem::path& path, TextureUse use, const FileSource* from)
{
	const auto bytes = ReadFile(path, from);
	if (!bytes)
		return bytes.GetError();
	Header header;
	if (bytes->size() >= sizeof(header))
		std::memcpy(&header, bytes->data(), sizeof(header));
	if (bytes->size() < sizeof(header) || header.Mark != s_Mark || header.Version != s_TextureVersion)
		return Error{"expected a texture copy of this version", PathToUtf8(path)};
	const auto data = std::span(*bytes).subspan(sizeof(header));
	if (header.Description.Use != use || !IsValid(header.Description, data.size()) ||
		header.Hash != Checksum(header.Description, data))
		return Error{std::format("expected an intact {} texture with all mip levels", UseName(use)), PathToUtf8(path)};
	return CompressedTexture{header.Description, {data.begin(), data.end()}};
}

} // namespace Engine
