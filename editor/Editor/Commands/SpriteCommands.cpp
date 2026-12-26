#include "Editor/Commands/SpriteCommands.h"

#include "Editor/Commands/Answers.h"
#include "Editor/Session.h"
#include "Engine/Assets/Texture.h"
#include "Engine/Core/Text.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <format>
#include <map>
#include <unordered_set>

namespace Engine::Editor
{

namespace
{

constexpr int s_MostCells = 1 << 18; // At once. More would be a slip, and the answer would take seconds.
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
		.Note("As in [3, -2]: the third to the right of the entity's own cell and the second below it")
		.Row();
	type.Field("X", &Cell::X, {.Min = -Tile::FarthestCell, .Max = Tile::FarthestCell - 1});
	type.Field("Y", &Cell::Y, {.Min = -Tile::FarthestCell, .Max = Tile::FarthestCell - 1});
}

struct TileFields
{
	EntityId Entity;
	int Frame = 0;
	bool IsFlippedX = false;
	bool IsFlippedY = false;
	bool IsTurned = false;

	int Pack() const { return Frame < 0 ? Tile::Nothing : Tile{Frame, IsFlippedX, IsFlippedY, IsTurned}.Pack(); }
};
template <class T>
void DescribeTile(StructBuilder<T>& type)
{
	type.Field("Frame", static_cast<int T::*>(&TileFields::Frame),
		{.Note = "Its number in the Sheet of the map's texture. -1: nothing, so what is there is taken away",
			.Min = Tile::Nothing,
			.Max = Tile::MostFrames - 1,
			.IsRequired = true});
	type.Field("IsFlippedX", static_cast<bool T::*>(&TileFields::IsFlippedX));
	type.Field("IsFlippedY", static_cast<bool T::*>(&TileFields::IsFlippedY));
	type.Field("IsTurned", static_cast<bool T::*>(&TileFields::IsTurned),
		{.Note = "By a quarter, counter-clockwise, after it was flipped"});
}
template <class T>
void DescribeMap(StructBuilder<T>& type)
{
	type.Field("Entity", static_cast<EntityId T::*>(&TileFields::Entity),
		{.Note = "The one with the TileMap", .IsRequired = true});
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
	type.Field("To", &FillArguments::To, {.Note = "The opposite corner, which is filled as well", .IsRequired = true});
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
	type.Field("Entity", &WriteArguments::Entity, {.Note = "The one with the TileMap", .IsRequired = true});
	type.Field("At", &WriteArguments::At, {.Note = "The cell of the first letter of the first row"});
	type.Field("Rows", &WriteArguments::Rows,
		{.Note = "The uppermost first, one letter for each cell: [\"..##\", \"####\"]. A point is nothing, and a space "
				 "leaves what is there",
			.IsRequired = true});
	type.Field("Legend", &WriteArguments::Legend,
		{.Note =
				"What each letter stands for, a frame's number or a tile that is flipped or turned: {\"#\": 12, \"/\": "
				"{\"Frame\": 3, \"IsFlippedX\": true}}",
			.IsRequired = true});
}

struct ReadArguments
{
	EntityId Entity;
	Cell At;
	int Width = 0;
	int Height = 0;
};
void Describe(StructBuilder<ReadArguments>& type)
{
	type.Name("ReadArguments");
	type.Field("Entity", &ReadArguments::Entity, {.Note = "The one with the TileMap", .IsRequired = true});
	type.Field("At", &ReadArguments::At, {.Note = "The upper left cell of what is read"});
	type.Field("Width", &ReadArguments::Width,
		{.Note = "In cells. Without Width and Height all of the map is read, wherever it is", .Min = 0});
	type.Field("Height", &ReadArguments::Height, {.Note = "In cells, downwards", .Min = 0});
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
		{.Note = "What lies no further apart is one frame", .Unit = "pixels", .Min = 0, .Max = 1000});
	type.Field("Smallest", &CutArguments::Smallest,
		{.Note = "What is smaller than this both ways is left out", .Unit = "pixels", .Min = 1});
	type.Field("Pivot", &CutArguments::Pivot,
		{.Note = "Of all frames: 0.5, 0 is the middle of the lower side, for figures that stand on the ground"});
}

