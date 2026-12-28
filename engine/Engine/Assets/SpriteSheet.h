#pragma once
// How a picture is cut into frames, for sprites and tiles, and which of them make up a movement. Each picture has one,
// as part of its import settings. Without any setting the whole picture is the only frame.
//
// Everything in it is counted in the picture's pixels, to the right and down from its upper left corner.
#include "Engine/Reflect/Type.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Engine
{

struct Image;

struct SpriteFrame
{
	std::string Name;
	vec2 At{0.0f};
	vec2 Size{0.0f};
	vec2 Pivot{0.5f};
	vec4 Border{0.0f};
};
void Describe(StructBuilder<SpriteFrame>& type);

struct SpriteClipEvent
{
	int At = 0; // Of the clip's Frames.
	std::string Name;

	bool operator==(const SpriteClipEvent&) const = default;
};
void Describe(StructBuilder<SpriteClipEvent>& type);

struct SpriteClip
{
	std::string Name;
	std::vector<int> Frames;
	float Rate = 10;
	bool Loops = true;
	std::string Next;
	bool MovesTiles = false;
	std::vector<SpriteClipEvent> Events;

	float Seconds() const { return static_cast<float>(Frames.size()) / Rate; }
	// Which of its Frames it has got to after so many seconds, as if there were ever more of them.
	int PlaceAt(float seconds) const;
	// What it shows after so many seconds. It has to have frames.
	int FrameAt(float seconds) const;
};
void Describe(StructBuilder<SpriteClip>& type);

// What of some frames is solid when they are tiles, for a Collider with the Shape Tiles. Of all others it is the whole
// cell.
struct TileShape
{
	std::vector<int> Frames;
	std::vector<vec2> Points;
};
void Describe(StructBuilder<TileShape>& type);

// One tile of an auto tile, and which of the eight cells around it belong to the same auto tile where it fits: three
// rows of three letters from the upper left one, "#" for those that do.
struct AutoTileFrame
{
	int Frame = 0;
	std::string Around = "### ### ###";
	float Weight = 1;
	std::string Against;

	bool operator==(const AutoTileFrame&) const = default;
};
void Describe(StructBuilder<AutoTileFrame>& type);

// Ground or a wall that is painted as one thing: which of its tiles goes into a cell follows from the cells around it
// (Engine/Render/AutoTileRules.h).
struct AutoTile
{
	std::string Name;
	std::vector<AutoTileFrame> Frames; // Those that are in the same place are variants.
	std::vector<std::string> JoinsWith;

	bool operator==(const AutoTile&) const = default;
};
void Describe(StructBuilder<AutoTile>& type);

// What AutoTileFrame::Around says as eight bits, in the order in which one reads, without the cell itself.
namespace TileSide
{
inline constexpr int UpLeft = 0, Up = 1, UpRight = 2, Left = 3, Right = 4, DownLeft = 5, Down = 6, DownRight = 7;
inline constexpr uint8_t All = 255;
} // namespace TileSide
std::optional<uint8_t> ReadSides(std::string_view around); // None: it is written wrong.
std::string WriteSides(uint8_t sides);
// A corner is only seen where both sides next to it join as well.
uint8_t DropLooseCorners(uint8_t sides);

struct SpriteSheet
{
	float PixelsPerMetre = 100;
	vec2 CellSize{0.0f};
	vec2 Margin{0.0f};
	vec2 Spacing{0.0f};
	vec2 Pivot{0.5f};
	vec4 Border{0.0f};
	std::vector<SpriteFrame> Frames;
	std::vector<SpriteClip> Clips;
	std::vector<TileShape> TileShapes;
	std::vector<AutoTile> AutoTiles;

	const SpriteClip* Find(std::string_view clip) const; // Null: there is none.
	// How many cells fit beside and below each other. The whole picture is one.
	uvec2 Cells(uvec2 picture) const;
	int CountFrames(uvec2 picture) const;
	// Without a name if it is a cell. None: there is no frame with this number.
	std::optional<SpriteFrame> FrameAt(int number, uvec2 picture) const;
};
void Describe(StructBuilder<SpriteSheet>& type);

// The parts of a picture that are surrounded by nothing, from the top row to the lowest and from left to right. What
// lies no more than `distance` pixels apart counts as one, and what is smaller than `smallest` both ways is left out.
// The message of an error goes on after the picture's name.
Result<std::vector<SpriteFrame>> FindFrames(const Image& picture, int distance, int smallest);

} // namespace Engine
