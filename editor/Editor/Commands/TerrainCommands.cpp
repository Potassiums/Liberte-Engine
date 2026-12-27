#include "Editor/Commands/TerrainCommands.h"

#include "Editor/Commands/Names.h"
#include "Editor/Session.h"
#include "Editor/Terrain/GroundSize.h"
#include "Editor/Terrain/HeightPicture.h"
#include "Engine/Animation/LookAt.h"
#include "Engine/Core/File.h"
#include "Engine/Terrain/Brush.h"
#include "Engine/Terrain/Generate.h"
#include "Engine/Terrain/GroundFile.h"
#include "Engine/World/Transform.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <unordered_set>

namespace Engine::Editor
{

namespace
{

constexpr size_t s_MostPoints = 10'000;
constexpr size_t s_MostHeights = 65'536;
constexpr float s_LongestSide = 32'768;      // Metres. Farther out places are no longer exact enough to stand on.
constexpr double s_MostWork = 2'000'000'000; // Of a brush: see WorkOf.
constexpr int s_MostCells = Ground::MostBlocks * Ground::BlockCells;

constexpr std::string_view s_EntityNote = "The entity with the Terrain";
constexpr std::string_view s_SlopeNote = "In degrees: 0 is flat, 90 is vertical. Only where the slope is between "
										 "SlopeFrom and SlopeTo, with a soft edge of 4 degrees";

struct CreateArguments
{
	std::string Name = "Terrain";
	std::string Path;
	AssetId TerrainData;
	int Width = 512;
	int Depth = 512;
	float Spacing = 1;
	vec3 Position{0.0f};
	EntityId Parent;
	bool IsSolid = true;
};
void Describe(StructBuilder<CreateArguments>& type)
{
	type.Name("CreateArguments");
	type.Field("Name", &CreateArguments::Name);
	type.Field("Path", &CreateArguments::Path,
		{.Note = "The path of its new file, relative to the project's folder. Empty: Terrains/Terrain.terrain, or the "
				 "same with a number"});
	type.Field("TerrainData", &CreateArguments::TerrainData,
		{.Note = "Uses this one instead of creating a new file. Width and Depth are then ignored",
			.AssetKind = Ground::s_AssetKind});
	type.Field("Width", &CreateArguments::Width,
		{.Note = "Cells along X, a multiple of 128", .Min = Ground::BlockCells, .Max = s_MostCells});
	type.Field("Depth", &CreateArguments::Depth,
		{.Note = "Cells along Z, a multiple of 128", .Min = Ground::BlockCells, .Max = s_MostCells});
	type.Field("Spacing", &CreateArguments::Spacing,
		{.Note = "The width of a cell. The smallest possible detail is two cells wide",
			.Unit = "m",
			.Min = 0.05,
			.Max = 100});
	type.Field(
		"Position", &CreateArguments::Position, {.Note = "The center of the terrain, in the world", .Unit = "m"});
	type.Field("Parent", &CreateArguments::Parent, {.Note = "Null: at the top level"});
	type.Field("IsSolid", &CreateArguments::IsSolid, {.Note = "Adds a Collider with the Shape Terrain"});
}

// What all brushes have.
struct BrushArguments
{
	EntityId Entity;
	std::vector<vec3> Points;
	float Radius = 10;
	float Falloff = 0.5f;
	bool IsSpray = false;
	int Seed = 0;

