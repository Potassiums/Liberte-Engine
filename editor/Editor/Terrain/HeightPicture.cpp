#include "Editor/Terrain/HeightPicture.h"

#include "Engine/Core/File.h"
#include "Engine/Core/Parallel.h"
#include "Engine/Core/Text.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine::Editor
{

namespace
{

constexpr uint32_t s_MostSide = 16384; // As for a PNG.

uint32_t SideOfSquare(size_t count)
{
	const auto side = static_cast<uint32_t>(std::lround(std::sqrt(static_cast<double>(count))));
	return size_t(side) * side == count ? side : 0;
}

Result<GreyImage> ReadRaw(std::span<const std::byte> bytes, const HeightPictureOptions& options)
{
	const size_t count = bytes.size() / 2;
	GreyImage picture{.Width = options.RawWidth ? options.RawWidth : SideOfSquare(count), .Depth = 16};
	if (bytes.empty() || bytes.size() % 2 != 0 || picture.Width == 0 || count % picture.Width != 0)
	{
		std::string message = std::format("has {} bytes, which are not 16-bit numbers ", bytes.size());
		message += options.RawWidth ? std::format("in rows of {}", options.RawWidth) : "in a square";
		if (const uint32_t side = SideOfSquare(bytes.size()); side && !bytes.empty())
			message +=
				std::format(". It may have 8 bits for each of {0} x {0} heights, which is too few for terrain", side);
		else if (!options.RawWidth && bytes.size() % 2 == 0)
			message += ". Width sets how many of them are in one row";
		return Error{message};
	}
	const size_t height = count / picture.Width;
	if (picture.Width > s_MostSide || height > s_MostSide)
		return Error{std::format(
			"has {} x {} heights, but at most {} are allowed on each side", picture.Width, height, s_MostSide)};
	picture.Height = static_cast<uint32_t>(height);
	picture.Pixels.reserve(count);
	for (size_t i = 0; i < count; i++)
	{
		const auto first = std::to_integer<uint32_t>(bytes[i * 2]),
				   second = std::to_integer<uint32_t>(bytes[i * 2 + 1]);
		picture.Pixels.push_back(
			static_cast<uint16_t>(options.IsBigEndian ? first << 8 | second : second << 8 | first));
	}
	return picture;
}

// Which numbers of a row make one of a shorter row, and how much each of them counts.
struct Shrinking
{
	struct Part
	{
		size_t First = 0;
		std::vector<float> Shares;
	};
	std::vector<Part> Parts;

	Shrinking(size_t from, size_t to)
	{
		const double step = static_cast<double>(from - 1) / static_cast<double>(to - 1);
		for (size_t i = 0; i < to; i++)
		{
			const double middle = static_cast<double>(i) * step;
			const auto first = static_cast<size_t>(std::max(std::ceil(middle - step), 0.0));
			const auto last = std::min(static_cast<size_t>(middle + step), from - 1);
			Part part{.First = first};
			double sum = 0;
			for (size_t at = first; at <= last; at++)
				sum += std::max(1 - std::abs(static_cast<double>(at) - middle) / step, 0.0);
			for (size_t at = first; at <= last; at++)
				part.Shares.push_back(
					static_cast<float>(std::max(1 - std::abs(static_cast<double>(at) - middle) / step, 0.0) / sum));
			Parts.push_back(std::move(part));
		}
	}
};

} // namespace

Result<GreyImage> ReadHeightPicture(const std::filesystem::path& path, const HeightPictureOptions& options)
{
	const std::string ending = PathToUtf8(path.extension());
	const bool isRaw = IsSameName(ending, ".raw") || IsSameName(ending, ".r16");
	if (!isRaw && !IsSameName(ending, ".png"))
		return Error{
			"heights are read from a .png file, or from a .raw or .r16 file with 16 bits per height", PathToUtf8(path)};
	const Result<std::vector<std::byte>> bytes = ReadFile(path);
	if (!bytes)
		return bytes.GetError();
	Result<GreyImage> picture = isRaw ? ReadRaw(*bytes, options) : DecodeGreyPng(*bytes);
	if (!picture)
		return Error{picture.GetError().Message, PathToUtf8(path)};
	if (picture->Width < 2 || picture->Height < 2)
		return Error{std::format("has only {} x {} heights", picture->Width, picture->Height), PathToUtf8(path)};
	return picture;
}

ivec2 CellsFor(uvec2 pixels)
{
	// Heights lie at the corners of cells, of which there is one more. Many pictures leave that one out.
	const double longest = std::max(std::max(pixels.x, pixels.y) - 1.0, 1.0);
	const double scale = std::min(1.0, Ground::MostBlocks * Ground::BlockCells / longest);
	const auto cells = [&](uint32_t side)
	{
		const long blocks = std::lround((side - 1.0) * scale / Ground::BlockCells);
		return std::max(static_cast<int>(blocks), 1) * Ground::BlockCells;
	};
	return {cells(pixels.x), cells(pixels.y)};
}

HeightGrid HeightsOf(const GreyImage& picture, float lowest, float highest, ivec2 cells, bool flipsZ)
{
	const size_t width = picture.Width, height = picture.Height;
	const size_t columns = std::min(width, static_cast<size_t>(cells.x) + 1),
				 rows = std::min(height, static_cast<size_t>(cells.y) + 1);
	const Shrinking alongX(width, columns), alongZ(height, rows);
	HeightGrid grid{.Columns = static_cast<int>(columns)};
	grid.Heights.resize(columns * rows);
	const float scale = (highest - lowest) / 65535;
	ForEachInParallel(rows,
		[&](size_t z)
		{
			const Shrinking::Part& row = alongZ.Parts[flipsZ ? rows - 1 - z : z];
			std::vector<float> mixed(width);
			for (size_t i = 0; i < row.Shares.size(); i++)
				for (size_t x = 0; x < width; x++)
					mixed[x] += row.Shares[i] * static_cast<float>(picture.Pixels[(row.First + i) * width + x]);
			for (size_t x = 0; x < columns; x++)
			{
				const Shrinking::Part& column = alongX.Parts[x];
				float sum = 0;
				for (size_t i = 0; i < column.Shares.size(); i++)
					sum += column.Shares[i] * mixed[column.First + i];
				grid.Heights[z * columns + x] = lowest + sum * scale;
			}
		});
	return grid;
}

} // namespace Engine::Editor
