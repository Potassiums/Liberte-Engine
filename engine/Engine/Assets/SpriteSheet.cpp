#include "Engine/Assets/SpriteSheet.h"

#include "Engine/Core/Image.h"
#include "Engine/Math/Outline.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine
{

namespace
{

constexpr std::string_view s_PivotNote = "The point of a frame that is at the entity's position, and that it rotates "
										 "around: 0, 0 is the bottom left corner, 1, 1 the top right one";
constexpr std::string_view s_BorderNote = "The size of the borders at the left, top, right and bottom that are not "
										  "stretched when a sprite with the Fill Sliced gets larger";

bool IsWhole(const vec2& pixels)
{
	return glm::floor(pixels) == pixels;
}

bool IsWhole(const vec4& pixels)
{
	return glm::floor(pixels) == pixels;
}

Result<void> CheckFrame(const std::string& name, vec2 size, const vec4& border)
{
	if (border.x + border.z > size.x || border.y + border.w > size.y)
		return Error{std::format("the Border of {} is larger than the frame: {} x {} pixels", name, size.x, size.y)};
	return {};
}

Result<void> CheckAutoTiles(const std::vector<AutoTile>& tiles)
{
	const auto isThere = [&](const std::string& name)
	{ return std::ranges::find(tiles, name, &AutoTile::Name) != tiles.end(); };
	std::vector<std::pair<int, const AutoTile*>> owners;
	for (size_t i = 0; i < tiles.size(); i++)
	{
		const AutoTile& tile = tiles[i];
		if (std::ranges::find(tiles, tile.Name, &AutoTile::Name) != tiles.begin() + static_cast<std::ptrdiff_t>(i))
			return Error{std::format("two auto tiles are named \"{}\"", tile.Name)};
		for (const std::string& other : tile.JoinsWith)
			if (other == tile.Name || !isThere(other))
				return Error{
					std::format("the auto tile \"{}\" joins with \"{}\", which is no other auto tile of this sheet",
						tile.Name, other)};
		for (const AutoTileFrame& frame : tile.Frames)
		{
			if (!frame.Against.empty() && (frame.Against == tile.Name || !isThere(frame.Against)))
				return Error{
					std::format("frame {} of the auto tile \"{}\" is against \"{}\", which is no other auto tile "
								"of this sheet",
						frame.Frame, tile.Name, frame.Against)};
			owners.push_back({frame.Frame, &tile});
		}
	}
	std::ranges::stable_sort(owners, {}, &std::pair<int, const AutoTile*>::first);
	for (size_t i = 1; i < owners.size(); i++)
		if (owners[i].first == owners[i - 1].first)
			return Error{std::format("the frame {} is in two auto tiles or twice in one: \"{}\" and \"{}\"",
				owners[i].first, owners[i - 1].second->Name, owners[i].second->Name)};
	return {};
}

} // namespace

void Describe(StructBuilder<SpriteFrame>& type)
{
	type.Name("SpriteFrame");
	type.Field("Name", &SpriteFrame::Name, {.Note = "Only for people. Sprites refer to a frame by its number, from 0"});
	type.Field("At", &SpriteFrame::At,
		{.Note = "The top left corner, to the right and down from that of the image", .Unit = "pixels", .Min = 0});
	type.Field("Size", &SpriteFrame::Size, {.Unit = "pixels", .Min = 1, .Max = 65535, .IsRequired = true});
	type.Field("Pivot", &SpriteFrame::Pivot, {.Note = s_PivotNote});
	type.Field("Border", &SpriteFrame::Border, {.Note = s_BorderNote, .Unit = "pixels", .Min = 0});
	type.Check(
		[](const SpriteFrame& frame) -> Result<void>
		{
			if (!IsWhole(frame.At) || !IsWhole(frame.Size) || !IsWhole(frame.Border))
				return Error{"At, Size and Border have to be whole pixels"};
			return CheckFrame("a frame", frame.Size, frame.Border);
		});
}

void Describe(StructBuilder<SpriteClipEvent>& type)
{
	type.Name("SpriteClipEvent").Row();
	type.Field("At", &SpriteClipEvent::At,
		{.Note = "The position in the clip's Frames, numbered from 0", .Min = 0, .IsRequired = true});
	type.Field("Name", &SpriteClipEvent::Name, {.Note = "The name that scripts receive: \"Step\"", .IsRequired = true});
}

void Describe(StructBuilder<SpriteClip>& type)
{
	type.Name("SpriteClip");
	type.Field("Name", &SpriteClip::Name, {.Note = "The name that SpriteAnimator.Playing uses", .IsRequired = true});
	type.Field("Frames", &SpriteClip::Frames,
		{.Note = "The frame numbers in the order in which they are played. A number can occur several times",
			.Min = 0,
			.IsRequired = true});
	type.Field("Rate", &SpriteClip::Rate, {.Unit = "frames per second", .Min = 0.001, .Max = 1000});
	type.Field("Loops", &SpriteClip::Loops);
	type.Field("Next", &SpriteClip::Next,
		{.Note = "The clip that follows when a clip that does not loop has ended. Empty: its last frame stays"});
	type.Field("MovesTiles", &SpriteClip::MovesTiles,
		{.Note = "True: wherever its first frame is used in a TileMap, the clip is played there. For water and "
				 "torches"});
	type.Field("Events", &SpriteClip::Events,
		{.Note = "Sent to the scripts of the entity as OnEvent when these frames are first shown. Ignored for tiles"});
	type.Check(
		[](const SpriteClip& clip) -> Result<void>
		{
			if (clip.Frames.empty())
				return Error{std::format("the clip \"{}\" has no Frames", clip.Name)};
			for (const SpriteClipEvent& event : clip.Events)
				if (static_cast<size_t>(event.At) >= clip.Frames.size())
					return Error{std::format("the event \"{}\" of the clip \"{}\" is At {}, but it has {} Frames, "
											 "numbered from 0",
						event.Name, clip.Name, event.At, clip.Frames.size())};
			return {};
		});
}

void Describe(StructBuilder<TileShape>& type)
{
	type.Name("TileShape");
	type.Field("Frames", &TileShape::Frames, {.Note = "The frame numbers", .Min = 0, .IsRequired = true});
	type.Field("Points", &TileShape::Points,
		{.Note = "The corners of the solid area in order, 3 to 32, which have to form a convex shape: to the right and "
				 "down from the frame's top left corner. Empty: the tile is not solid",
			.Unit = "pixels",
			.Min = 0});
	type.Check(
		[](const TileShape& shape) -> Result<void>
		{
			if (shape.Points.empty())
				return {};
			if (const Result<void> good = CheckOutline(shape.Points); !good)
				return Error{std::format("the solid area {}", good.GetError().Message)};
			return {};
		});
}

std::optional<uint8_t> ReadSides(std::string_view around)
{
	if (around.size() != 11 || around[3] != ' ' || around[7] != ' ' || around[5] != '#')
		return {};
	uint8_t sides = 0;
	int bit = 0;
	for (const size_t at : {0, 1, 2, 4, 6, 8, 9, 10})
	{
		if (around[at] != '#' && around[at] != '.')
			return {};
		sides |= static_cast<uint8_t>((around[at] == '#' ? 1 : 0) << bit++);
	}
	return sides;
}

std::string WriteSides(uint8_t sides)
{
	std::string around = "... .#. ...";
	int bit = 0;
	for (const size_t at : {0, 1, 2, 4, 6, 8, 9, 10})
		if (sides >> bit++ & 1)
			around[at] = '#';
	return around;
}

uint8_t DropLooseCorners(uint8_t sides)
{
	using namespace TileSide;
	const auto has = [&](int side) { return (sides >> side & 1) != 0; };
	const auto drop = [&](int corner, int a, int b)
	{
		if (!has(a) || !has(b))
			sides &= static_cast<uint8_t>(~(1 << corner));
	};
	drop(UpLeft, Up, Left);
	drop(UpRight, Up, Right);
	drop(DownLeft, Down, Left);
	drop(DownRight, Down, Right);
	return sides;
}

void Describe(StructBuilder<AutoTileFrame>& type)
{
	type.Name("AutoTileFrame").Row();
	type.Field("Frame", &AutoTileFrame::Frame, {.Note = "Its number", .Min = 0, .IsRequired = true});
	type.Field("Around", &AutoTileFrame::Around,
		{.Note = "Where it fits: the cell and the eight around it, in three rows from the top left. # belongs to the "
				 "same auto tile, a period does not: \"... .## .##\" is the top left corner, \"### ### ###\" the "
				 "center. A corner is used only if both sides next to it join. If no frame fits, the closest one is "
				 "used"});
	type.Field("Weight", &AutoTileFrame::Weight,
		{.Note = "One of the frames with the same Around is chosen at random, a frame with a Weight of 2 twice as "
				 "often. 0: only by hand",
			.Min = 0});
	type.Field("Against", &AutoTileFrame::Against,
		{.Note = "The name of another auto tile that this frame shows beyond its edges, for a transition to that one. "
				 "Empty: it fits next to anything"});
	type.Check(
		[](const AutoTileFrame& frame) -> Result<void>
		{
			if (!ReadSides(frame.Around))
				return Error{
					std::format("Around is \"{}\", and has to be three rows of three with # and periods, with a # "
								"in the center: \"... .## .##\"",
						frame.Around)};
			return {};
		});
}

void Describe(StructBuilder<AutoTile>& type)
{
	type.Name("AutoTile");
	type.Field("Name", &AutoTile::Name, {.Note = "The name that TileMap.Paint and scripts use", .IsRequired = true});
	type.Field("Frames", &AutoTile::Frames,
		{.Note = "Its tiles. A tile can be in one auto tile only. Sheet.AddAutoTile recognizes them"});
	type.Field("JoinsWith", &AutoTile::JoinsWith,
		{.Note = "The names of other auto tiles that it joins without an edge between them"});
	type.Check(
		[](const AutoTile& tile) -> Result<void>
		{
			if (tile.Name.empty())
				return Error{"an auto tile needs a Name"};
			return {};
		});
}

void Describe(StructBuilder<SpriteSheet>& type)
{
	type.Name("SpriteSheet");
	type.Field("PixelsPerMeter", &SpriteSheet::PixelsPerMeter,
		{.Note = "The size of its frames in a scene", .Min = 0.001, .Max = 100000, .FormerName = "PixelsPerMetre"});
	type.Field("CellSize", &SpriteSheet::CellSize,
		{.Note = "Slices the image into cells of this size, numbered from 0, row by row from the top left. 0, 0: the "
				 "whole image is a single frame",
			.Unit = "pixels",
			.Min = 0,
			.Max = 65535});
	type.Field("Margin", &SpriteSheet::Margin,
		{.Note = "The space to the left of and above the first cell", .Unit = "pixels", .Min = 0, .Max = 65535});
	type.Field("Spacing", &SpriteSheet::Spacing,
		{.Note = "The space between two cells", .Unit = "pixels", .Min = 0, .Max = 65535});
	type.Field("Pivot", &SpriteSheet::Pivot, {.Note = s_PivotNote});
	type.Field("Border", &SpriteSheet::Border, {.Note = s_BorderNote, .Unit = "pixels", .Min = 0});
	type.Field("Frames", &SpriteSheet::Frames,
		{.Note = "Used instead of cells, for sheets with images of different sizes. Sheet.Slice finds them"});
	type.Field("Clips", &SpriteSheet::Clips, {.Note = "Animations made of frames"});
	type.Field("TileShapes", &SpriteSheet::TileShapes,
		{.Note = "The solid area of tiles that do not fill the whole cell, for slopes, half blocks and grass. Used by "
				 "a TileMap with a Collider with the Shape Tiles"});
	type.Field("AutoTiles", &SpriteSheet::AutoTiles,
		{.Note = "Ground and walls whose edges and corners are chosen automatically while painting",
			.KeyedBy = "Name"});
	type.Check(
		[](const SpriteSheet& sheet) -> Result<void>
		{
			if (!IsWhole(sheet.CellSize) || !IsWhole(sheet.Margin) || !IsWhole(sheet.Spacing) || !IsWhole(sheet.Border))
				return Error{"CellSize, Margin, Spacing and Border have to be whole pixels"};
			if ((sheet.CellSize.x == 0) != (sheet.CellSize.y == 0))
				return Error{"a CellSize needs a width and a height. 0, 0: the whole image is one frame"};
			for (size_t i = 0; i < sheet.Clips.size(); i++)
				for (size_t j = 0; j < i; j++)
					if (sheet.Clips[i].Name == sheet.Clips[j].Name)
						return Error{std::format("two clips are named \"{}\"", sheet.Clips[i].Name)};
			std::vector<int> shaped;
			for (const TileShape& shape : sheet.TileShapes)
				shaped.insert(shaped.end(), shape.Frames.begin(), shape.Frames.end());
			std::ranges::sort(shaped);
			if (const auto twice = std::ranges::adjacent_find(shaped); twice != shaped.end())
				return Error{std::format("TileShapes contains the frame {} twice", *twice)};
			if (const Result<void> good = CheckAutoTiles(sheet.AutoTiles); !good)
				return good;
			return sheet.CellSize.x > 0 ? CheckFrame("a cell", sheet.CellSize, sheet.Border) : Result<void>();
		});
}

int SpriteClip::PlaceAt(float seconds) const
{
	// A little later, so that a step which should end exactly on the next frame does so.
	return static_cast<int>(std::clamp(seconds * Rate + 1e-3f, 0.0f, 1e9f));
}

int SpriteClip::FrameAt(float seconds) const
{
	const auto count = static_cast<int>(Frames.size());
	const int place = PlaceAt(seconds);
	return Frames[static_cast<size_t>(Loops ? place % count : std::min(place, count - 1))];
}

const SpriteClip* SpriteSheet::Find(std::string_view clip) const
{
	const auto found = std::ranges::find(Clips, clip, &SpriteClip::Name);
	return found == Clips.end() || clip.empty() ? nullptr : &*found;
}

uvec2 SpriteSheet::Cells(uvec2 picture) const
{
	if (CellSize.x <= 0 || CellSize.y <= 0)
		return uvec2(1);
	return uvec2(glm::max(glm::floor((vec2(picture) - Margin + Spacing) / (CellSize + Spacing)), vec2(0)));
}

int SpriteSheet::CountFrames(uvec2 picture) const
{
	if (!Frames.empty())
		return static_cast<int>(Frames.size());
	const uvec2 cells = Cells(picture);
	return static_cast<int>(cells.x * cells.y);
}

std::optional<SpriteFrame> SpriteSheet::FrameAt(int number, uvec2 picture) const
{
	if (number < 0 || number >= CountFrames(picture))
		return {};
	if (!Frames.empty())
	{
		const SpriteFrame& frame = Frames[static_cast<size_t>(number)];
		const vec2 end = frame.At + frame.Size;
		return end.x <= static_cast<float>(picture.x) && end.y <= static_cast<float>(picture.y) ? std::optional(frame)
																								: std::nullopt;
	}
	SpriteFrame frame{.Pivot = Pivot, .Border = Border};
	frame.Size = CellSize.x > 0 ? CellSize : vec2(picture);
	const uint32_t columns = Cells(picture).x, at = static_cast<uint32_t>(number);
	if (CellSize.x > 0)
		frame.At = Margin + vec2(at % columns, at / columns) * (CellSize + Spacing);
	return frame;
}

Result<std::vector<SpriteFrame>> FindFrames(const Image& picture, int distance, int smallest)
{
	struct Box
	{
		int Left, Top, Right, Bottom; // The last two are inside as well.
	};
	const int width = static_cast<int>(picture.Width), height = static_cast<int>(picture.Height);
	std::vector<uint8_t> isFree(static_cast<size_t>(width) * static_cast<size_t>(height));
	const auto freeAt = [&](int x, int y) -> uint8_t&
	{ return isFree[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)]; };
	for (int y = 0; y < height; y++)
		for (int x = 0; x < width; x++)
			freeAt(x, y) = picture.At(static_cast<uint32_t>(x), static_cast<uint32_t>(y))[3] > 0 ? 1 : 0;

	if (std::ranges::count(isFree, uint8_t(0)) == 0)
		return Error{"has no transparent pixels, so its frames cannot be detected. Sheet.CellSize slices it into cells "
					 "of the same size"};

	constexpr size_t MostParts = 10000; // Each is compared with each. More are noise, not pictures.
	std::vector<Box> boxes;
	std::vector<std::pair<int, int>> open;
	for (int startY = 0; startY < height; startY++)
		for (int startX = 0; startX < width; startX++)
		{
			if (!freeAt(startX, startY))
				continue;
			Box box{startX, startY, startX, startY};
			freeAt(startX, startY) = 0;
			open.assign(1, {startX, startY});
			while (!open.empty())
			{
				const auto [x, y] = open.back();
				open.pop_back();
				box = {std::min(box.Left, x), std::min(box.Top, y), std::max(box.Right, x), std::max(box.Bottom, y)};
				for (int nextY = std::max(y - 1, 0); nextY <= std::min(y + 1, height - 1); nextY++)
					for (int nextX = std::max(x - 1, 0); nextX <= std::min(x + 1, width - 1); nextX++)
						if (uint8_t& next = freeAt(nextX, nextY))
						{
							next = 0;
							open.push_back({nextX, nextY});
						}
			}
			boxes.push_back(box);
			if (boxes.size() > MostParts)
				return Error{std::format(
					"has more than {} separate parts, so its frames cannot be detected by the empty space between them",
					MostParts)};
		}

	// A hand that hangs beside its body belongs to it, and so does whatever lies within the box of another.
	const auto isNear = [&](const Box& a, const Box& b)
	{
		return a.Left - b.Right <= distance + 1 && b.Left - a.Right <= distance + 1 &&
			   a.Top - b.Bottom <= distance + 1 && b.Top - a.Bottom <= distance + 1;
	};
	for (size_t i = 0; i < boxes.size(); i++)
		for (size_t j = i + 1; j < boxes.size();)
		{
			if (!isNear(boxes[i], boxes[j]))
			{
				j++;
				continue;
			}
			boxes[i] = {std::min(boxes[i].Left, boxes[j].Left), std::min(boxes[i].Top, boxes[j].Top),
				std::max(boxes[i].Right, boxes[j].Right), std::max(boxes[i].Bottom, boxes[j].Bottom)};
			boxes.erase(boxes.begin() + static_cast<std::ptrdiff_t>(j));
			j = i + 1; // It has grown, so others may be near to it now.
		}
	std::erase_if(boxes,
		[&](const Box& box) { return box.Right - box.Left + 1 < smallest && box.Bottom - box.Top + 1 < smallest; });

	// By rows, as they are read. What overlaps the first of a row by half its height or more stands in that row.
	std::ranges::stable_sort(boxes, {}, &Box::Top);
	for (size_t first = 0; first < boxes.size();)
	{
		const Box row = boxes[first];
		const auto begin = boxes.begin() + static_cast<std::ptrdiff_t>(first);
		const auto end = std::stable_partition(begin, boxes.end(),
			[&](const Box& box) { return 2 * (row.Bottom - box.Top + 1) >= row.Bottom - row.Top + 1; });
		std::stable_sort(begin, end, [](const Box& a, const Box& b) { return a.Left < b.Left; });
		first = static_cast<size_t>(end - boxes.begin());
	}
	if (boxes.empty())
		return Error{std::format("contains nothing that is at least {} pixels in size", smallest)};
	std::vector<SpriteFrame> frames;
	for (const Box& box : boxes)
		frames.push_back(
			{.At = vec2(box.Left, box.Top), .Size = vec2(box.Right - box.Left + 1, box.Bottom - box.Top + 1)});
	return frames;
}

} // namespace Engine