struct DrawnFrame
{
	std::vector<std::string> Rows;
};
void Describe(StructBuilder<DrawnFrame>& type)
{
	type.Name("DrawnFrame");
	type.Field("Rows", &DrawnFrame::Rows,
		{.Note = "The uppermost first, one letter for each pixel: [\".##.\", \"####\"]. A point or a space is nothing",
			.IsRequired = true});
}

struct DrawArguments
{
	std::string Path;
	std::vector<DrawnFrame> Frames;
	Json Colors = Json::MakeObject();
	float PixelsPerMetre = 0;
	vec2 Pivot{0.5f};
	bool Overwrite = false;
};
void Describe(StructBuilder<DrawArguments>& type)
{
	type.Name("DrawArguments");
	type.Field("Path", &DrawArguments::Path,
		{.Note = "A file that ends in .png, from the project's folder: Pictures/Hero.png", .IsRequired = true});
	type.Field("Frames", &DrawArguments::Frames,
		{.Note = "All of one size. Their numbers are 0, 1, 2 in this order, for a SpriteRenderer, a tile or a clip",
			.IsRequired = true});
	type.Field("Colors", &DrawArguments::Colors,
		{.Note = "What each letter stands for, with two digits for red, green, blue and, if it is not to cover all, "
				 "opacity: {\"#\": \"#3b2f2f\", \"o\": \"#ffffff80\"}",
			.IsRequired = true});
	type.Field("PixelsPerMetre", &DrawArguments::PixelsPerMetre,
		{.Note = "How large it is in the world. 0: a frame is one metre wide", .Min = 0});
	type.Field("Pivot", &DrawArguments::Pivot,
		{.Note = "Of all frames: 0.5, 0 is the middle of the lower side, for figures that stand on the ground"});
	type.Field("Overwrite", &DrawArguments::Overwrite,
		{.Note = "True: a picture at Path may be replaced. It stays the same asset, with its clips"});
}

struct SheetArguments
{
	AssetId Texture;
	int First = 0;
	int Most = 100;
};
void Describe(StructBuilder<SheetArguments>& type)
{
	type.Name("SheetArguments");
	type.Field("Texture", &SheetArguments::Texture, {.IsRequired = true, .AssetKind = Texture::s_AssetKind});
	type.Field("First", &SheetArguments::First, {.Note = "The number of the first frame that is returned", .Min = 0});
	type.Field("Most", &SheetArguments::Most, {.Note = "At most so many frames are returned", .Min = 0});
}

// ---------------------------------------------------------------------------------------------------------------------

using Tiles = std::vector<std::pair<ivec2, int>>;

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

Result<Json> Put(EditContext& edit, EntityId entity, const Tiles& tiles)
{
	const Result<size_t> changed = edit.PutTiles(edit.Scene().Find(entity), tiles);
	if (!changed)
		return changed.GetError();
	return Json::MakeObject({{"Changed", *changed}});
}

Result<Json> Paint(Session& session, EditContext& edit, const PaintArguments& arguments)
{
	const Result<const TileMap*> map = MapOf(edit.Scene(), arguments.Entity);
	if (!map)
		return map.GetError();
	if (const Result<void> good = CheckTile(session, **map, arguments.Pack()); !good)
		return good.GetError();
	Tiles tiles;
	for (const Cell& cell : arguments.Cells)
		tiles.push_back({PlaceOf(cell), arguments.Pack()});
	return Put(edit, arguments.Entity, tiles);
}

