#include "Editor/Commands/SpriteCommands.h"

#include "Editor/Commands/Answers.h"
#include "Editor/Session.h"
#include "Editor/Tiles/AutoTileFinder.h"
#include "Editor/Tiles/TileBrush.h"
#include "Engine/Assets/Texture.h"
#include "Engine/Core/Text.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <format>
#include <iterator>
#include <map>

namespace Engine::Editor
{

namespace
{

constexpr int s_MostCellsRead = 1 << 16;
constexpr uint32_t s_MostPixels = 4096; // To each side of a picture that is drawn here.

struct Cell
{
	int X = 0;
	int Y = 0;
};
void Describe(StructBuilder<Cell>& type)
{
	type.Name("Cell")
		.Note("For example [3, -2]: three cells to the right of the entity's own cell and two below it")
		.Row();
	type.Field("X", &Cell::X, {.Min = -Tile::FarthestCell, .Max = Tile::FarthestCell - 1});
	type.Field("Y", &Cell::Y, {.Min = -Tile::FarthestCell, .Max = Tile::FarthestCell - 1});
}

struct TileFields
{
	static constexpr int NotGiven = Tile::Nothing - 1;

	EntityId Entity;
	int Frame = NotGiven;
	std::string AutoTile;
	bool IsFlippedX = false;
	bool IsFlippedY = false;
	bool IsTurned = false;
};
template <class T>
void DescribeTile(StructBuilder<T>& type)
{
	type.Field("Frame", static_cast<int T::*>(&TileFields::Frame),
		{.Note = "The frame's number in the Sheet of the map's texture. -1: empty, which removes the tile. -2: use "
				 "AutoTile instead",
			.Min = TileFields::NotGiven,
			.Max = Tile::MostFrames - 1});
	type.Field("AutoTile", static_cast<std::string T::*>(&TileFields::AutoTile),
		{.Note = "Instead of Frame: the name of one of the Sheet's AutoTiles. Its edges, corners and centers are "
				 "chosen by the cells around each cell"});
	type.Field("IsFlippedX", static_cast<bool T::*>(&TileFields::IsFlippedX));
	type.Field("IsFlippedY", static_cast<bool T::*>(&TileFields::IsFlippedY));
	type.Field("IsTurned", static_cast<bool T::*>(&TileFields::IsTurned),
		{.Note = "Quarter turns counterclockwise, after flipping"});
}
template <class T>
void DescribeMap(StructBuilder<T>& type)
{
	type.Field("Entity", static_cast<EntityId T::*>(&TileFields::Entity),
		{.Note = "The entity with the TileMap", .IsRequired = true});
}

struct PaintArguments : TileFields
{
	std::vector<Cell> Cells;
};
void Describe(StructBuilder<PaintArguments>& type)
{
	type.Name("PaintArguments");
	DescribeMap(type);
	type.Field("Cells", &PaintArguments::Cells, {.IsRequired = true});
	DescribeTile(type);
}

struct FillArguments : TileFields
{
	Cell From;
	Cell To;
};
void Describe(StructBuilder<FillArguments>& type)
{
	type.Name("FillArguments");
	DescribeMap(type);
	type.Field("From", &FillArguments::From, {.Note = "Any corner of the rectangle", .IsRequired = true});
	type.Field("To", &FillArguments::To, {.Note = "The opposite corner, which is also filled", .IsRequired = true});
	DescribeTile(type);
}

struct FloodArguments : TileFields
{
	Cell At;
};
void Describe(StructBuilder<FloodArguments>& type)
{
	type.Name("FloodArguments");
	DescribeMap(type);
	type.Field("At", &FloodArguments::At, {.IsRequired = true});
	DescribeTile(type);
}

struct WriteArguments
{
	EntityId Entity;
	Cell At;
	std::vector<std::string> Rows;
	Json Legend = Json::MakeObject();
};
void Describe(StructBuilder<WriteArguments>& type)
{
	type.Name("WriteArguments");
	type.Field("Entity", &WriteArguments::Entity, {.Note = "The entity with the TileMap", .IsRequired = true});
	type.Field("At", &WriteArguments::At, {.Note = "The cell of the first letter of the first row"});
	type.Field("Rows", &WriteArguments::Rows,
		{.Note = "The rows from top to bottom, one letter for each cell: [\"..##\", \"####\"]. A period is an empty "
				 "cell, and a space leaves the cell unchanged",
			.IsRequired = true});
	type.Field("Legend", &WriteArguments::Legend,
		{.Note = "The meaning of each letter: a frame's number, the name of an auto tile, or a tile that is flipped or "
				 "rotated: {\"#\": 12, \"g\": \"Grass\", \"/\": {\"Frame\": 3, \"IsFlippedX\": true}}",
			.IsRequired = true});
}

struct ReadArguments
{
	EntityId Entity;
	Cell At;
	int Width = 0;
	int Height = 0;
	bool AutoTiles = false;
};
void Describe(StructBuilder<ReadArguments>& type)
{
	type.Name("ReadArguments");
	type.Field("Entity", &ReadArguments::Entity, {.Note = "The entity with the TileMap", .IsRequired = true});
	type.Field("At", &ReadArguments::At, {.Note = "The top left cell of the area to read"});
	type.Field(
		"Width", &ReadArguments::Width, {.Note = "In cells. Without Width and Height the whole map is read", .Min = 0});
	type.Field("Height", &ReadArguments::Height, {.Note = "In cells, downward", .Min = 0});
	type.Field("AutoTiles", &ReadArguments::AutoTiles,
		{.Note = "True: one letter for all tiles of an auto tile, with its name in the Legend"});
}

struct LegendTile // As TileFields, for one letter.
{
	int Frame = 0;
	bool IsFlippedX = false;
	bool IsFlippedY = false;
	bool IsTurned = false;
};
void Describe(StructBuilder<LegendTile>& type)
{
	type.Name("Tile");
	type.Field("Frame", &LegendTile::Frame, {.Min = Tile::Nothing, .Max = Tile::MostFrames - 1, .IsRequired = true});
	type.Field("IsFlippedX", &LegendTile::IsFlippedX);
	type.Field("IsFlippedY", &LegendTile::IsFlippedY);
	type.Field("IsTurned", &LegendTile::IsTurned);
}

struct CutArguments
{
	AssetId Texture;
	int Distance = 1;
	int Smallest = 2;
	vec2 Pivot{0.5f};
};
void Describe(StructBuilder<CutArguments>& type)
{
	type.Name("CutArguments");
	type.Field("Texture", &CutArguments::Texture, {.IsRequired = true, .AssetKind = Texture::s_AssetKind});
	type.Field("Distance", &CutArguments::Distance,
		{.Note = "Parts that are no further apart than this belong to one frame",
			.Unit = "pixels",
			.Min = 0,
			.Max = 1000});
	type.Field("Smallest", &CutArguments::Smallest,
		{.Note = "Parts that are smaller than this in both directions are ignored", .Unit = "pixels", .Min = 1});
	type.Field("Pivot", &CutArguments::Pivot,
		{.Note = "For all frames: 0.5, 0 is the center of the lower edge, for characters that stand on the ground"});
}

struct ClipArguments
{
	AssetId Texture;
	SpriteClip Clip;
};
void Describe(StructBuilder<ClipArguments>& type)
{
	type.Name("ClipArguments");
	type.Field("Texture", &ClipArguments::Texture, {.IsRequired = true, .AssetKind = Texture::s_AssetKind});
	type.Field("Clip", &ClipArguments::Clip, {.IsRequired = true});
}

struct AutoTileArguments
{
	AssetId Texture;
	std::string Name;
	std::vector<int> Frames;
};
void Describe(StructBuilder<AutoTileArguments>& type)
{
	type.Name("AutoTileArguments");
	type.Field("Texture", &AutoTileArguments::Texture, {.IsRequired = true, .AssetKind = Texture::s_AssetKind});
	type.Field("Name", &AutoTileArguments::Name,
		{.Note = "If the Sheet already has one with this name, the frames are added to it", .IsRequired = true});
	type.Field("Frames", &AutoTileArguments::Frames,
		{.Note = "The numbers of its tiles in any order: edges, corners, centers and variants. Empty tiles are "
				 "ignored",
			.Min = 0,
			.IsRequired = true});
}

struct DrawnFrame
{
	std::vector<std::string> Rows;
};
void Describe(StructBuilder<DrawnFrame>& type)
{
	type.Name("DrawnFrame");
	type.Field("Rows", &DrawnFrame::Rows,
		{.Note = "The rows from top to bottom, one letter for each pixel: [\".##.\", \"####\"]. A period or a space "
				 "is transparent",
			.IsRequired = true});
}

struct DrawArguments
{
	std::string Path;
	std::vector<DrawnFrame> Frames;
	Json Colors = Json::MakeObject();
	float PixelsPerMeter = 0;
	vec2 Pivot{0.5f};
	bool Overwrite = false;
};
void Describe(StructBuilder<DrawArguments>& type)
{
	type.Name("DrawArguments");
	type.Field("Path", &DrawArguments::Path,
		{.Note = "A file that ends in .png, relative to the project's folder: Pictures/Hero.png", .IsRequired = true});
	type.Field("Frames", &DrawArguments::Frames,
		{.Note =
				"All of the same size. Their numbers are 0, 1, 2 in this order, for a SpriteRenderer, a tile or a clip",
			.IsRequired = true});
	type.Field("Colors", &DrawArguments::Colors,
		{.Note = "The color of each letter, with two hexadecimal digits each for red, green, blue and, optionally, "
				 "opacity: {\"#\": \"#3b2f2f\", \"o\": \"#ffffff80\"}",
			.IsRequired = true});
	type.Field("PixelsPerMeter", &DrawArguments::PixelsPerMeter,
		{.Note = "The size in the world. 0: a frame is one meter wide", .Min = 0});
	type.Field("Pivot", &DrawArguments::Pivot,
		{.Note = "For all frames: 0.5, 0 is the center of the lower edge, for characters that stand on the ground"});
	type.Field("Overwrite", &DrawArguments::Overwrite,
		{.Note = "True: an image at Path is replaced. It stays the same asset, with its clips"});
}

struct SheetArguments
{
	AssetId Texture;
	int First = 0;
	int Max = 100;
};
void Describe(StructBuilder<SheetArguments>& type)
{
	type.Name("SheetArguments");
	type.Field("Texture", &SheetArguments::Texture, {.IsRequired = true, .AssetKind = Texture::s_AssetKind});
	type.Field("First", &SheetArguments::First, {.Note = "The number of the first frame that is returned", .Min = 0});
	type.Field("Max", &SheetArguments::Max, {.Note = "The maximum number of frames to return", .Min = 0});
}

// ---------------------------------------------------------------------------------------------------------------------

using Tiles = CellTiles;

ivec2 PlaceOf(const Cell& cell)
{
	return {cell.X, cell.Y};
}

Result<const TileMap*> MapOf(const World& world, EntityId id)
{
	const Entity entity = id ? world.Find(id) : Entity::None;
	if (entity == Entity::None)
		return Error{id ? std::format("there is no entity with the id {}", id.ToText())
						: "an entity with a TileMap is needed, not null"};
	if (const TileMap* map = world.TryGet<TileMap>(entity))
		return map;
	return Error{std::format("\"{}\" has no TileMap. Component.Add gives it one", world.NameOf(entity))};
}

Result<void> CheckTile(Session& session, const TileMap& map, int tile)
{
	const SheetShape& sheet = session.Shapes().SheetOf(map.Texture);
	if (tile == Tile::Nothing || sheet.IsPlain())
		return {};
	return CheckFrame(sheet.Frames, Tile::Unpack(tile).Frame, session.Assets().Find(map.Texture)->Name);
}

// As AutoTileRules::Choose takes it.
Result<int> ReadAutoTile(Session& session, const TileMap& map, const std::string& name)
{
	const SpriteSheet& sheet = session.Shapes().SheetOf(map.Texture).Sheet;
	const auto found = std::ranges::find(sheet.AutoTiles, name, &AutoTile::Name);
	if (found == sheet.AutoTiles.end())
	{
		std::string names;
		for (const AutoTile& tile : sheet.AutoTiles)
			names += (names.empty() ? "" : ", ") + tile.Name;
		return Error{std::format("the Sheet of the map's texture has no auto tile named \"{}\". {}", name,
			names.empty() ? "Sheet.AddAutoTile creates one" : "It has: " + names)};
	}
	if (found->Frames.empty())
		return Error{std::format("the auto tile \"{}\" has no Frames", name)};
	for (const AutoTileFrame& frame : found->Frames)
		if (const Result<void> good = CheckTile(session, map, frame.Frame); !good)
			return Error{std::format("the auto tile \"{}\" cannot be used: {}", name, good.GetError().Message)};
	return AutoTileRules::Choice(static_cast<int>(found - sheet.AutoTiles.begin()));
}

Result<int> ReadTile(Session& session, const TileMap& map, const TileFields& fields)
{
	if ((fields.Frame == TileFields::NotGiven) == fields.AutoTile.empty())
		return Error{"one of Frame and AutoTile is needed, and not both"};
	if (!fields.AutoTile.empty())
	{
		if (fields.IsFlippedX || fields.IsFlippedY || fields.IsTurned)
			return Error{"an AutoTile chooses its frames itself and cannot be flipped or rotated"};
		return ReadAutoTile(session, map, fields.AutoTile);
	}
	const int tile = fields.Frame < 0
						 ? Tile::Nothing
						 : Tile{fields.Frame, fields.IsFlippedX, fields.IsFlippedY, fields.IsTurned}.Pack();
	if (const Result<void> good = CheckTile(session, map, tile); !good)
		return good.GetError();
	return tile;
}

Result<Json> Put(Session& session, EditContext& edit, EntityId id, const Tiles& tiles)
{
	const Entity entity = edit.Scene().Find(id);
	const TileMap& map = *edit.Scene().TryGet<TileMap>(entity);
	const AutoTileRules& rules = session.Shapes().SheetOf(map.Texture).AutoTiles;
	const Result<size_t> changed = edit.PutTiles(entity, rules.IsEmpty() ? tiles : rules.Choose(map, tiles));
	if (!changed)
		return changed.GetError();
	return Json::MakeObject({{"Changed", *changed}});
}

Result<Json> Paint(Session& session, EditContext& edit, const PaintArguments& arguments)
{
	const Result<const TileMap*> map = MapOf(edit.Scene(), arguments.Entity);
	if (!map)
		return map.GetError();
	const Result<int> tile = ReadTile(session, **map, arguments);
	if (!tile)
		return tile.GetError();
	Tiles tiles;
	for (const Cell& cell : arguments.Cells)
		tiles.push_back({PlaceOf(cell), *tile});
	return Put(session, edit, arguments.Entity, tiles);
}

Result<Json> Fill(Session& session, EditContext& edit, const FillArguments& arguments)
{
	const Result<const TileMap*> map = MapOf(edit.Scene(), arguments.Entity);
	if (!map)
		return map.GetError();
	const Result<int> tile = ReadTile(session, **map, arguments);
	if (!tile)
		return tile.GetError();
	const ivec2 first = glm::min(PlaceOf(arguments.From), PlaceOf(arguments.To));
	const ivec2 last = glm::max(PlaceOf(arguments.From), PlaceOf(arguments.To));
	const int64_t width = last.x - first.x + 1, height = last.y - first.y + 1;
	if (width * height > s_MostCellsAtOnce)
		return Error{std::format(
			"{} x {} cells are too many. At most {} can be filled at once", width, height, s_MostCellsAtOnce)};
	Tiles tiles;
	for (int y = first.y; y <= last.y; y++)
		for (int x = first.x; x <= last.x; x++)
			tiles.push_back({ivec2(x, y), *tile});
	return Put(session, edit, arguments.Entity, tiles);
}

Result<Json> Flood(Session& session, EditContext& edit, const FloodArguments& arguments)
{
	const Result<const TileMap*> found = MapOf(edit.Scene(), arguments.Entity);
	if (!found)
		return found.GetError();
	const TileMap& map = **found;
	const Result<int> tile = ReadTile(session, map, arguments);
	if (!tile)
		return tile.GetError();
	const ivec2 start = PlaceOf(arguments.At);
	const Result<std::vector<ivec2>> area = AreaAround(map, start, session.Shapes().SheetOf(map.Texture).AutoTiles);
	if (!area)
		return Error{area.GetError().Message + ". TileMap.Fill fills a rectangle"};
	Tiles tiles;
	for (const ivec2 cell : *area)
		tiles.push_back({cell, *tile});
	return Put(session, edit, arguments.Entity, tiles);
}

// The text has been checked: it came from JSON.
std::vector<std::string> LettersOf(const std::string& text)
{
	std::vector<std::string> letters;
	for (const char byte : text)
		if ((static_cast<unsigned char>(byte) & 0xc0) == 0x80 && !letters.empty())
			letters.back() += byte;
		else
			letters.emplace_back(1, byte);
	return letters;
}

Result<std::map<std::string, int>> ReadLegend(Session& session, const TileMap& map, const Json& legend)
{
	if (!legend.IsObject())
		return Error{"Legend has to be an object: {\"#\": 12}"};
	std::map<std::string, int> tiles{{".", Tile::Nothing}};
	for (const auto& [letter, meaning] : legend.AsObject())
	{
		if (LettersOf(letter).size() != 1 || letter == " ")
			return Error{
				std::format("Legend contains \"{}\", but each name has to be a single letter and not a space", letter)};
		if (meaning.IsString())
		{
			const Result<int> tile = ReadAutoTile(session, map, meaning.AsString());
			if (!tile)
				return Error{std::format("Legend.{}: {}", letter, tile.GetError().Message)};
			tiles[letter] = *tile;
			continue;
		}
		const Json whole = meaning.IsObject() ? meaning : Json::MakeObject({{"Frame", meaning}});
		LegendTile tile;
		if (const Result<void> good = FromJson(TypeOf<LegendTile>(), &tile, whole, "Legend." + letter); !good)
			return good.GetError();
		const int packed =
			tile.Frame < 0 ? Tile::Nothing : Tile{tile.Frame, tile.IsFlippedX, tile.IsFlippedY, tile.IsTurned}.Pack();
		if (const Result<void> good = CheckTile(session, map, packed); !good)
			return Error{std::format("Legend.{}: {}", letter, good.GetError().Message)};
		tiles[letter] = packed;
	}
	return tiles;
}

Result<Json> Write(Session& session, EditContext& edit, const WriteArguments& arguments)
{
	const Result<const TileMap*> map = MapOf(edit.Scene(), arguments.Entity);
	if (!map)
		return map.GetError();
	const Result<std::map<std::string, int>> legend = ReadLegend(session, **map, arguments.Legend);
	if (!legend)
		return legend.GetError();
	Tiles tiles;
	for (size_t row = 0; row < arguments.Rows.size(); row++)
	{
		const std::vector<std::string> letters = LettersOf(arguments.Rows[row]);
		for (size_t column = 0; column < letters.size(); column++)
		{
			if (letters[column] == " ")
				continue;
			const auto found = legend->find(letters[column]);
			if (found == legend->end())
				return Error{std::format("Legend does not contain \"{}\" from row {}", letters[column], row)};
			tiles.push_back(
				{PlaceOf(arguments.At) + ivec2(static_cast<int>(column), -static_cast<int>(row)), found->second});
		}
	}
	return Put(session, edit, arguments.Entity, tiles);
}

// Letters that can be told apart and need no \ in JSON: first those one sees best, then more than any map needs.
std::string LetterOf(size_t number)
{
	static const std::string s_First =
		"#ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+-*/=%&@!?$~^|_:;<>()[]{}";
	if (number < s_First.size())
		return s_First.substr(number, 1);
	// Chinese ones, of which there are two large blocks. What lies between them has gaps, and numbers that are no
	// letters.
	constexpr size_t Common = 20000;
	const size_t left = number - s_First.size();
	std::string out;
	AppendUtf8(out, static_cast<uint32_t>(left < Common ? 0x4e00 + left : 0x20000 + left - Common));
	return out;
}

Result<Json> ReadMap(Session& session, const ReadArguments& arguments)
{
	const Result<const TileMap*> found = MapOf(session.Shown(), arguments.Entity);
	if (!found)
		return found.GetError();
	const TileMap& map = **found;
	const bool isAll = arguments.Width == 0 && arguments.Height == 0;
	if (!isAll && (arguments.Width == 0 || arguments.Height == 0))
		return Error{"Width and Height have to be used together. Leave out both for the whole map"};
	const vec2 size = CellSizeOf(map, ShownShape(session.Shapes().SheetOf(map.Texture).Frames, 0));
	Json out = Json::MakeObject({{"CellSize", ToJson(size)}});
	if (map.IsEmpty() && isAll)
	{
		out.Set("Rows", Json::MakeArray());
		return out;
	}
	ivec2 corner = PlaceOf(arguments.At);
	int64_t width = arguments.Width, height = arguments.Height;
	if (isAll)
	{
		const auto [first, last] = map.Extent();
		corner = ivec2(first.x, last.y);
		width = last.x - first.x + 1;
		height = last.y - first.y + 1;
	}
	if (width * height > s_MostCellsRead)
		return Error{std::format("{} x {} cells from {}, {} are too many. At most {} can be read at once. At, Width "
								 "and Height select a part",
			width, height, corner.x, corner.y, s_MostCellsRead)};

	const AutoTileRules rules = arguments.AutoTiles ? session.Shapes().SheetOf(map.Texture).AutoTiles : AutoTileRules();
	std::map<int, std::string> letters{{Tile::Nothing, "."}};
	Json rows = Json::MakeArray(), legend = Json::MakeObject();
	for (int64_t row = 0; row < height; row++)
	{
		std::string text;
		for (int64_t column = 0; column < width; column++)
		{
			int packed = map.At(corner + ivec2(column, -row));
			if (const int autoTile = rules.Of(packed); autoTile != AutoTileRules::None)
				packed = AutoTileRules::Choice(autoTile);
			const auto [letter, isNew] = letters.try_emplace(packed);
			if (isNew)
			{
				letter->second = LetterOf(letters.size() - 2);
				Json meaning;
				if (packed < Tile::Nothing)
					meaning = rules.NameOf(AutoTileRules::Choice(packed));
				else if (const Tile tile = Tile::Unpack(packed); packed != tile.Frame)
					meaning = ToJson(LegendTile{tile.Frame, tile.IsFlippedX, tile.IsFlippedY, tile.IsTurned});
				else
					meaning = tile.Frame;
				legend.AsObject().push_back({letter->second, std::move(meaning)}); // Set would look for it first.
			}
			text += letter->second;
		}
		rows.Append(std::move(text));
	}
	out.Set("At", Json::MakeArray({corner.x, corner.y}));
	out.Set("Rows", std::move(rows));
	out.Set("Legend", std::move(legend));
	return out;
}

Result<Json> Cut(EditContext& edit, const CutArguments& arguments)
{
	const Result<std::shared_ptr<const Texture>> texture = edit.Assets().Load<Texture>(arguments.Texture);
	if (!texture)
		return texture.GetError();
	const std::string& name = edit.Assets().Find(arguments.Texture)->Name;
	Result<std::vector<SpriteFrame>> frames = FindFrames((*texture)->Picture, arguments.Distance, arguments.Smallest);
	if (!frames)
		return Error{std::format("the texture '{}' {}", name, frames.GetError().Message)};
	for (SpriteFrame& frame : *frames)
		frame.Pivot = arguments.Pivot;
	const size_t count = frames->size();
	const Result<void> good = edit.ChangeAsset(arguments.Texture, Texture::s_AssetKind,
		[&](const Type& type, void* content) -> Result<void>
		{
			if (type.Key != TypeKey<TextureSettings>)
				return Error{std::format("the texture '{}' has no Sheet", name)};
			static_cast<TextureSettings*>(content)->Sheet.Frames = frames.Take();
			return {};
		});
	if (!good)
		return good.GetError();
	return Json::MakeObject({{"Count", count}});
}

Result<Json> SetClip(EditContext& edit, const ClipArguments& arguments)
{
	if (arguments.Clip.Name.empty())
		return Error{"a clip needs a Name, by which a SpriteAnimator plays it"};
	const Result<std::shared_ptr<const Texture>> texture = edit.Assets().Load<Texture>(arguments.Texture);
	if (!texture)
		return texture.GetError();
	const std::string& name = edit.Assets().Find(arguments.Texture)->Name;
	const SpriteSheet& sheet = (*texture)->Settings.Sheet;
	for (const int frame : arguments.Clip.Frames)
		if (!sheet.FrameAt(frame, (*texture)->Size()))
			return Error{std::format("the texture '{}' has no frame {}. Its Sheet has {}, numbered from 0", name, frame,
				sheet.CountFrames((*texture)->Size()))};
	const Result<void> good = edit.ChangeAsset(arguments.Texture, Texture::s_AssetKind,
		[&](const Type& type, void* content) -> Result<void>
		{
			if (type.Key != TypeKey<TextureSettings>)
				return Error{std::format("the texture '{}' has no Sheet", name)};
			std::vector<SpriteClip>& clips = static_cast<TextureSettings*>(content)->Sheet.Clips;
			const auto same = std::ranges::find(clips, arguments.Clip.Name, &SpriteClip::Name);
			if (same == clips.end())
				clips.push_back(arguments.Clip);
			else
				*same = arguments.Clip;
			return {};
		});
	if (!good)
		return good.GetError();
	return Json::MakeObject({{"Seconds", arguments.Clip.Seconds()}});
}

// What is beyond the edges of `frame` if its picture does not tell: the same as with another one for that place, else
// as with all others that have edges.
std::string AgainstOfLike(const std::vector<AutoTileFrame>& others, const AutoTileFrame& frame)
{
	const auto like = std::ranges::find(
		others, ReadSides(frame.Around), [](const AutoTileFrame& other) { return ReadSides(other.Around); });
	if (like != others.end())
		return like->Against;
	std::optional<std::string> all;
	for (const AutoTileFrame& other : others)
		if (ReadSides(other.Around) != TileSide::All && all.value_or(other.Against) == other.Against)
			all = other.Against;
		else if (ReadSides(other.Around) != TileSide::All)
			return "";
	return all.value_or("");
}

Result<Json> AddAutoTile(EditContext& edit, const AutoTileArguments& arguments)
{
	if (arguments.Name.empty())
		return Error{"an auto tile needs a Name"};
	const Result<std::shared_ptr<const Texture>> texture = edit.Assets().Load<Texture>(arguments.Texture);
	if (!texture)
		return texture.GetError();
	const std::string& name = edit.Assets().Find(arguments.Texture)->Name;
	if ((*texture)->IsHdr())
		return Error{std::format("the texture '{}' has no Sheet", name)};
	const Image& picture = (*texture)->Picture;
	SpriteSheet sheet = (*texture)->Settings.Sheet;
	std::vector<int> frames;
	const auto isGiven = [&](int frame) { return std::ranges::find(frames, frame) != frames.end(); };
	for (const int frame : arguments.Frames)
		if (!sheet.FrameAt(frame, (*texture)->Size()))
			return Error{std::format("the texture '{}' has no frame {}. Its Sheet has {}, numbered from 0", name, frame,
				sheet.CountFrames((*texture)->Size()))};
		else if (!isGiven(frame))
			frames.push_back(frame);
	if (frames.size() > s_MostAutoTileFrames)
		return Error{std::format(
			"{} frames are more than the {} that can be added at once", frames.size(), s_MostAutoTileFrames)};
	const auto same = std::ranges::find(sheet.AutoTiles, arguments.Name, &AutoTile::Name);
	FoundAutoTile found = FindAutoTile(picture, sheet, frames);
	std::vector<AutoTileFrame> before; // That it has and keeps.
	if (same != sheet.AutoTiles.end())
	{
		std::ranges::copy_if(same->Frames, std::back_inserter(before),
			[&](const AutoTileFrame& frame) { return !isGiven(frame.Frame); });
		// Together with these more can be told, or it turns out that nothing can be told for sure.
		std::vector<int> all;
		for (const AutoTileFrame& frame : before)
			all.push_back(frame.Frame);
		all.insert(all.end(), frames.begin(), frames.end());
		FoundAutoTile whole = FindAutoTile(picture, sheet, all);
		if (!found.IsCompared)
			found.IsSure = whole.IsSure;
		if (whole.IsSure)
		{
			std::erase_if(whole.Frames, [&](const AutoTileFrame& frame) { return !isGiven(frame.Frame); });
			found = std::move(whole);
		}
	}
	if (found.Frames.empty())
		return Error{"all of the Frames are empty"};

	AutoTile added{.Name = arguments.Name, .Frames = found.Frames, .JoinsWith = {}};
	AutoTile whole = added;
	whole.Frames.insert(whole.Frames.end(), before.begin(), before.end());
	const auto isCenter = [](const AutoTileFrame& frame) { return ReadSides(frame.Around) == TileSide::All; };
	// Those that show something beyond their edges. An auto tile can also have some for where nothing is.
	const auto edgesOf = [&](const AutoTile& tile, const std::vector<AutoTileFrame>& frames)
	{
		std::vector<AutoTileFrame> edges;
		for (const AutoTileFrame& frame : frames)
			if (!isCenter(frame) && FindAgainst(picture, sheet, tile, std::span(&frame, 1)) != "")
				edges.push_back(frame);
		return edges;
	};
	const auto isIn = [](const std::vector<AutoTileFrame>& frames, const AutoTileFrame& frame)
	{ return std::ranges::find(frames, frame) != frames.end(); };
	const std::vector<AutoTileFrame> edges = edgesOf(whole, added.Frames);
	const std::optional<std::string> against = FindAgainst(picture, sheet, whole, edges);
	Json rows = Json::MakeArray();
	for (AutoTileFrame& frame : added.Frames)
	{
		if (isIn(edges, frame))
			frame.Against = against ? *against : AgainstOfLike(before, frame);
		rows.Append(ToJson(frame));
	}
	// A frame belongs to one auto tile only: to the last one it was given to.
	for (AutoTile& tile : sheet.AutoTiles)
		std::erase_if(tile.Frames, [&](const AutoTileFrame& frame) { return isGiven(frame.Frame); });
	if (same == sheet.AutoTiles.end())
		sheet.AutoTiles.push_back(added);
	else
		same->Frames.insert(same->Frames.end(), added.Frames.begin(), added.Frames.end());
	// Those that were there first could not know that this is what they show beyond their edges, and neither could this
	// one's own without a center.
	const bool wasWithoutCenter = std::ranges::none_of(before, isCenter);
	for (AutoTile& tile : sheet.AutoTiles)
	{
		const bool isItself = tile.Name == added.Name;
		if ((isItself && !wasWithoutCenter) ||
			!std::ranges::all_of(tile.Frames, [](const AutoTileFrame& frame) { return frame.Against.empty(); }))
			continue;
		const std::vector<AutoTileFrame> its = edgesOf(tile, tile.Frames);
		const std::string shown = FindAgainst(picture, sheet, tile, its).value_or("");
		if (isItself || shown == added.Name)
			for (AutoTileFrame& frame : tile.Frames)
				if (isIn(its, frame))
					frame.Against = shown;
	}

	const Result<void> good = edit.ChangeAsset(arguments.Texture, Texture::s_AssetKind,
		[&](const Type& type, void* content) -> Result<void>
		{
			if (type.Key != TypeKey<TextureSettings>)
				return Error{std::format("the texture '{}' has no Sheet", name)};
			static_cast<TextureSettings*>(content)->Sheet.AutoTiles = sheet.AutoTiles;
			return {};
		});
	if (!good)
		return good.GetError();
	return Json::MakeObject({{"Name", arguments.Name}, {"Frames", std::move(rows)}, {"IsSure", found.IsSure}});
}

using Pixel = std::array<uint8_t, 4>;

Result<std::map<std::string, Pixel>> ReadColors(const Json& colors)
{
	if (!colors.IsObject())
		return Error{"Colors has to be an object, such as {\"#\": \"#3b2f2f\"}"};
	std::map<std::string, Pixel> pixels{{".", {}}, {" ", {}}};
	for (const auto& [letter, color] : colors.AsObject())
	{
		if (LettersOf(letter).size() != 1)
			return Error{std::format("Colors contains '{}', which is not a single letter", letter)};
		const std::string text = color.IsString() ? color.AsString() : std::string();
		Pixel pixel{0, 0, 0, 255};
		bool isColor = text.starts_with('#') && (text.size() == 7 || text.size() == 9);
		for (size_t i = 0; isColor && 1 + i * 2 < text.size(); i++)
		{
			const char* const from = text.data() + 1 + i * 2;
			const auto [end, problem] = std::from_chars(from, from + 2, pixel[i], 16);
			isColor = problem == std::errc() && end == from + 2;
		}
		if (!isColor)
			return Error{std::format(
				"Colors.{} has to be in the form \"#3b2f2f\", or \"#3b2f2f80\" with the opacity at the end", letter)};
		pixels[letter] = pixel;
	}
	return pixels;
}

// Side by side, sixteen in a row or as many as there is room for.
Result<Image> DrawFrames(const DrawArguments& arguments, uvec2& size)
{
	const Result<std::map<std::string, Pixel>> pixels = ReadColors(arguments.Colors);
	if (!pixels)
		return pixels.GetError();
	if (arguments.Frames.empty() || arguments.Frames[0].Rows.empty() || arguments.Frames[0].Rows[0].empty())
		return Error{"there is nothing to draw. Frames needs at least one frame with Rows"};
	size = {static_cast<uint32_t>(LettersOf(arguments.Frames[0].Rows[0]).size()),
		static_cast<uint32_t>(arguments.Frames[0].Rows.size())};
	const uint32_t count = static_cast<uint32_t>(arguments.Frames.size());
	const uint32_t columns = std::clamp(s_MostPixels / size.x, 1u, std::min(count, 16u)),
				   rows = (count + columns - 1) / columns;
	if (size.x * columns > s_MostPixels || size.y * rows > s_MostPixels)
		return Error{std::format("{} frames of {} x {} pixels do not fit into an image of {} x {}", count, size.x,
			size.y, s_MostPixels, s_MostPixels)};
	Image image(size.x * columns, size.y * rows);
	for (uint32_t number = 0; number < count; number++)
	{
		const std::vector<std::string>& lines = arguments.Frames[number].Rows;
		if (lines.size() != size.y)
			return Error{std::format("Frames[{}] has {} rows, but the first one has {}. All frames need the same size",
				number, lines.size(), size.y)};
		for (uint32_t y = 0; y < size.y; y++)
		{
			const std::vector<std::string> letters = LettersOf(lines[y]);
			if (letters.size() != size.x)
				return Error{std::format("Frames[{}].Rows[{}] has {} letters, not {} like the first row", number, y,
					letters.size(), size.x)};
			for (uint32_t x = 0; x < size.x; x++)
			{
				const auto pixel = pixels->find(letters[x]);
				if (pixel == pixels->end())
					return Error{std::format(
						"Frames[{}].Rows[{}] contains '{}', which is not in Colors", number, y, letters[x])};
				std::ranges::copy(
					pixel->second, image.At(number % columns * size.x + x, number / columns * size.y + y));
			}
		}
	}
	return image;
}

Result<Json> Draw(Session& session, const DrawArguments& arguments)
{
	if (!session.Project())
		return Error{std::string(NoProjectIsOpen)};
	AssetDatabase& assets = session.Assets();
	const Result<std::filesystem::path> path = assets.PlaceOf(arguments.Path);
	if (!path)
		return path.GetError();
	if (path->extension() != ".png")
		return Error{"the name of the image file has to end in .png", arguments.Path};
	std::error_code code;
	if (!arguments.Overwrite && std::filesystem::exists(*path, code))
		return Error{"already exists. Overwrite: true replaces it", session.NameFile(*path)};
	uvec2 size(0);
	const Result<Image> image = DrawFrames(arguments, size);
	if (!image)
		return image.GetError();
	// Its clips and what is solid of its tiles stay. How it was cut before does not, and what is wrong is said while
	// nothing has been changed yet.
	const std::string name = session.NameFile(*path);
	AnyValue values(TypeOf<TextureSettings>());
	if (const AssetEntry* const before = assets.FindFile(name))
		if (Result<AnyValue> own = assets.ReadValues(before->Id))
			values = own.Take();
	const float perMetre = arguments.PixelsPerMeter > 0 ? arguments.PixelsPerMeter : static_cast<float>(size.x);
	const Json none = Json::MakeArray({0, 0});
	if (const Result<void> good = SetFields(TypeOf<TextureSettings>(), values.Data(),
			Json::MakeObject(
				{{"Filter", "Pixelated"}, {"Sheet.CellSize", ToJson(vec2(size))}, {"Sheet.PixelsPerMeter", perMetre},
					{"Sheet.Pivot", ToJson(arguments.Pivot)}, {"Sheet.Margin", none}, {"Sheet.Spacing", none},
					{"Sheet.Border", Json::MakeArray({0, 0, 0, 0})}, {"Sheet.Frames", Json::MakeArray()}}),
			"");
		!good)
		return good.GetError();
	if (const Result<void> good = SavePng(*path, *image); !good)
		return good.GetError();
	assets.Refresh();
	const AssetEntry* const entry = assets.FindFile(name);
	if (!entry)
		return Error{"was written, but is not a valid asset", name};
	if (const Result<void> good = assets.WriteValues(entry->Id, values); !good)
		return good.GetError();
	return Json::MakeObject({{"Asset", entry->Id.ToText()}, {"Path", name}, {"Count", arguments.Frames.size()},
		{"FrameSize", Json::MakeArray({size.x, size.y})}});
}

Result<Json> ReadSheet(Session& session, const SheetArguments& arguments)
{
	if (const Result<const AssetEntry*> found = session.Assets().Expect(arguments.Texture, Texture::s_AssetKind);
		!found)
		return found.GetError();
	if (const auto texture = session.Assets().Load<Texture>(arguments.Texture); !texture)
		return texture.GetError();
	const SheetShape& shape = session.Shapes().SheetOf(arguments.Texture);
	session.Assets().CloseFiles();
	const SpriteSheet& sheet = shape.Sheet;
	Json out = Json::MakeObject({{"Picture", ToJson(vec2(shape.Picture))}, {"PixelsPerMeter", sheet.PixelsPerMeter},
		{"Count", shape.Frames.size()}});
	if (sheet.Frames.empty())
	{
		const uvec2 cells = sheet.Cells(shape.Picture);
		out.Set("Columns", cells.x);
		out.Set("Rows", cells.y);
	}
	Json frames = Json::MakeArray();
	const int count = static_cast<int>(shape.Frames.size());
	for (int i = arguments.First; i < count && i - arguments.First < arguments.Max; i++)
	{
		Json one = Json::MakeObject({{"Frame", i}});
		if (const std::optional<SpriteFrame> frame = sheet.FrameAt(i, shape.Picture))
		{
			if (!frame->Name.empty())
				one.Set("Name", frame->Name);
			one.Set("At", ToJson(frame->At));
			one.Set("Size", ToJson(frame->Size));
			one.Set("SizeInMeters", ToJson(shape.Frames[static_cast<size_t>(i)].Size));
		}
		else
			one.Set("Problem", "extends beyond the image");
		frames.Append(std::move(one));
	}
	out.Set("Frames", std::move(frames));
	Json clips = Json::MakeArray();
	for (const SpriteClip& clip : sheet.Clips)
		clips.Append(ToJson(clip));
	out.Set("Clips", std::move(clips));
	Json autoTiles = Json::MakeArray();
	for (const AutoTile& tile : sheet.AutoTiles)
		autoTiles.Append(ToJson(tile));
	out.Set("AutoTiles", std::move(autoTiles));
	return out;
}

} // namespace

void AddSpriteCommands(CommandRegistry& commands, Session& session)
{
	commands.AddQuery<SheetArguments>(
		{"Sheet.Read", "Read sheet",
			"Returns the frames of a texture, which sprites and tiles refer to by their numbers, its clips and its "
			"auto tiles. Cells are numbered row by row from the top left. Asset.Set changes how the texture is sliced, "
			"as in {\"Sheet.CellSize\": [16, 16], \"Sheet.PixelsPerMeter\": 16, \"Filter\": \"Pixelated\"}, or use "
			"Sheet.Slice."},
		[&](const SheetArguments& arguments) { return ReadSheet(session, arguments); });
	commands.AddAction<DrawArguments>(
		{"Sheet.Draw", "Draw image",
			"Creates a small image from letters and writes it to the project as an asset: characters, tiles and icons "
			"in pixel art. Several Frames make a sheet, for tiles or for an animation, which gets a clip by "
			"Sheet.SetClip. Returns the Asset, for a SpriteRenderer, a TileMap or an Image."},
		[&](const DrawArguments& arguments) { return Draw(session, arguments); });
	commands.AddEdit<CutArguments>(
		{"Sheet.Slice", "Slice into frames",
			"Finds the frames of a texture by the empty space between them, and sets them as its Sheet.Frames, row by "
			"row. For sheets with images of different sizes; if all have the same size, use Sheet.CellSize. Returns "
			"their Count, and Sheet.Read their positions."},
		Cut);
	commands.AddEdit<ClipArguments>(
		{"Sheet.SetClip", "Set clip",
			"Creates a clip from frames of a texture's Sheet, or replaces the clip with the same Name. A Clip is "
			"{\"Name\": \"Walk\", \"Frames\": [0, 1, 2, 1], \"Rate\": 8, \"Events\": [[1, \"Step\"]]}. A "
			"SpriteAnimator on the entity with the SpriteRenderer plays it by its Name. Returns its duration in "
			"Seconds."},
		SetClip);
	commands.AddEdit<AutoTileArguments>(
		{"Sheet.AddAutoTile", "Add auto tile",
			"Creates ground or walls from tiles in a texture's Sheet, whose edges and corners are then chosen "
			"automatically while painting a TileMap: TileMap.Paint, Fill, FloodFill and Write accept its Name, and so "
			"does Put in Lua. The tiles are recognized by the pixels at their borders, in any order, for layouts of 9, "
			"13, 16 or 47 tiles, or by their arrangement if the pixels are not enough. Returns the number of each "
			"frame "
			"and Around: three rows, with # where the auto tile continues. IsSure false: check them. Change them with "
			"Asset.Set, as in {\"Sheet.AutoTiles[Grass].Frames\": [[12, \"... .## .##\"], [13, \"### ### ###\"]]}; "
			"frames with the same Around are variants."},
		AddAutoTile);

	commands.AddQuery<ReadArguments>(
		{"TileMap.Read", "Read tiles",
			"Returns the cells of a TileMap in the format that TileMap.Write uses: Rows of letters from top to bottom, "
			"the cell At which they start, and a Legend with the meaning of each letter. CellSize is in meters: the "
			"cell [x, y] starts x times that to the right of the entity and y times above it."},
		[&](const ReadArguments& arguments) { return ReadMap(session, arguments); });
	commands.AddEdit<WriteArguments>({"TileMap.Write", "Write tiles",
										 "Writes tiles to a TileMap from rows of text, for whole levels at once. "
										 "Returns how many cells were Changed."},
		[&](EditContext& edit, const WriteArguments& arguments) { return Write(session, edit, arguments); });
	commands.AddEdit<PaintArguments>(
		{"TileMap.Paint", "Paint tiles",
			"Puts one tile or auto tile into each of the Cells. Returns how many were Changed. Where an auto tile is "
			"added or removed, its neighbors change as well."},
		[&](EditContext& edit, const PaintArguments& arguments) { return Paint(session, edit, arguments); });
	commands.AddEdit<FillArguments>(
		{"TileMap.Fill", "Fill rectangle with tiles",
			"Fills a rectangle with one tile or auto tile. Returns how many cells were Changed."},
		[&](EditContext& edit, const FillArguments& arguments) { return Fill(session, edit, arguments); });
	commands.AddEdit<FloodArguments>(
		{"TileMap.FloodFill", "Flood fill with tiles",
			"Replaces the tile in the cell At and in all connected cells with the same tile. All tiles of an auto tile "
			"count as the same. Empty cells are only filled if they are enclosed by tiles. Returns how many were "
			"Changed."},
		[&](EditContext& edit, const FloodArguments& arguments) { return Flood(session, edit, arguments); });
}

} // namespace Engine::Editor
