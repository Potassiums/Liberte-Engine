#include "Engine/Render/BakedLight.h"

#include "Engine/Core/Deflate.h"
#include "Engine/Core/File.h"
#include "Engine/Core/FileSource.h"
#include "Engine/Render/ProbeGrid.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <format>
#include <ranges>
#include <span>

namespace Engine
{

namespace
{

struct Header
{
	std::array<char, 4> Magic = s_Magic;
	uint32_t Version = s_Version;
	uint32_t Texels = Shaders::ProbeTexels, Sights = Shaders::SightSize;
	uvec3 Count{0};
	vec3 Spacing{1.0f};

	static constexpr std::array<char, 4> s_Magic{'P', 'R', 'L', 'T'};
	static constexpr uint32_t s_Version = 1;
};
static_assert(sizeof(Header) == 40 && std::is_trivially_copyable_v<Header>);

// The upper halves of the light's numbers are much alike and the lower ones are not, so each of the four bytes of a
// word lies with its like. That makes the file smaller by a good part.
void Sort(std::span<const std::byte> from, std::byte* to)
{
	const size_t words = from.size() / 4;
	for (size_t i = 0; i < words; i++)
		for (size_t part = 0; part < 4; part++)
			to[part * words + i] = from[i * 4 + part];
}
void SortBack(std::span<const std::byte> from, std::byte* to)
{
	const size_t words = from.size() / 4;
	for (size_t i = 0; i < words; i++)
		for (size_t part = 0; part < 4; part++)
			to[i * 4 + part] = from[part * words + i];
}

class BakedLightFile : public AssetFile
{
public:
	explicit BakedLightFile(const AssetSource& source)
		: m_Path(source.Path),
		  m_Files(source.Files)
	{
	}
	Result<std::shared_ptr<const void>> Read(const AssetPart*) override
	{
		const Result<std::vector<std::byte>> bytes = ReadFile(m_Path, m_Files);
		if (!bytes)
			return bytes.GetError();
		Result<BakedLight> light = ReadBakedLight(*bytes);
		if (!light)
		{
			Error error = light.GetError();
			error.File = PathToUtf8(m_Path);
			return error;
		}
		return std::shared_ptr<const void>(std::make_shared<BakedLight>(light.Take()));
	}

private:
	std::filesystem::path m_Path;
	const FileSource* m_Files;
};

} // namespace

std::vector<std::byte> WriteBakedLight(const BakedLight& light)
{
	Header header;
	header.Count = light.Count;
	header.Spacing = light.Spacing;
	std::vector<std::byte> sorted(light.Words.size() * 4);
	Sort(std::as_bytes(std::span(light.Words)), sorted.data());
	const std::vector<std::byte> packed = ZlibCompress(sorted);
	std::vector<std::byte> bytes(sizeof(header) + packed.size());
	std::memcpy(bytes.data(), &header, sizeof(header));
	std::ranges::copy(packed, bytes.begin() + sizeof(header));
	return bytes;
}

Result<BakedLight> ReadBakedLight(std::span<const std::byte> bytes)
{
	Header header;
	if (bytes.size() < sizeof(header))
		return Error{"is too short for a baked light file"};
	std::memcpy(&header, bytes.data(), sizeof(header));
	if (header.Magic != Header::s_Magic)
		return Error{"is not a baked light file"};
	if (header.Version != Header::s_Version || header.Texels != Shaders::ProbeTexels ||
		header.Sights != Shaders::SightSize)
		return Error{"was baked by another version of the editor. Bake it again"};
	BakedLight light;
	light.Count = header.Count;
	light.Spacing = header.Spacing;
	const uint64_t probes = std::max(header.Count.x, std::max(header.Count.y, header.Count.z)) > s_MostProbesInBox
								? uint64_t(s_MostProbesInBox) + 1
								: uint64_t(header.Count.x) * header.Count.y * header.Count.z;
	if (probes == 0 || probes > s_MostProbesInBox)
		return Error{std::format("is damaged: it has {} x {} x {} probes, but 1 to {} are possible", header.Count.x,
			header.Count.y, header.Count.z, s_MostProbesInBox)};
	for (int axis = 0; axis < 3; axis++)
		if (!(header.Spacing[axis] > 0 && header.Spacing[axis] <= 1e7f))
			return Error{std::format("is damaged: its probes are {} m apart", header.Spacing[axis])};
	light.Words.resize(size_t(probes) * Shaders::ProbeWords);
	const Result<std::vector<std::byte>> sorted = ZlibDecompress(bytes.subspan(sizeof(header)), light.Words.size() * 4);
	if (!sorted)
		return sorted.GetError();
	if (sorted->size() != light.Words.size() * 4)
		return Error{std::format(
			"is damaged: it has {} bytes of light, but its probes need {}", sorted->size(), light.Words.size() * 4)};
	SortBack(*sorted, std::as_writable_bytes(std::span(light.Words)).data());
	// A single number that is none would spread over the whole picture.
	constexpr uint32_t PlaceWords = 4, LightWords = Shaders::ProbeTexels * Shaders::ProbeTexels * 2;
	for (size_t probe = 0; probe < probes; probe++)
	{
		const std::span words = std::span(light.Words).subspan(probe * Shaders::ProbeWords, PlaceWords + LightWords);
		if (!std::ranges::all_of(
				words.first(PlaceWords), [](uint32_t word) { return std::abs(std::bit_cast<float>(word)) <= 1; }) ||
			!std::ranges::all_of(std::views::iota(size_t(0), LightWords / 2),
				[&](size_t texel) { return words[PlaceWords + texel * 2 + 1] >> 24 <= 160; })) // PackLight: below 2^33.
			return Error{std::format("is damaged: probe {} has an invalid position or light", probe)};
	}
	return light;
}

AssetImporter MakeBakedLightImporter()
{
	return {.Kind = BakedLight::s_AssetKind,
		.Extensions = {s_BakedLightExtension},
		.Open = [](const AssetSource& source) -> Result<std::unique_ptr<AssetFile>>
		{ return std::unique_ptr<AssetFile>(std::make_unique<BakedLightFile>(source)); }};
}

} // namespace Engine
