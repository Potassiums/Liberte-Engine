#include "Engine/Terrain/GroundFile.h"

#include "Engine/Core/Deflate.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Hash.h"
#include "Engine/Core/Parallel.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <format>
#include <map>

namespace Engine
{

namespace
{

static_assert(std::endian::native == std::endian::little, "the file has to be little-endian");

constexpr uint32_t s_Mark = 0x4e525254; // "TRRN"
constexpr uint32_t s_Format = 2;        // The first one did not say where the origin is: it was in the middle.

struct Header
{
	uint32_t Mark = s_Mark;
	uint32_t Format = s_Format;
	uint32_t Width = 0, Depth = 0; // In blocks.
	uint32_t HeightKinds = 0;      // So many different blocks of heights follow, and then
	uint32_t LayerKinds = 0;       // so many of layers.
	uint64_t Hash = 0;             // Of all that follows.
};
static_assert(sizeof(Header) == 32);

// After the header: the origin, as two 32-bit numbers; which block lies at each place, those of heights first, as
// 16-bit numbers; how large each block is, as 32-bit numbers; and the blocks. One that is the same everywhere is just
// that one number.

constexpr size_t s_FlatSize = 4;

// Neighbouring floats have neighbouring numbers, also across zero.
uint32_t ToOrdered(float value)
{
	const auto bits = std::bit_cast<uint32_t>(value);
	return bits & 0x80000000u ? ~bits : bits | 0x80000000u;
}
float FromOrdered(uint32_t number)
{
	return std::bit_cast<float>(number & 0x80000000u ? number & 0x7fffffffu : ~number);
}

uint32_t FoldSign(uint32_t difference)
{
	return difference << 1 ^ (difference & 0x80000000u ? 0xffffffffu : 0u);
}
uint32_t UnfoldSign(uint32_t folded)
{
	return folded >> 1 ^ (folded & 1 ? 0xffffffffu : 0u);
}

// What a value would be if the ground went on as evenly as beside and above it.
uint32_t Expected(const std::vector<uint32_t>& numbers, size_t at, size_t across)
{
	const bool hasLeft = at % across != 0, hasAbove = at >= across;
	if (hasLeft && hasAbove)
		return numbers[at - 1] + numbers[at - across] - numbers[at - across - 1];
	return hasLeft ? numbers[at - 1] : hasAbove ? numbers[at - across] : 0;
}

// Heights and shares alike: one 32-bit number each. The four bytes of all of them are kept apart, because the upper
// ones are nearly always the same. `across`: of heights, which are written as what is unexpected about them, how many
// are in a row; 0 for shares.
std::vector<std::byte> PackNumbers(const std::vector<uint32_t>& numbers, size_t across)
{
	if (std::ranges::all_of(numbers, [&](uint32_t number) { return number == numbers.front(); }))
	{
		std::vector<std::byte> flat(s_FlatSize);
		std::memcpy(flat.data(), numbers.data(), s_FlatSize);
		return flat;
	}
	const size_t count = numbers.size();
	std::vector<std::byte> bytes(count * 4);
	for (size_t i = 0; i < count; i++)
	{
		const uint32_t folded = across ? FoldSign(numbers[i] - Expected(numbers, i, across)) : numbers[i];
		for (size_t part = 0; part < 4; part++)
			bytes[part * count + i] = static_cast<std::byte>(folded >> (part * 8));
	}
	return ZlibCompress(bytes);
}

Result<std::vector<uint32_t>> UnpackNumbers(std::span<const std::byte> packed, size_t count, size_t across)
{
	std::vector<uint32_t> numbers(count);
	if (packed.size() == s_FlatSize)
	{
		std::memcpy(numbers.data(), packed.data(), s_FlatSize);
		std::fill(numbers.begin() + 1, numbers.end(), numbers.front());
		return numbers;
	}
	const Result<std::vector<std::byte>> bytes = ZlibDecompress(packed, count * 4);
	if (!bytes)
		return bytes.GetError();
	if (bytes->size() != count * 4)
		return Error{"has a block of the wrong size"};
	for (size_t i = 0; i < count; i++)
	{
		uint32_t folded = 0;
		for (size_t part = 0; part < 4; part++)
			folded |= std::to_integer<uint32_t>((*bytes)[part * count + i]) << (part * 8);
		numbers[i] = across ? Expected(numbers, i, across) + UnfoldSign(folded) : folded;
	}
	return numbers;
}

// Each block once, however often it occurs.
template <class T>
struct Kinds
{
	std::vector<std::shared_ptr<const T>> Blocks;
	std::vector<uint16_t> Places;

