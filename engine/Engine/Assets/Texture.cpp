#include "Engine/Assets/Texture.h"

#include "Engine/Core/File.h"

namespace Engine
{

void Describe(EnumBuilder<TextureFilter>& type)
{
	type.Name("TextureFilter").Value("Smooth", TextureFilter::Smooth).Value("Pixelated", TextureFilter::Pixelated);
}

void Describe(EnumBuilder<TextureWrap>& type)
{
	type.Name("TextureWrap");
	type.Value("Repeat", TextureWrap::Repeat).Value("Mirror", TextureWrap::Mirror).Value("Clamp", TextureWrap::Clamp);
}

void Describe(EnumBuilder<TextureCompression>& type)
{
	type.Name("TextureCompression");
	type.Value("Automatic", TextureCompression::Automatic)
		.Value("Always", TextureCompression::Always)
		.Value("Never", TextureCompression::Never);
}

void Describe(StructBuilder<TextureSettings>& type)
{
	type.Name("TextureSettings");
	type.Field(
		"Filter", &TextureSettings::Filter, {.Note = "How it looks close up: Smooth, or Pixelated with sharp pixels"});
	type.Field("WrapU", &TextureSettings::WrapU, {.Note = "How it continues to the left and right of the image"});
	type.Field("WrapV", &TextureSettings::WrapV, {.Note = "How it continues above and below the image"});
	type.Field("Sheet", &TextureSettings::Sheet, {.Note = "How it is sliced into frames, for sprites and tiles"});
	type.Field("MaxSize", &TextureSettings::MaxSize,
		{.Note = "Longest side of the cached copy on Windows. Defaults to 2K (2048 pixels). Original (0) keeps the "
				 "source resolution. Smaller pictures and HDR are never resized",
			.Unit = "pixels",
			.Min = 0});
	type.Field("Compression", &TextureSettings::Compression,
		{.Note =
				"On Windows, Automatic skips HDR, pixelated images, pictures below 128 pixels and multi-frame sprites. "
				"Always can mix neighboring frames. Choose Never for RGBA pixels at the chosen size. HDR stays "
				"unchanged"});
}

namespace
{

class PictureFile : public AssetFile
{
public:
	explicit PictureFile(const AssetSource& source)
		: m_Path(source.Path),
		  m_Files(source.Files),
		  m_Settings(*static_cast<const TextureSettings*>(source.Settings))
	{
	}
	Result<std::shared_ptr<const void>> Read(const AssetPart*) override
	{
		const Result<std::vector<std::byte>> bytes = ReadFile(m_Path, m_Files);
		if (!bytes)
			return bytes.GetError();
		auto texture = std::make_shared<Texture>();
		texture->Settings = m_Settings;
		if (bytes->size() > 2 && (*bytes)[0] == std::byte('#') && (*bytes)[1] == std::byte('?'))
		{
			Result<HdrImage> light = DecodeHdr(*bytes);
			if (!light)
				return Error{light.GetError().Message, PathToUtf8(m_Path)};
			texture->Light = light.Take();
		}
		else
		{
			Result<Image> picture = DecodeImage(*bytes);
			if (!picture)
				return Error{picture.GetError().Message, PathToUtf8(m_Path)};
			texture->Picture = picture.Take();
		}
		return std::shared_ptr<const void>(std::move(texture));
	}

private:
	std::filesystem::path m_Path;
	const FileSource* m_Files;
	TextureSettings m_Settings;
};

} // namespace

AssetImporter MakePictureImporter()
{
	return {.Kind = Texture::s_AssetKind,
		.Extensions = {".png", ".jpg", ".jpeg", ".hdr"},
		.Settings = &TypeOf<TextureSettings>(),
		.Open = [](const AssetSource& source) -> Result<std::unique_ptr<AssetFile>>
		{ return std::unique_ptr<AssetFile>(std::make_unique<PictureFile>(source)); }};
}

} // namespace Engine