	BrushWay Way() const { return {.Points = Points, .Radius = Radius, .Falloff = Falloff, .IsSpray = IsSpray}; }
};
template <class T>
void DescribeWay(StructBuilder<T>& type)
{
	type.Field(
		"Entity", static_cast<EntityId T::*>(&BrushArguments::Entity), {.Note = s_EntityNote, .IsRequired = true});
	type.Field("Points", static_cast<std::vector<vec3> T::*>(&BrushArguments::Points),
		{.Note = "[x, y, z] in the world. The brush follows the line through these points, or stays at a single one. "
				 "Only their position above the terrain matters, not their height",
			.Unit = "m",
			.IsRequired = true});
	type.Field("Radius", static_cast<float T::*>(&BrushArguments::Radius), {.Unit = "m", .Min = 0.01});
	type.Field("Falloff", static_cast<float T::*>(&BrushArguments::Falloff),
		{.Note = "0: full strength up to its edge. 1: fades out from its center", .Min = 0, .Max = 1});
	type.Field("IsSpray", static_cast<bool T::*>(&BrushArguments::IsSpray),
		{.Note = "False: each place changes once, depending on its distance from the line. True: each point counts as "
				 "an equal part of the time that the brush was there, as when dragging the mouse. If the terrain is "
				 "tilted, such points have to be on its surface"});
}

struct SculptArguments : BrushArguments
{
	TerrainTool Tool = TerrainTool::Raise;
	float Amount = 1;
	Json Height;
	float Scale = 20;
};
void Describe(StructBuilder<SculptArguments>& type)
{
	type.Name("SculptArguments");
	DescribeWay(type);
	type.Field("Tool", &SculptArguments::Tool, {.IsRequired = true});
	type.Field("Amount", &SculptArguments::Amount,
		{.Note = "For Raise, Lower and Noise: meters. For the others: the strength, 0 to 1", .Min = 0});
	type.Field("Height", &SculptArguments::Height,
		{.Note = "For Flatten, a number: the height in the world. If left out: the height at the first point"});
	type.Field("Scale", &SculptArguments::Scale,
		{.Note = "For Noise: the width of the bumps. For Smooth: bumps that are narrower are removed. 0: a quarter of "
				 "the Radius",
			.Unit = "m",
			.Min = 0});
	type.Field("Seed", static_cast<int SculptArguments::*>(&BrushArguments::Seed),
		{.Note = "For Noise: another number makes other bumps"});
}

struct PaintArguments : BrushArguments
{
	int Layer = 1;
	float Amount = 1;
	bool Erases = false;
	float SlopeFrom = 0;
	float SlopeTo = 90;
};
void Describe(StructBuilder<PaintArguments>& type)
{
	type.Name("PaintArguments");
	DescribeWay(type);
	type.Field("Layer", &PaintArguments::Layer,
		{.Note = "1 to 4: Layer1 to Layer4 of the Terrain, which define how each looks",
			.Min = 1,
			.Max = Ground::Layers,
			.IsRequired = true});
	type.Field("Amount", &PaintArguments::Amount, {.Note = "1: this layer covers everything", .Min = 0, .Max = 1});
	type.Field("Erases", &PaintArguments::Erases, {.Note = "Removes the layer instead"});
	type.Field("SlopeFrom", &PaintArguments::SlopeFrom, {.Note = s_SlopeNote, .Min = 0, .Max = 90});
	type.Field("SlopeTo", &PaintArguments::SlopeTo, {.Min = 0, .Max = 90});
	type.Field("Seed", static_cast<int PaintArguments::*>(&BrushArguments::Seed),
		{.Note = "For many weak overlapping strokes: use a different number for each, otherwise they are lost to "
				 "rounding"});
}

struct FillArguments
{
	EntityId Entity;
	int Layer = 1;
	float SlopeFrom = 0;
	float SlopeTo = 90;
	Json HeightFrom, HeightTo;
	float Amount = 1;
};
void Describe(StructBuilder<FillArguments>& type)
{
	type.Name("FillArguments");
	type.Field("Entity", &FillArguments::Entity, {.Note = s_EntityNote, .IsRequired = true});
	type.Field("Layer", &FillArguments::Layer, {.Note = "1 to 4", .Min = 1, .Max = Ground::Layers, .IsRequired = true});
	type.Field("SlopeFrom", &FillArguments::SlopeFrom, {.Note = s_SlopeNote, .Min = 0, .Max = 90});
	type.Field("SlopeTo", &FillArguments::SlopeTo, {.Min = 0, .Max = 90});
	type.Field("HeightFrom", &FillArguments::HeightFrom,
		{.Note = "A number: only above this height in the world, with a soft edge of one meter"});
	type.Field("HeightTo", &FillArguments::HeightTo, {.Note = "A number: only below this height"});
	type.Field("Amount", &FillArguments::Amount, {.Note = "1: this layer covers everything", .Min = 0, .Max = 1});
}

struct LevelArguments
{
	EntityId Entity;
	float Height = 0;
};
void Describe(StructBuilder<LevelArguments>& type)
{
	type.Name("LevelArguments");
	type.Field("Entity", &LevelArguments::Entity, {.Note = s_EntityNote, .IsRequired = true});
	type.Field("Height", &LevelArguments::Height, {.Note = "The height in the world", .Unit = "m"});
}

struct SmoothArguments
{
	EntityId Entity;
	float Scale = 4;
};
void Describe(StructBuilder<SmoothArguments>& type)
{
	type.Name("SmoothArguments");
	type.Field("Entity", &SmoothArguments::Entity, {.Note = s_EntityNote, .IsRequired = true});
	type.Field(
		"Scale", &SmoothArguments::Scale, {.Note = "Bumps that are narrower are removed", .Unit = "m", .Min = 0});
}

struct GenerateArguments
{
	EntityId Entity;
	int Seed = 1;
	float Height = 60;
	float Scale = 250;
	float Roughness = 0.5f;
	float Ridges = 0.3f;
	bool Adds = false;
};
void Describe(StructBuilder<GenerateArguments>& type)
{
	type.Name("GenerateArguments");
	type.Field("Entity", &GenerateArguments::Entity, {.Note = s_EntityNote, .IsRequired = true});
	type.Field("Seed", &GenerateArguments::Seed, {.Note = "Another number makes a different landscape"});
	type.Field("Height", &GenerateArguments::Height,
		{.Note = "From the lowest valley, which is at the height of the entity, to the highest hill",
			.Unit = "m",
			.Min = 0,
			.Max = Ground::Farthest});
	type.Field("Scale", &GenerateArguments::Scale,
		{.Note = "The width of the largest hills. With four times the Height or more, the terrain can be walked on",
			.Unit = "m",
			.Min = 1});
	type.Field("Roughness", &GenerateArguments::Roughness,
		{.Note = "0: smooth like dunes. 1: very rocky", .Min = 0, .Max = 1});
	type.Field("Ridges", &GenerateArguments::Ridges, {.Note = "0: round hills. 1: sharp ridges", .Min = 0, .Max = 1});
	type.Field("Adds", &GenerateArguments::Adds, {.Note = "True: added to the existing heights. False: replaces them"});
}

struct ImportArguments
{
	EntityId Entity;
	std::string File;
	float Lowest = 0;
	float Highest = 100;
	bool Resizes = true;
	bool FlipsZ = false;
	int Width = 0;
	bool IsBigEndian = false;
};
void Describe(StructBuilder<ImportArguments>& type)
{
	type.Name("ImportArguments");
	type.Field("Entity", &ImportArguments::Entity, {.Note = s_EntityNote, .IsRequired = true});
	type.Field("File", &ImportArguments::File,
		{.Note = "A .png, or a .raw or .r16 with 16 bits per height. A full path, or relative to the project's folder. "
				 "It is not copied into the project",
			.IsRequired = true});
	type.Field("Lowest", &ImportArguments::Lowest, {.Note = "The height of black in the world", .Unit = "m"});
	type.Field("Highest", &ImportArguments::Highest, {.Note = "The height of white in the world", .Unit = "m"});
	type.Field("Resizes", &ImportArguments::Resizes,
		{.Note = "True: the terrain gets as many cells as the image has pixels, rounded to 128 and at most 4096 along "
				 "its longer side. If this changes its size, everything is reset to the first layer. False: the image "
				 "is stretched to fit the terrain"});
	type.Field("FlipsZ", &ImportArguments::FlipsZ,
		{.Note = "False: the top edge of the image is at -Z. True: at +Z, for programs that save it this way"});
	type.Field("Width", &ImportArguments::Width,
		{.Note = "For a .raw that is not square: the number of heights in a row", .Min = 0});
	type.Field("IsBigEndian", &ImportArguments::IsBigEndian,
		{.Note = "For a .raw with Mac byte order (big-endian). If this is wrong, the terrain is full of spikes"});
}

struct ResizeArguments
{
	EntityId Entity;
	int West = 0;
	int East = 0;
	int North = 0;
	int South = 0;
};
void Describe(StructBuilder<ResizeArguments>& type)
{
	type.Name("ResizeArguments");
	type.Field("Entity", &ResizeArguments::Entity, {.Note = s_EntityNote, .IsRequired = true});
	type.Field("West", &ResizeArguments::West,
		{.Note = "The number of cells to add at -X; negative numbers remove cells. All four are multiples of 128"});
	type.Field("East", &ResizeArguments::East, {.Note = "At +X"});
	type.Field("North", &ResizeArguments::North, {.Note = "At -Z"});
	type.Field("South", &ResizeArguments::South, {.Note = "At +Z"});
}

struct SetHeightsArguments
{
	EntityId Entity;
	vec3 From{0.0f};
	vec3 To{0.0f};
	int Columns = 0;
	std::vector<float> Heights;
};
void Describe(StructBuilder<SetHeightsArguments>& type)
{
	type.Name("SetHeightsArguments");
	type.Field("Entity", &SetHeightsArguments::Entity, {.Note = s_EntityNote, .IsRequired = true});
	type.Field("From", &SetHeightsArguments::From,
		{.Note = "[x, y, z] in the world: a corner of a rectangle seen from above. Its y is ignored",
			.Unit = "m",
			.IsRequired = true});
	type.Field("To", &SetHeightsArguments::To, {.Note = "The opposite corner", .Unit = "m", .IsRequired = true});
	type.Field("Columns", &SetHeightsArguments::Columns,
		{.Note = "The number of heights along X, including both edges of the rectangle", .Min = 1, .IsRequired = true});
	type.Field("Heights", &SetHeightsArguments::Heights,
		{.Note = "In the world, row by row: the first row at the smallest Z, each row starting at the smallest X. At "
				 "most 65536, and all of them have to be numbers: Terrain.Read returns null outside the terrain",
			.Unit = "m",
			.IsRequired = true});
}

struct ReadArguments
{
	EntityId Entity;
	std::vector<vec3> Points;
	Json From, To;
	int Columns = 0;
	int Rows = 0;
};
void Describe(StructBuilder<ReadArguments>& type)
{
	type.Name("ReadArguments");
	type.Field("Entity", &ReadArguments::Entity, {.Note = s_EntityNote, .IsRequired = true});
	type.Field("Points", &ReadArguments::Points,
		{.Note = "[x, y, z] in the world: returns the ground directly below or above each point", .Unit = "m"});
	type.Field("From", &ReadArguments::From,
		{.Note = "[x, y, z] in the world: a corner of the rectangle whose Heights are returned, in the same order as "
				 "for Terrain.SetHeights. With To, Columns and Rows"});
	type.Field("To", &ReadArguments::To, {.Note = "The opposite corner"});
	type.Field("Columns", &ReadArguments::Columns, {.Note = "The number of heights along X", .Min = 0});
	type.Field("Rows", &ReadArguments::Rows, {.Note = "The number of heights along Z", .Min = 0});
}

struct MakeOwnArguments
{
	EntityId Entity;
	std::string Path;
};
void Describe(StructBuilder<MakeOwnArguments>& type)
{
	type.Name("MakeOwnArguments");
	type.Field("Entity", &MakeOwnArguments::Entity, {.Note = s_EntityNote, .IsRequired = true});
	type.Field("Path", &MakeOwnArguments::Path,
		{.Note = "The path of the new file, relative to the project's folder: Terrains/Island.terrain. Empty: the old "
				 "name with a number"});
}

struct PlaceOnGroundArguments
{
	std::vector<EntityId> Entities;
	float Offset = 0;
	bool Aligns = false;
};
void Describe(StructBuilder<PlaceOnGroundArguments>& type)
{
	type.Name("PlaceOnGroundArguments");
	type.Field("Entities", &PlaceOnGroundArguments::Entities, {.IsRequired = true});
	type.Field("Offset", &PlaceOnGroundArguments::Offset,
		{.Note = "The height of its Position above the ground: 0.5 for a cube of one meter, whose Position is at its "
				 "center",
			.Unit = "m"});
	type.Field("Aligns", &PlaceOnGroundArguments::Aligns,
		{.Note = "True: it is rotated to match the slope, as for grass or a rock"});
}

// ---------------------------------------------------------------------------------------------------------------------

// A number that may be left out.
Result<std::optional<float>> ReadOptional(const Json& json, const std::string& name)
{
	if (json.IsNull())
		return std::optional<float>();
	const Result<float> number = FromJson<float>(json, name);
	return number ? Result<std::optional<float>>(std::optional(*number)) : number.GetError();
}

// To a millimetre. More digits would only cost whoever reads them.
Json Rounded(float number)
{
	return std::round(static_cast<double>(number) * 1000) / 1000 + 0.0; // Not -0.
}

Json ToList(ivec2 pair)
{
	return Json::MakeArray({pair.x, pair.y});
}

Result<PlacedGround> FindPlaced(Session& session, const World& world, Entity entity)
{
	const Terrain* terrain = world.TryGet<Terrain>(entity);
	if (!terrain)
		return Error{
			std::format("\"{}\" has no Terrain. Terrain.Create creates an entity with one", world.NameOf(entity))};
	if (!terrain->Dug)
	{
		if (!terrain->TerrainData)
			return Error{
				std::format("the Terrain of \"{}\" has no TerrainData. Component.Set assigns a .terrain file, and "
							"Terrain.Create creates a new one",
					world.NameOf(entity))};
		if (const auto ground = session.Assets().Kept<GroundBook>().Load(terrain->TerrainData); !ground)
			return ground.GetError();
	}
	std::optional<PlacedGround> placed =
		PlaceGround(*terrain, session.Assets(), WorldMatrix(world, entity, session.Animations()));
	if (!placed)
		return Error{std::format("\"{}\" has a scale of 0", world.NameOf(entity))};
	return std::move(*placed);
}

// A terrain whose ground can be changed.
struct Target
{
	Entity At = Entity::None;
	AssetId Id; // Of its ground.
	PlacedGround Placed;
};
Result<Target> FindTarget(Session& session, const EditContext& edit, EntityId id)
{
	const Result<Entity> entity = edit.Find(id);
	if (!entity)
		return entity.GetError();
	const Terrain* terrain = edit.Scene().TryGet<Terrain>(*entity);
	if (terrain && terrain->TerrainData)
		if (const Result<std::shared_ptr<const Ground>> ground = edit.ReadGround(terrain->TerrainData); !ground)
			return ground.GetError();
	Result<PlacedGround> placed = FindPlaced(session, edit.Scene(), *entity);
	if (!placed)
		return placed.GetError();
	return Target{*entity, terrain->TerrainData, placed.Take()};
}

Result<Json> Put(EditContext& edit, const Target& target, Ground changed)
{
	const bool isOther = !changed.HasSameBlocks(*target.Placed.Cells);
	edit.SetGround(target.Id, std::make_shared<const Ground>(std::move(changed)));
	return Json::MakeObject({{"Changed", isOther}});
}

// For what brings the ground to heights in the world.
Result<void> CheckNoWall(const EditContext& edit, const Target& target)
{
	if (!GroundScale(target.Placed).IsWall())
		return {};
	return Error{std::format("\"{}\" is rotated to be vertical, so its ground cannot be set to a height in the world. "
							 "Rotate it so that it is horizontal",
		edit.Scene().NameOf(target.At))};
}

Result<void> CheckSides(ivec2 cells, float spacing)
{
	const float longest = static_cast<float>(std::max(cells.x, cells.y)) * spacing;
	if (longest <= s_LongestSide)
		return {};
	return Error{std::format("{} x {} cells of {} m are {} m on a side, but the maximum is {}", cells.x, cells.y,
		spacing, longest, s_LongestSide)};
}

// An error if one of those that show a ground would get too wide with so many cells.
Result<void> CheckAllSides(const World& world, const Target& target, ivec2 cells)
{
	for (const Entity entity : world.InOrder())
		if (const Terrain* terrain = world.TryGet<Terrain>(entity); terrain && terrain->TerrainData == target.Id)
			if (const Result<void> good = CheckSides(cells, terrain->Spacing); !good)
				return entity == target.At ? good.GetError()
										   : Error{std::format("\"{}\" uses the same terrain file: {}",
												 world.NameOf(entity), good.GetError().Message)};
	return {};
}

Result<void> CheckMultiple(const char* name, int cells)
{
	if (cells % Ground::BlockCells == 0)
		return {};
	const int below = (cells / Ground::BlockCells - (cells < 0 ? 1 : 0)) * Ground::BlockCells;
	return Error{std::format("{} has to be a multiple of {}, such as {} or {}, not {}", name, Ground::BlockCells, below,
		below + Ground::BlockCells, cells)};
}

// Makes a file for a ground. Without a path it gets a name that is free.
Result<AssetId> CreateFile(
	Session& session, const std::string& path, const std::string& folder, const std::string& name, const Ground& ground)
{
	if (!path.empty() && PathFromUtf8(path).extension() != ".terrain")
		return Error{"the name of a terrain file has to end in .terrain", path};
	return session.Assets().Create(
		path.empty() ? FreePath(session.ProjectFolder(), folder, name) : path, PackGround(ground));
}

Result<Json> Create(Session& session, EditContext& edit, const CreateArguments& arguments)
{
	AssetDatabase& assets = edit.Assets();
	ivec2 cells(arguments.Width, arguments.Depth);
	vec2 middle(0); // Of the land, in cells from its entity.
	if (arguments.TerrainData)
	{
		if (!arguments.Path.empty())
			return Error{"Path names a new file, and TerrainData an existing one: only one of them can be used"};
		const Result<std::shared_ptr<const Ground>> ground = assets.Kept<GroundBook>().Load(arguments.TerrainData);
		if (!ground)
			return ground.GetError();
		cells = (*ground)->Cells();
		middle = vec2(cells) * 0.5f - vec2((*ground)->Origin());
	}
	else
		for (const Result<void>& good :
			{CheckMultiple("Width", arguments.Width), CheckMultiple("Depth", arguments.Depth)})
			if (!good)
				return good.GetError();
	if (const Result<void> good = CheckSides(cells, arguments.Spacing); !good)
		return good.GetError();

	const World& world = edit.Scene();
	Entity parent = Entity::None;
	vec3 position = arguments.Position;
	if (arguments.Parent)
	{
		const Result<Entity> found = edit.Find(arguments.Parent);
		if (!found)
			return found.GetError();
		parent = *found;
		const mat4 toWorld = WorldMatrix(world, parent, session.Animations());
		if (glm::determinant(mat3(toWorld)) == 0)
			return Error{
				std::format("nothing can be placed under \"{}\", which has a scale of 0", world.NameOf(parent))};
		position = vec3(glm::inverse(toWorld) * vec4(position, 1));
	}
	position -= vec3(middle.x, 0, middle.y) * arguments.Spacing;
	const Result<Entity> entity = edit.Create(arguments.Name, parent);
	if (!entity)
		return entity.GetError();
	edit.SetComponent(*entity, Transform{.Position = position});
	if (arguments.IsSolid)
		if (const Result<void> good = edit.AddComponent(*entity, "Collider", Json::MakeObject({{"Shape", "Terrain"}}));
			!good)
			return good.GetError();

	// The file comes last: it stays, also if something after it goes wrong.
	AssetId id = arguments.TerrainData;
	if (!id)
	{
		const Result<AssetId> made =
			CreateFile(session, arguments.Path, "Terrains", "Terrain.terrain", Ground(cells / Ground::BlockCells));
		if (!made)
			return made.GetError();
		id = *made;
	}
	edit.SetComponent(*entity, Terrain{.TerrainData = id, .Spacing = arguments.Spacing});
	return Json::MakeObject(
		{{"Entity", world.IdOf(*entity).ToText()}, {"TerrainData", id.ToText()}, {"Path", assets.Find(id)->Path}});
}

// ---------------------------------------------------------------------------------------------------------------------

Result<void> CheckWay(const BrushWay& way, const PlacedGround& ground)
{
	const size_t count = way.Points.size();
	if (count == 0)
		return Error{"Points is empty. The brush needs at least one point"};
	if (count > s_MostPoints)
		return Error{
			std::format("{} points are too many. One stroke can have at most {}. Split it, or use fewer points", count,
				s_MostPoints)};
	if (WorkOf(ground, way) > s_MostWork)
		return Error{std::format(
			"a brush with {} points and a Radius of {} m takes too long. Use fewer points or a smaller Radius", count,
			way.Radius)};
	return {};
}

Result<void> CheckSlopes(float from, float to)
{
	if (from <= to)
		return {};
	return Error{std::format("SlopeFrom is {} and SlopeTo {}: there is nothing between them", from, to)};
}

const char* StepNameOf(TerrainTool tool)
{
	switch (tool)
	{
	case TerrainTool::Raise:
		return "Raise terrain";
	case TerrainTool::Lower:
		return "Lower terrain";
	case TerrainTool::Smooth:
		return "Smooth terrain";
	case TerrainTool::Flatten:
		return "Flatten terrain";
	case TerrainTool::Noise:
		return "Add noise to terrain";
	case TerrainTool::Ramp:
		return "Add ramp to terrain";
	}
	return "Sculpt terrain";
}

Result<Json> SculptGround(Session& session, EditContext& edit, const SculptArguments& arguments)
{
	const Result<Target> target = FindTarget(session, edit, arguments.Entity);
	if (!target)
		return target.GetError();
	const TerrainTool tool = arguments.Tool;
	BrushWay way = arguments.Way();
	way.IsSpray = way.IsSpray && tool != TerrainTool::Ramp; // It has no meaning without a line.
	if (const Result<void> good = CheckWay(way, target->Placed); !good)
		return good.GetError();
	const bool isInMetres = tool == TerrainTool::Raise || tool == TerrainTool::Lower || tool == TerrainTool::Noise;
	if (!isInMetres && arguments.Amount > 1)
		return Error{std::format(
			"Amount is {}, but for this Tool it is a strength from 0 to 1. Only Raise, Lower and Noise use meters",
			arguments.Amount)};
	if (tool == TerrainTool::Ramp && arguments.Points.size() < 2)
		return Error{"a Ramp needs at least two points: its start and its end"};
	const Result<std::optional<float>> height = ReadOptional(arguments.Height, "Terrain.Sculpt.Height");
	if (!height)
		return height.GetError();
	if (tool == TerrainTool::Flatten || tool == TerrainTool::Ramp)
		if (const Result<void> good = CheckNoWall(edit, *target); !good)
			return good.GetError();
	edit.SetLabel(StepNameOf(tool));
	return Put(edit, *target,
		Sculpt(target->Placed, {.Tool = tool,
								   .Way = std::move(way),
								   .Amount = arguments.Amount,
								   .Height = *height,
								   .Scale = arguments.Scale,
								   .Seed = arguments.Seed}));
}

Result<Json> PaintGround(Session& session, EditContext& edit, const PaintArguments& arguments)
{
	const Result<Target> target = FindTarget(session, edit, arguments.Entity);
	if (!target)
		return target.GetError();
	for (const Result<void>& good :
		{CheckWay(arguments.Way(), target->Placed), CheckSlopes(arguments.SlopeFrom, arguments.SlopeTo)})
		if (!good)
			return good.GetError();
	return Put(edit, *target,
		Paint(target->Placed, {.Way = arguments.Way(),
								  .Layer = arguments.Layer - 1,
								  .Amount = arguments.Amount,
								  .Erases = arguments.Erases,
								  .Where = {.SlopeFrom = arguments.SlopeFrom, .SlopeTo = arguments.SlopeTo},
								  .Seed = arguments.Seed}));
}

Result<Json> Fill(Session& session, EditContext& edit, const FillArguments& arguments)
{
	const Result<Target> target = FindTarget(session, edit, arguments.Entity);
	if (!target)
		return target.GetError();
	if (const Result<void> good = CheckSlopes(arguments.SlopeFrom, arguments.SlopeTo); !good)
		return good.GetError();
	const Result<std::optional<float>> from = ReadOptional(arguments.HeightFrom, "Terrain.FillLayer.HeightFrom"),
									   to = ReadOptional(arguments.HeightTo, "Terrain.FillLayer.HeightTo");
	if (!from || !to)
		return from ? to.GetError() : from.GetError();
	if (*from && *to && **from > **to)
		return Error{std::format("HeightFrom is {} and HeightTo {}: there is nothing between them", **from, **to)};
	return Put(edit, *target,
		FillLayer(target->Placed, arguments.Layer - 1, arguments.Amount,
			{.SlopeFrom = arguments.SlopeFrom, .SlopeTo = arguments.SlopeTo, .HeightFrom = *from, .HeightTo = *to}));
}

Result<Json> LevelGround(Session& session, EditContext& edit, const LevelArguments& arguments)
{
	const Result<Target> target = FindTarget(session, edit, arguments.Entity);
	if (!target)
		return target.GetError();
	if (const Result<void> good = CheckNoWall(edit, *target); !good)
		return good.GetError();
	return Put(edit, *target, Level(target->Placed, arguments.Height));
}

Result<Json> SmoothGround(Session& session, EditContext& edit, const SmoothArguments& arguments)
{
	const Result<Target> target = FindTarget(session, edit, arguments.Entity);
	if (!target)
		return target.GetError();
	return Put(edit, *target, SmoothAll(target->Placed, arguments.Scale));
}

Result<Json> GenerateGround(Session& session, EditContext& edit, const GenerateArguments& arguments)
{
	const Result<Target> target = FindTarget(session, edit, arguments.Entity);
	if (!target)
		return target.GetError();
	return Put(edit, *target,
		Generate(target->Placed, {.Seed = arguments.Seed,
									 .Height = arguments.Height,
									 .Scale = arguments.Scale,
									 .Roughness = arguments.Roughness,
									 .Ridges = arguments.Ridges,
									 .Adds = arguments.Adds}));
}

// ---------------------------------------------------------------------------------------------------------------------

Result<Json> Import(Session& session, EditContext& edit, const ImportArguments& arguments)
{
	const Result<Target> target = FindTarget(session, edit, arguments.Entity);
	if (!target)
		return target.GetError();
	if (const Result<void> good = CheckNoWall(edit, *target); !good)
		return good.GetError();
	if (arguments.File.empty())
		return Error{"File is empty. It has to name an image of heights"};
	const Result<GreyImage> picture = ReadHeightPicture(session.ProjectFolder() / PathFromUtf8(arguments.File),
		{.RawWidth = static_cast<uint32_t>(arguments.Width), .IsBigEndian = arguments.IsBigEndian});
	if (!picture)
		return picture.GetError();

	PlacedGround placed = target->Placed;
	const ivec2 wanted = CellsFor(*picture);
	if (arguments.Resizes && wanted != placed.Cells->Cells())
	{
		if (const Result<void> good = CheckAllSides(edit.Scene(), *target, wanted); !good)
			return Error{good.GetError().Message + ". Use a smaller Spacing, or set Resizes to false"};
		Terrain terrain = *edit.Scene().TryGet<Terrain>(target->At);
		// The middle of the land stays where it is.
		const Ground& old = *placed.Cells;
		const ivec2 origin = glm::clamp(
			old.Origin() + (wanted - old.Cells()) / 2, ivec2(-Ground::FarthestOrigin), ivec2(Ground::FarthestOrigin));
		terrain.Dug = std::make_shared<const Ground>(Ground(wanted / Ground::BlockCells).WithOrigin(origin));
		placed = *PlaceGround(terrain, session.Assets(), WorldMatrix(edit.Scene(), target->At, session.Animations()));
	}
	const ivec2 cells = placed.Cells->Cells();
	Result<Json> answer = Put(edit, *target,
		PutHeights(placed, HeightsOf(*picture, arguments.Lowest, arguments.Highest, cells, arguments.FlipsZ)));
	if (!answer)
		return answer;
	answer->Set("Cells", ToList(cells));
	answer->Set("Pixels", ToList(ivec2(picture->Width, picture->Height)));
	answer->Set("Bits", static_cast<int>(picture->Depth));
	return answer;
}

Result<Json> Resize(Session& session, EditContext& edit, const ResizeArguments& arguments)
{
	const Result<Target> target = FindTarget(session, edit, arguments.Entity);
	if (!target)
		return target.GetError();
	for (const Result<void>& good : {CheckMultiple("West", arguments.West), CheckMultiple("East", arguments.East),
			 CheckMultiple("North", arguments.North), CheckMultiple("South", arguments.South)})
		if (!good)
			return good.GetError();
	constexpr int Each = Ground::BlockCells;
	const GroundMargins margins{.West = arguments.West / Each,
		.East = arguments.East / Each,
		.North = arguments.North / Each,
		.South = arguments.South / Each};
	const Ground& before = *target->Placed.Cells;
	const ivec2 blocks = margins.Blocks(before);
	if (glm::any(glm::lessThan(blocks, ivec2(1))) || glm::any(glm::greaterThan(blocks, ivec2(Ground::MostBlocks))))
		return Error{
			std::format("the terrain has {} x {} cells, and would then have less than {} or more than {} on one side",
				before.Cells().x, before.Cells().y, Each, s_MostCells)};
	const ivec2 has = before.Blocks();
	if (has.x + std::min(margins.West, margins.East) <= 0 || has.y + std::min(margins.North, margins.South) <= 0)
		return Error{"nothing of the old terrain would be left"};
	if (glm::any(glm::greaterThan(glm::abs(margins.Origin(before)), ivec2(Ground::FarthestOrigin))))
		return Error{
			std::format("the terrain would start more than {} cells away from its entity", Ground::FarthestOrigin)};
	if (const Result<void> good = CheckAllSides(edit.Scene(), *target, blocks * Each); !good)
		return good.GetError();
	Result<Json> answer = Put(edit, *target, Resized(before, margins));
	answer->Set("Cells", ToList(blocks * Each));
	return answer;
}

// The corners of an upright rectangle, in order.
std::pair<vec2, vec2> RectangleOf(vec3 from, vec3 to)
{
	const vec2 a(from.x, from.z), b(to.x, to.z);
	return {glm::min(a, b), glm::max(a, b)};
}

Result<Json> SetHeights(Session& session, EditContext& edit, const SetHeightsArguments& arguments)
{
	const Result<Target> target = FindTarget(session, edit, arguments.Entity);
	if (!target)
		return target.GetError();
	if (const Result<void> good = CheckNoWall(edit, *target); !good)
		return good.GetError();
	const size_t count = arguments.Heights.size();
	if (count > s_MostHeights)
		return Error{std::format("{} heights are too many. At most {} can be set at once. With fewer, the heights "
								 "between them are interpolated smoothly",
			count, s_MostHeights)};
	if (count == 0 || count % static_cast<size_t>(arguments.Columns) != 0)
		return Error{
			std::format("Heights has {} numbers, which do not make complete rows of {}", count, arguments.Columns)};
	const auto [low, high] = RectangleOf(arguments.From, arguments.To);
	if (!(low.x < high.x && low.y < high.y))
		return Error{
			"From and To have to be opposite corners of a rectangle seen from above: both x and z have to differ"};
	return Put(edit, *target, PutHeights(target->Placed, HeightGrid{arguments.Columns, arguments.Heights}, low, high));
}

// ---------------------------------------------------------------------------------------------------------------------

Json SharesToJson(const std::array<double, Ground::Layers>& shares)
{
	Json list = Json::MakeArray();
	for (const double share : shares)
		list.Append(Rounded(static_cast<float>(share)));
	return list;
}

std::array<double, Ground::Layers> SharesOf(const Ground& ground)
{
	std::array<double, Ground::Layers> sums{};
	std::array<double, Ground::Layers> block{};
	const LayerBlock* last = nullptr;
	for (const Ground::LayersPointer& each : ground.LayerBlocks())
	{
		if (each.get() != last) // Many of a new ground are the same one.
		{
			std::array<uint64_t, Ground::Layers> numbers{};
			for (const LayerShares shares : each->Shares)
				for (size_t i = 0; i < numbers.size(); i++)
					numbers[i] += shares[i];
			for (size_t i = 0; i < block.size(); i++)
				block[i] = static_cast<double>(numbers[i]) / (255.0 * static_cast<double>(LayerBlock::Count));
			last = each.get();
		}
		for (size_t i = 0; i < sums.size(); i++)
			sums[i] += block[i] / static_cast<double>(ground.LayerBlocks().size());
	}
	return sums;
}

Json ReadPoint(const PlacedGround& ground, vec3 point)
{
	const std::optional<vec3> place = ground.PlaceAt(point), normal = ground.NormalAt(point);
	const std::optional<LayerShares> shares = ground.SharesAt(point);
	if (!place || !normal || !shares)
		return {};
	std::array<double, Ground::Layers> parts{};
	for (size_t i = 0; i < parts.size(); i++)
		parts[i] = (*shares)[i] / 255.0;
	const float slope = std::atan2(glm::length(vec2(normal->x, normal->z)), std::abs(normal->y));
	Json up = Json::MakeArray();
	for (int axis = 0; axis < 3; axis++)
		up.Append(Rounded((*normal)[axis]));
	return Json::MakeObject({{"Height", Rounded(place->y)}, {"Slope", Rounded(glm::degrees(slope))},
		{"Normal", std::move(up)}, {"Layer", StrongestLayer(*shares) + 1}, {"Shares", SharesToJson(parts)}});
}

Result<Json> Read(Session& session, const ReadArguments& arguments)
{
	const World& world = session.Shown();
	const Entity entity = world.Find(arguments.Entity);
	if (entity == Entity::None)
		return Error{std::format("there is no entity with the id {}", arguments.Entity.ToText())};
	const Result<PlacedGround> placed = FindPlaced(session, world, entity);
	if (!placed)
		return placed.GetError();
	const int given =
		!arguments.From.IsNull() + !arguments.To.IsNull() + (arguments.Columns > 0) + (arguments.Rows > 0);
	if (given != 0 && given != 4)
		return Error{"Heights needs all four of From, To, Columns and Rows"};
	const size_t count = static_cast<size_t>(arguments.Columns) * static_cast<size_t>(arguments.Rows);
	if (count > s_MostHeights || arguments.Points.size() > s_MostHeights)
		return Error{std::format("{} places are too many. At most {} can be read at once. Fewer of them over the same "
								 "rectangle also show its hills",
			std::max(count, arguments.Points.size()), s_MostHeights)};

	const Ground& ground = *placed->Cells;
	const Bounds box = placed->Box();
	const vec2 size = vec2(ground.Cells()) * GroundScale(*placed).CellSize();
	const vec2 half = vec2(ground.Cells()) * 0.5f;
	const vec3 middle(placed->WorldFromCells * vec4(half.x, ground.HeightAt(half).value_or(0), half.y, 1));
	Json out = Json::MakeObject({{"Cells", ToList(ground.Cells())}, {"Size", ToJson(size)}, {"Middle", ToJson(middle)},
		{"Lowest", Rounded(box.Min.y)}, {"Highest", Rounded(box.Max.y)}, {"Shares", SharesToJson(SharesOf(ground))}});
	if (!arguments.Points.empty())
	{
		Json points = Json::MakeArray();
		for (const vec3 point : arguments.Points)
			points.Append(ReadPoint(*placed, point));
		out.Set("Points", std::move(points));
	}
	if (given == 0)
		return out;
	const Result<vec3> from = FromJson<vec3>(arguments.From, "Terrain.Read.From"),
					   to = FromJson<vec3>(arguments.To, "Terrain.Read.To");
	if (!from || !to)
		return from ? to.GetError() : from.GetError();
	const auto [low, high] = RectangleOf(*from, *to);
	Json heights = Json::MakeArray();
	for (const float height : ReadHeights(*placed, low, high, arguments.Columns, arguments.Rows).Heights)
		heights.Append(std::isnan(height) ? Json() : Rounded(height));
	out.Set("Heights", std::move(heights));
	return out;
}

// ---------------------------------------------------------------------------------------------------------------------

Result<Json> MakeOwn(Session& session, EditContext& edit, const MakeOwnArguments& arguments)
{
	const Result<Entity> entity = edit.Find(arguments.Entity);
	if (!entity)
		return entity.GetError();
	// Not as one that is to be changed: this is the way out for those that cannot be.
	const Result<PlacedGround> placed = FindPlaced(session, edit.Scene(), *entity);
	if (!placed)
		return placed.GetError();
	Terrain terrain = *edit.Scene().TryGet<Terrain>(*entity);
	const AssetEntry& old = *edit.Assets().Find(terrain.TerrainData);
	const std::filesystem::path path = PathFromUtf8(old.Path);
	const bool isInProject = !old.Path.empty() && old.Provider.empty();
	const Result<AssetId> made =
		CreateFile(session, arguments.Path, isInProject ? PathToUtf8(path.parent_path()) : "Terrains",
			isInProject ? PathToUtf8(path.filename()) : old.Name + ".terrain", *placed->Cells);
	if (!made)
		return made.GetError();
	terrain.TerrainData = *made;
	edit.SetComponent(*entity, terrain);
	return Json::MakeObject({{"TerrainData", made->ToText()}, {"Path", edit.Assets().Find(*made)->Path}});
}

// The place on a terrain that is nearest straight above or below, and which way is up there. No terrain that moves with
// the entity.
struct Footing
{
	vec3 Place{0.0f};
	vec3 Up{0, 1, 0};
};
std::optional<Footing> FindFooting(Session& session, const World& world, Entity moved, vec3 position)
{
	std::optional<Footing> nearest;
	world.Each<Terrain>(
		[&](Entity entity, const Terrain& terrain)
		{
			if (world.IsInside(entity, moved))
				return;
			const std::optional<PlacedGround> ground =
				PlaceGround(terrain, session.Assets(), WorldMatrix(world, entity, session.Animations()));
			const std::optional<vec3> place = ground ? ground->PlaceAt(position) : std::nullopt;
			if (!place || (nearest && std::abs(nearest->Place.y - position.y) <= std::abs(place->y - position.y)))
				return;
			const vec3 up = ground->NormalAt(position).value_or(vec3(0, 1, 0));
			nearest = {*place, up.y < 0 ? -up : up};
		});
	return nearest;
}

Result<Json> PlaceOnGround(Session& session, EditContext& edit, const PlaceOnGroundArguments& arguments)
{
	const World& world = edit.Scene();
	AnimationPlayer& animations = session.Animations();
	std::unordered_set<Entity> wanted;
	for (const EntityId id : arguments.Entities)
	{
		const Result<Entity> entity = edit.Find(id);
		if (!entity)
			return entity.GetError();
		if (!world.Has<Transform>(*entity))
			return Error{std::format("\"{}\" has no Transform. Component.Add gives it one", world.NameOf(*entity))};
		mat4 joint;
		if (animations.FindJoint(world, *entity, joint) != Entity::None)
			return Error{
				std::format("\"{}\" is attached to a joint, which decides its position regardless of its Transform",
					world.NameOf(*entity))};
		wanted.insert(*entity);
	}
	for (const Entity entity : world.InOrder()) // Parents first: where the others are depends on them.
	{
		if (!wanted.contains(entity))
			continue;
		const Entity parent = world.ParentOf(entity);
		const mat4 toWorld = parent == Entity::None ? mat4(1.0f) : WorldMatrix(world, parent, animations);
		if (glm::determinant(mat3(toWorld)) == 0)
			return Error{std::format("\"{}\" cannot be placed in the world, because \"{}\" has a scale of 0",
				world.NameOf(entity), world.NameOf(parent))};
		Transform local = *world.TryGet<Transform>(entity);
		const mat4 matrix = MultiplyPlaces(toWorld, LocalMatrix(local));
		const std::optional<Footing> footing = FindFooting(session, world, entity, vec3(matrix[3]));
		if (!footing)
			return Error{std::format("there is no terrain below or above \"{}\"", world.NameOf(entity))};
		const mat4 toLocal = glm::inverse(toWorld);
		const vec3 up = arguments.Aligns ? footing->Up : vec3(0, 1, 0);
		local.Position = vec3(toLocal * vec4(footing->Place + up * arguments.Offset, 1));
		if (arguments.Aligns)
		{
			// Where its top and the terrain's up are for its parent. So nothing that is mirrored or stretched has to be
			// taken apart into a turn and a scale, and what stands upright already stays as it is.
			const vec3 top = local.Rotation * vec3(0, local.Scale.y < 0 ? -1 : 1, 0);
			const quat turn = TurnBetween(glm::normalize(top), glm::normalize(mat3(toLocal) * up));
			local.Rotation = glm::normalize(turn * local.Rotation);
		}
		edit.SetComponent(entity, local);
	}
	return Json::MakeObject();
}

} // namespace

void AddTerrainCommands(CommandRegistry& commands, Session& session)
{
	const auto run = [&session](auto function)
	{
		return [&session, function](EditContext& edit, const auto& arguments)
		{ return function(session, edit, arguments); };
	};

	commands.AddEdit<CreateArguments>(
		{"Terrain.Create", "Create terrain",
			"Creates a flat terrain with a new .terrain file, covered with its first layer, and returns Entity, "
			"TerrainData (the file as an asset) and Path. Its Position is at its center. Next: Terrain.Generate for "
			"hills, Terrain.Sculpt, Terrain.FillLayer and Terrain.Paint. Undoing this does not delete the file."},
		run(Create));
	commands.AddEdit<SculptArguments>(
		{"Terrain.Sculpt", "Sculpt terrain",
			"Shapes the terrain with a round brush along a line. Radius and heights are in meters in the world, "
			"regardless of the entity's scale. Raise with a line makes an even ridge, Lower a river bed, Ramp a road. "
			"Changed is false if the brush did not touch the terrain."},
		run(SculptGround));
	commands.AddEdit<PaintArguments>(
		{"Terrain.Paint", "Paint terrain",
			"Paints one of the terrain's four layers with a round brush along a line. A layer is only a plain color "
			"until Component.Set assigns the Terrain a Material for it, as in {\"Layer2.Material\": ...}."},
		run(PaintGround));
	commands.AddEdit<FillArguments>(
		{"Terrain.FillLayer", "Fill terrain layer",
			"Paints a layer everywhere at once, or only within a range of slopes and heights. For natural terrain: "
			"grass everywhere, then rock with SlopeFrom 30, then sand with HeightTo a little above the water."},
		run(Fill));
	commands.AddEdit<LevelArguments>(
		{"Terrain.Flatten", "Flatten whole terrain", "Makes the whole terrain flat. Painted layers are kept."},
		run(LevelGround));
	commands.AddEdit<SmoothArguments>(
		{"Terrain.Smooth", "Smooth whole terrain",
			"Removes small bumps everywhere, for example the steps from a height image with 8 bits."},
		run(SmoothGround));
	commands.AddEdit<GenerateArguments>(
		{"Terrain.Generate", "Generate terrain",
			"Creates hills and valleys everywhere. The same numbers always make the same terrain. Painted layers are "
			"kept: use Terrain.FillLayer afterward to put rock on steep slopes."},
		run(GenerateGround));
	commands.AddEdit<ImportArguments>(
		{"Terrain.Import", "Import heights",
			"Reads the heights from an image that was made in another program: black is Lowest, white Highest. Returns "
			"Cells, the image's Pixels and its Bits. With 8 bits there are only 256 heights, which look like steps: "
			"Terrain.Smooth removes them."},
		run(Import));
	commands.AddEdit<ResizeArguments>({"Terrain.Resize", "Resize terrain",
										  "Adds cells at the sides of a terrain, at the height of its edge, or removes "
										  "some. The terrain and its entity stay where they are, so the entity is no "
										  "longer at the center if one side gets more than the other."},
		run(Resize));
	commands.AddEdit<SetHeightsArguments>(
		{"Terrain.SetHeights", "Set terrain heights",
			"Sets a grid of heights over a rectangle of the terrain, with smooth transitions between them. A few "
			"numbers are enough for a wide landscape. The rest of the terrain is unchanged, so there may be a cliff at "
			"the edge of the rectangle."},
		run(SetHeights));
	commands.AddQuery<ReadArguments>(
		{"Terrain.Read", "Read terrain",
			"Returns the size of a terrain, the Middle of its ground, its lowest and highest points and how much of it "
			"each layer covers (Shares, 0 to 1). For each of the Points: Height, Slope in degrees, Normal, Layer (1 to "
			"4, the strongest) and Shares, or null if it is not over the terrain. With From, To, Columns and Rows: "
			"Heights row by row, null outside the terrain. While the game is running, its terrain is read."},
		[&](const ReadArguments& arguments) { return Read(session, arguments); });
	commands.AddEdit<MakeOwnArguments>(
		{"Terrain.MakeUnique", "Make terrain file unique",
			"Copies the ground of a terrain to a new file and uses that from now on. For a duplicated terrain that is "
			"meant to become different: until then both use the same file and change together."},
		run(MakeOwn));
	commands.AddEdit<PlaceOnGroundArguments>({"Entity.PlaceOnGround", "Snap to terrain",
												 "Moves each entity straight down or up onto the terrain. Its Position "
												 "is then on the ground, not its lower edge: see Offset."},
		run(PlaceOnGround));
}

} // namespace Engine::Editor