	explicit Kinds(const std::vector<std::shared_ptr<const T>>& all)
	{
		std::map<const T*, uint16_t> seen;
		for (const std::shared_ptr<const T>& block : all)
		{
			const auto [at, isNew] = seen.try_emplace(block.get(), static_cast<uint16_t>(Blocks.size()));
			if (isNew)
				Blocks.push_back(block);
			Places.push_back(at->second);
		}
	}
};

class Reader // Never past the end.
{
public:
	explicit Reader(std::span<const std::byte> bytes)
		: m_Rest(bytes)
	{
	}
	bool Has(size_t count) const { return m_Rest.size() >= count; }
	std::span<const std::byte> Take(size_t count)
	{
		const std::span<const std::byte> taken = m_Rest.first(count);
		m_Rest = m_Rest.subspan(count);
		return taken;
	}
	template <class T>
	std::vector<T> TakeList(size_t count)
	{
		std::vector<T> list(count);
		std::memcpy(list.data(), Take(count * sizeof(T)).data(), count * sizeof(T));
		return list;
	}
	bool IsAtEnd() const { return m_Rest.empty(); }

private:
	std::span<const std::byte> m_Rest;
};

template <class T>
void Append(std::vector<std::byte>& bytes, const std::vector<T>& list)
{
	const auto added = std::as_bytes(std::span(list));
	bytes.insert(bytes.end(), added.begin(), added.end());
}

} // namespace

std::vector<std::byte> PackGround(const Ground& ground)
{
	return GroundPacker().Pack(ground);
}

std::vector<std::byte> GroundPacker::Pack(const Ground& ground)
{
	const Kinds heights(ground.HeightBlocks());
	const Kinds layers(ground.LayerBlocks());
	std::vector<std::vector<std::byte>> packed(heights.Blocks.size() + layers.Blocks.size());
	const auto blockAt = [&](size_t i) -> std::shared_ptr<const void>
	{
		if (i < heights.Blocks.size())
			return heights.Blocks[i];
		return layers.Blocks[i - heights.Blocks.size()];
	};
	std::vector<size_t> unknown;
	for (size_t i = 0; i < packed.size(); i++)
	{
		if (const auto known = m_Blocks.find(blockAt(i)); known != m_Blocks.end())
			packed[i] = std::move(known->second);
		else
			unknown.push_back(i);
	}
	ForEachInParallel(unknown.size(),
		[&](size_t at)
		{
			const size_t i = unknown[at];
			std::vector<uint32_t> numbers;
			if (i < heights.Blocks.size())
			{
				numbers.reserve(HeightBlock::Count);
				for (const float height : heights.Blocks[i]->Heights())
					numbers.push_back(ToOrdered(height));
				packed[i] = PackNumbers(numbers, HeightBlock::Corners);
				return;
			}
			const std::vector<LayerShares>& shares = layers.Blocks[i - heights.Blocks.size()]->Shares;
			numbers.resize(shares.size());
			std::memcpy(numbers.data(), shares.data(), shares.size() * sizeof(LayerShares));
			packed[i] = PackNumbers(numbers, 0);
		});

	std::vector<std::byte> bytes(sizeof(Header));
	Append(bytes, std::vector<int32_t>{ground.Origin().x, ground.Origin().y});
	Append(bytes, heights.Places);
	Append(bytes, layers.Places);
	std::vector<uint32_t> sizes;
	for (const std::vector<std::byte>& block : packed)
		sizes.push_back(static_cast<uint32_t>(block.size()));
	Append(bytes, sizes);
	for (const std::vector<std::byte>& block : packed)
		bytes.insert(bytes.end(), block.begin(), block.end());
	Header header;
	header.Width = static_cast<uint32_t>(ground.Blocks().x);
	header.Depth = static_cast<uint32_t>(ground.Blocks().y);
	header.HeightKinds = static_cast<uint32_t>(heights.Blocks.size());
	header.LayerKinds = static_cast<uint32_t>(layers.Blocks.size());
	header.Hash = HashBytes(std::span(bytes).subspan(sizeof(header)));
	std::memcpy(bytes.data(), &header, sizeof(header));
	m_Blocks.clear();
	for (size_t i = 0; i < packed.size(); i++)
		m_Blocks[blockAt(i)] = std::move(packed[i]);
	return bytes;
}

Result<Ground> UnpackGround(std::span<const std::byte> bytes)
{
	const Error broken{"is an incomplete terrain file"};
	Reader reader(bytes);
	Header header;
	if (!reader.Has(sizeof(header)))
		return Error{"is not a terrain file"};
	std::memcpy(&header, reader.Take(sizeof(header)).data(), sizeof(header));
	if (header.Mark != s_Mark)
		return Error{"is not a terrain file"};
	if (header.Format < 1 || header.Format > s_Format)
		return Error{
			std::format("is a terrain file of format {}, but this version of the engine only supports up to {}",
				header.Format, s_Format)};
	if (header.Hash != HashBytes(bytes.subspan(sizeof(header))))
		return broken;
	constexpr uint32_t Most = Ground::MostBlocks;
	const size_t count = size_t(header.Width) * header.Depth;
	const size_t kinds = size_t(header.HeightKinds) + header.LayerKinds;
	if (header.Width < 1 || header.Depth < 1 || header.Width > Most || header.Depth > Most ||
		header.HeightKinds > count || header.LayerKinds > count ||
		!reader.Has(count * 4 + kinds * 4 + (header.Format > 1 ? 8 : 0)))
		return broken;
	std::optional<ivec2> origin;
	if (header.Format > 1)
	{
		const auto place = reader.TakeList<int32_t>(2);
		origin = ivec2(place[0], place[1]);
		constexpr int Farthest = Ground::FarthestOrigin;
		if (std::max(place[0], place[1]) > Farthest || std::min(place[0], place[1]) < -Farthest)
			return broken;
	}
	const auto heightPlaces = reader.TakeList<uint16_t>(count), layerPlaces = reader.TakeList<uint16_t>(count);
	const auto sizes = reader.TakeList<uint32_t>(kinds);
	std::vector<std::span<const std::byte>> packed;
	for (const uint32_t size : sizes)
	{
		if (!reader.Has(size))
			return broken;
		packed.push_back(reader.Take(size));
	}
	if (!reader.IsAtEnd() ||
		std::ranges::any_of(heightPlaces, [&](uint16_t place) { return place >= header.HeightKinds; }) ||
		std::ranges::any_of(layerPlaces, [&](uint16_t place) { return place >= header.LayerKinds; }))
		return broken;

	std::vector<Ground::HeightsPointer> heights(header.HeightKinds);
	std::vector<Ground::LayersPointer> layers(header.LayerKinds);
	std::vector<std::string> problems(kinds);
	ForEachInParallel(kinds,
		[&](size_t i)
		{
			const bool isHeights = i < heights.size();
			const Result<std::vector<uint32_t>> numbers =
				isHeights ? UnpackNumbers(packed[i], HeightBlock::Count, HeightBlock::Corners)
						  : UnpackNumbers(packed[i], LayerBlock::Count, 0);
			if (!numbers)
			{
				problems[i] = numbers.GetError().Message;
				return;
			}
			if (isHeights)
			{
				std::vector<float> values;
				values.reserve(numbers->size());
				for (const uint32_t number : *numbers)
					values.push_back(FromOrdered(number));
				if (!std::ranges::all_of(values, [](float value) { return std::abs(value) <= Ground::Farthest; }))
					problems[i] = std::format("has heights beyond {} m", Ground::Farthest);
				else
					heights[i] = std::make_shared<const HeightBlock>(std::move(values));
				return;
			}
			LayerBlock block;
			block.Shares.resize(LayerBlock::Count);
			std::memcpy(block.Shares.data(), numbers->data(), LayerBlock::Count * sizeof(LayerShares));
			if (!std::ranges::all_of(block.Shares,
					[](LayerShares shares) { return shares[0] + shares[1] + shares[2] + shares[3] == 255; }))
				problems[i] = "has a cell whose layers do not add up to 100 %";
			else
				layers[i - heights.size()] = std::make_shared<const LayerBlock>(std::move(block));
		});
	for (const std::string& problem : problems)
		if (!problem.empty())
			return Error{problem};

	std::vector<Ground::HeightsPointer> allHeights;
	std::vector<Ground::LayersPointer> allLayers;
	for (const uint16_t place : heightPlaces)
		allHeights.push_back(heights[place]);
	for (const uint16_t place : layerPlaces)
		allLayers.push_back(layers[place]);
	Ground ground(
		{static_cast<int>(header.Width), static_cast<int>(header.Depth)}, std::move(allHeights), std::move(allLayers));
	if (const std::optional<ivec2> seam = ground.FindSeam())
		return Error{std::format("has two different heights at the corner {}, {}", seam->x, seam->y)};
	return origin ? ground.WithOrigin(*origin) : ground;
}

Result<Ground> LoadGroundFile(const std::filesystem::path& path, const FileSource* from)
{
	const Result<std::vector<std::byte>> bytes = ReadFile(path, from);
	if (!bytes)
		return bytes.GetError();
	Result<Ground> ground = UnpackGround(*bytes);
	if (!ground)
		return Error{ground.GetError().Message, PathToUtf8(path)};
	return ground;
}

Result<void> SaveGroundFile(const std::filesystem::path& path, const Ground& ground)
{
	return WriteFile(path, PackGround(ground));
}

namespace
{

class GroundFile : public AssetFile
{
public:
	explicit GroundFile(const AssetSource& source)
		: m_Path(source.Path),
		  m_Files(source.Files)
	{
	}
	Result<std::shared_ptr<const void>> Read(const AssetPart*) override
	{
		Result<Ground> ground = LoadGroundFile(m_Path, m_Files);
		if (!ground)
			return ground.GetError();
		return std::shared_ptr<const void>(std::make_shared<const Ground>(ground.Take()));
	}

private:
	std::filesystem::path m_Path;
	const FileSource* m_Files;
};

} // namespace

AssetImporter MakeGroundImporter()
{
	return {.Kind = Ground::s_AssetKind,
		.Extensions = {".terrain"},
		.Open = [](const AssetSource& source) -> Result<std::unique_ptr<AssetFile>>
		{ return std::unique_ptr<AssetFile>(std::make_unique<GroundFile>(source)); }};
}

} // namespace Engine
