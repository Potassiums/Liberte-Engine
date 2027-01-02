#pragma once
// A picture ready for the card. A smaller copy may have plain pixels instead of blocks.
#include "Engine/Assets/Texture.h"
#include "Engine/Render/Mips.h"

namespace Engine
{

inline constexpr const char* s_TexturesFolder = ".Textures";
// Raise for changes to the file, the resize filter, the mips or the encoder settings.
inline constexpr uint32_t s_TextureVersion = 1;

struct TextureCopy
{
	AssetId Id;
	TextureUse Use = TextureUse::Color;
	auto operator<=>(const TextureCopy&) const = default;
};
const char* UseName(TextureUse use);
std::filesystem::path TexturePath(const std::filesystem::path& project, TextureCopy copy);

enum class TextureFormat : uint8_t
{
	Rgba8,
	Bc7,
	Bc5
};

struct TextureDescription
{
	uint64_t Key = 0;
	uint64_t Pixels = 0; // Hash before resizing or multiplying by opacity.
	uvec2 Original{0};
	uvec2 Size{0};
	TextureUse Use = TextureUse::Color;
	TextureFormat Format = TextureFormat::Rgba8;
	TextureFilter Filter = TextureFilter::Smooth;
	TextureWrap WrapU = TextureWrap::Repeat;
	TextureWrap WrapV = TextureWrap::Repeat;
	uint8_t Reserved[3]{};

	bool IsSrgb() const { return Use == TextureUse::Color || Use == TextureUse::Sprite; }
	const char* FormatName() const;
	size_t RowBytes(uint32_t mip) const;
	size_t MipBytes(uint32_t mip) const;
	uint32_t Levels() const;
	size_t Bytes() const;
};

struct CompressedTexture
{
	TextureDescription Description;
	std::vector<std::byte> Data; // All levels, largest first, tightly packed.
};

Result<void> SaveTextureCopy(const std::filesystem::path& path, const CompressedTexture& texture);
Result<CompressedTexture> LoadTextureCopy(
	const std::filesystem::path& path, TextureUse use, const FileSource* from = nullptr);

class CompressedTextures
{
public:
	enum class State : uint8_t
	{
		None,
		Making,
		Ready,
		Failed
	};
	struct Answer
	{
		State Is = State::None;
		std::shared_ptr<const CompressedTexture> Picture;
	};
	virtual ~CompressedTextures() = default;
	virtual Answer Find(TextureCopy copy) = 0;
	virtual uint64_t Revision() const = 0;
};

} // namespace Engine