Result<Json> Fill(Session& session, EditContext& edit, const FillArguments& arguments)
{
	const Result<const TileMap*> map = MapOf(edit.Scene(), arguments.Entity);
	if (!map)
		return map.GetError();
	if (const Result<void> good = CheckTile(session, **map, arguments.Pack()); !good)
		return good.GetError();
	const ivec2 first = glm::min(PlaceOf(arguments.From), PlaceOf(arguments.To));
	const ivec2 last = glm::max(PlaceOf(arguments.From), PlaceOf(arguments.To));
	const int64_t width = last.x - first.x + 1, height = last.y - first.y + 1;
	if (width * height > s_MostCells)
		return Error{
			std::format("{} x {} cells are more than the {} that can be filled at once", width, height, s_MostCells)};
	Tiles tiles;
	for (int y = first.y; y <= last.y; y++)
		for (int x = first.x; x <= last.x; x++)
			tiles.push_back({ivec2(x, y), arguments.Pack()});
	return Put(edit, arguments.Entity, tiles);
}

Result<Json> Flood(Session& session, EditContext& edit, const FloodArguments& arguments)
{
	const Result<const TileMap*> found = MapOf(edit.Scene(), arguments.Entity);
	if (!found)
		return found.GetError();
	const TileMap& map = **found;
	if (const Result<void> good = CheckTile(session, map, arguments.Pack()); !good)
		return good.GetError();
	const ivec2 start = PlaceOf(arguments.At);
	const int before = map.At(start);
	const auto [first, last] = map.Extent();
	const auto numberOf = [](ivec2 cell) { return uint64_t(uint32_t(cell.y)) << 32 | uint32_t(cell.x); };
	Tiles tiles{{start, arguments.Pack()}};
	std::unordered_set<uint64_t> seen{numberOf(start)};
	for (size_t i = 0; i < tiles.size(); i++)
	{
		const ivec2 cell = tiles[i].first;
		if (before == Tile::Nothing && (cell.x <= first.x || cell.y <= first.y || cell.x >= last.x || cell.y >= last.y))
			return Error{
				std::format("the empty cells around {}, {} are not enclosed by tiles: they go on past the map's "
							"edge. TileMap.Fill fills a rectangle",
					start.x, start.y)};
		if (tiles.size() > static_cast<size_t>(s_MostCells))
			return Error{std::format("the area around {}, {} has more than the {} cells that can be filled at once",
				start.x, start.y, s_MostCells)};
		for (const ivec2 way : {ivec2(1, 0), ivec2(-1, 0), ivec2(0, 1), ivec2(0, -1)})
			if (map.At(cell + way) == before && seen.insert(numberOf(cell + way)).second)
				tiles.push_back({cell + way, arguments.Pack()});
	}
	return Put(edit, arguments.Entity, tiles);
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
			return Error{std::format("Legend names \"{}\", but each of its names is one letter and no space", letter)};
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
				return Error{std::format("Legend does not say what \"{}\" in row {} is", letters[column], row)};
			tiles.push_back(
				{PlaceOf(arguments.At) + ivec2(static_cast<int>(column), -static_cast<int>(row)), found->second});
		}
	}
	return Put(edit, arguments.Entity, tiles);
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
		return Error{"Width and Height are needed both, or none of them for all of the map"};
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
		return Error{std::format("{} x {} cells from {}, {} on are more than the {} that can be read at once. At, "
								 "Width and Height read a part",
			width, height, corner.x, corner.y, s_MostCellsRead)};

	std::map<int, std::string> letters{{Tile::Nothing, "."}};
	Json rows = Json::MakeArray(), legend = Json::MakeObject();
	for (int64_t row = 0; row < height; row++)
	{
		std::string text;
		for (int64_t column = 0; column < width; column++)
		{
			const int packed = map.At(corner + ivec2(column, -row));
			const auto [letter, isNew] = letters.try_emplace(packed);
			if (isNew)
			{
				letter->second = LetterOf(letters.size() - 2);
				const Tile tile = Tile::Unpack(packed);
				Json meaning = tile.Frame;
				if (packed != tile.Frame)
					meaning = ToJson(LegendTile{tile.Frame, tile.IsFlippedX, tile.IsFlippedY, tile.IsTurned});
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

using Pixel = std::array<uint8_t, 4>;

Result<std::map<std::string, Pixel>> ReadColors(const Json& colors)
{
	if (!colors.IsObject())
		return Error{"Colors has to be an object, as {\"#\": \"#3b2f2f\"}"};
	std::map<std::string, Pixel> pixels{{".", {}}, {" ", {}}};
	for (const auto& [letter, color] : colors.AsObject())
	{
		if (LettersOf(letter).size() != 1)
			return Error{std::format("Colors has '{}', which is not one letter", letter)};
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
			return Error{
				std::format("Colors.{} has to be as \"#3b2f2f\", or \"#3b2f2f80\" with the opacity last", letter)};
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
		return Error{"there is nothing to draw. Frames has to have at least one, with Rows"};
	size = {static_cast<uint32_t>(LettersOf(arguments.Frames[0].Rows[0]).size()),
		static_cast<uint32_t>(arguments.Frames[0].Rows.size())};
	const uint32_t count = static_cast<uint32_t>(arguments.Frames.size());
	const uint32_t columns = std::clamp(s_MostPixels / size.x, 1u, std::min(count, 16u)),
				   rows = (count + columns - 1) / columns;
	if (size.x * columns > s_MostPixels || size.y * rows > s_MostPixels)
		return Error{std::format("{} frames of {} x {} pixels are more than fit into a picture of {} x {}", count,
			size.x, size.y, s_MostPixels, s_MostPixels)};
	Image image(size.x * columns, size.y * rows);
	for (uint32_t number = 0; number < count; number++)
	{
		const std::vector<std::string>& lines = arguments.Frames[number].Rows;
		if (lines.size() != size.y)
			return Error{std::format("Frames[{}] has {} rows, but the first one has {}. All have to be of one size",
				number, lines.size(), size.y)};
		for (uint32_t y = 0; y < size.y; y++)
		{
			const std::vector<std::string> letters = LettersOf(lines[y]);
			if (letters.size() != size.x)
				return Error{std::format("Frames[{}].Rows[{}] has {} letters, and not {} as the first row", number, y,
					letters.size(), size.x)};
			for (uint32_t x = 0; x < size.x; x++)
			{
				const auto pixel = pixels->find(letters[x]);
				if (pixel == pixels->end())
					return Error{
						std::format("Frames[{}].Rows[{}] has a '{}', which is not in Colors", number, y, letters[x])};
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
		return Error{"the name of the picture's file has to end in .png", arguments.Path};
	std::error_code code;
	if (!arguments.Overwrite && std::filesystem::exists(*path, code))
		return Error{"is there already. Overwrite: true replaces it", session.NameFile(*path)};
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
	const float perMetre = arguments.PixelsPerMetre > 0 ? arguments.PixelsPerMetre : static_cast<float>(size.x);
	const Json none = Json::MakeArray({0, 0});
	if (const Result<void> good = SetFields(TypeOf<TextureSettings>(), values.Data(),
			Json::MakeObject(
				{{"Filter", "Pixelated"}, {"Sheet.CellSize", ToJson(vec2(size))}, {"Sheet.PixelsPerMetre", perMetre},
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
		return Error{"was written, but is no asset", name};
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
	Json out = Json::MakeObject({{"Picture", ToJson(vec2(shape.Picture))}, {"PixelsPerMetre", sheet.PixelsPerMetre},
		{"Count", shape.Frames.size()}});
	if (sheet.Frames.empty())
	{
		const uvec2 cells = sheet.Cells(shape.Picture);
		out.Set("Columns", cells.x);
		out.Set("Rows", cells.y);
	}
	Json frames = Json::MakeArray();
	const int count = static_cast<int>(shape.Frames.size());
	for (int i = arguments.First; i < count && i - arguments.First < arguments.Most; i++)
	{
		Json one = Json::MakeObject({{"Frame", i}});
		if (const std::optional<SpriteFrame> frame = sheet.FrameAt(i, shape.Picture))
		{
			if (!frame->Name.empty())
				one.Set("Name", frame->Name);
			one.Set("At", ToJson(frame->At));
			one.Set("Size", ToJson(frame->Size));
			one.Set("SizeInMetres", ToJson(shape.Frames[static_cast<size_t>(i)].Size));
		}
		else
			one.Set("Problem", "reaches out of the picture");
		frames.Append(std::move(one));
	}
	out.Set("Frames", std::move(frames));
	Json clips = Json::MakeArray();
	for (const SpriteClip& clip : sheet.Clips)
		clips.Append(ToJson(clip));
	out.Set("Clips", std::move(clips));
	return out;
}

} // namespace

void AddSpriteCommands(CommandRegistry& commands, Session& session)
{
	commands.AddQuery<SheetArguments>(
		{"Sheet.Read", "Read sheet",
			"The frames of a texture, which sprites and tiles name by their numbers, and its clips. Cells are numbered "
			"row by row from the upper left one. How it is cut is changed by Asset.Set, as in {\"Sheet.CellSize\": "
			"[16, 16], \"Sheet.PixelsPerMetre\": 16, \"Filter\": \"Pixelated\"}, or by Sheet.Cut."},
		[&](const SheetArguments& arguments) { return ReadSheet(session, arguments); });
	commands.AddAction<DrawArguments>(
		{"Sheet.Draw", "Draw a picture",
			"Makes a small picture out of letters and writes it into the project as an asset: figures, tiles and signs "
			"in pixel art. Several Frames are a sheet, for tiles or for a movement, which gets a clip by Asset.Set: "
			"{\"Sheet.Clips\": [{\"Name\": \"Walk\", \"Frames\": [0, 1, 2], \"Rate\": 8}]}. The answer has the Asset, "
			"for a SpriteRenderer, a TileMap or a Picture."},
		[&](const DrawArguments& arguments) { return Draw(session, arguments); });
	commands.AddEdit<CutArguments>(
		{"Sheet.Cut", "Cut into frames",
			"Finds the frames of a texture by what is empty between them, and sets them as its Sheet.Frames, row by "
			"row. For pictures of different sizes in one; where all are of one size, Sheet.CellSize is better. Returns "
			"their Count, and Sheet.Read where they are."},
		Cut);

	commands.AddQuery<ReadArguments>(
		{"TileMap.Read", "Read tiles",
			"What is in the cells of a TileMap, as TileMap.Write takes it: Rows of letters from the uppermost one, the "
			"cell At where they begin, and a Legend with what each letter is. CellSize is in metres: the cell [x, y] "
			"begins x times that to the right of the entity and y times above it."},
		[&](const ReadArguments& arguments) { return ReadMap(session, arguments); });
	commands.AddEdit<WriteArguments>({"TileMap.Write", "Write tiles",
										 "Puts tiles into a TileMap as one writes a text, for whole levels at once. "
										 "Returns how many cells Changed."},
		[&](EditContext& edit, const WriteArguments& arguments) { return Write(session, edit, arguments); });
	commands.AddEdit<PaintArguments>(
		{"TileMap.Paint", "Paint tiles", "Puts one tile into each of the Cells. Returns how many Changed."},
		[&](EditContext& edit, const PaintArguments& arguments) { return Paint(session, edit, arguments); });
	commands.AddEdit<FillArguments>(
		{"TileMap.Fill", "Fill with tiles", "Fills a rectangle with one tile. Returns how many cells Changed."},
		[&](EditContext& edit, const FillArguments& arguments) { return Fill(session, edit, arguments); });
	commands.AddEdit<FloodArguments>(
		{"TileMap.Flood", "Flood with tiles",
			"Puts another tile into the cell At and all that are beside it, and beside those, with the same in them. "
			"Empty cells only if tiles enclose them. Returns how many Changed."},
		[&](EditContext& edit, const FloodArguments& arguments) { return Flood(session, edit, arguments); });
}

} // namespace Engine::Editor
