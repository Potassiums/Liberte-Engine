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
#include <functional>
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

constexpr std::string_view s_EntityNote = "The one with the Terrain";
constexpr std::string_view s_SlopeNote =
	"Degrees: 0 is flat, 90 a wall. Only where it is between SlopeFrom and SlopeTo, with a soft edge of 4 degrees";

struct CreateArguments
{
	std::string Name = "Terrain";
	std::string Path;
	AssetId Ground;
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
		{.Note = "Of its new file, from the project's folder. Empty: Terrains/Terrain.terrain, or one with a number"});
	type.Field("Ground", &CreateArguments::Ground,
		{.Note = "Shows this one instead of making a new file. Width and Depth do not count then",
			.AssetKind = Ground::s_AssetKind});
	type.Field("Width", &CreateArguments::Width,
		{.Note = "Cells along X, a multiple of 128", .Min = Ground::BlockCells, .Max = s_MostCells});
	type.Field("Depth", &CreateArguments::Depth,
		{.Note = "Cells along Z, a multiple of 128", .Min = Ground::BlockCells, .Max = s_MostCells});
	type.Field("Spacing", &CreateArguments::Spacing,
		{.Note = "How wide a cell is. Nothing narrower than two of them can be shaped",
			.Unit = "m",
			.Min = 0.05,
			.Max = 100});
	type.Field("Position", &CreateArguments::Position, {.Note = "Of its middle, in the world", .Unit = "m"});
	type.Field("Parent", &CreateArguments::Parent, {.Note = "Null: at the top"});
	type.Field("IsSolid", &CreateArguments::IsSolid, {.Note = "Gives it a Collider of the shape Terrain"});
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
		{.Note = "[x, y, z] in the world. The brush goes along the line through them, or stays at a single one. Only "
				 "where they are over the terrain counts, not how high",
			.Unit = "m",
			.IsRequired = true});
	type.Field("Radius", static_cast<float T::*>(&BrushArguments::Radius), {.Unit = "m", .Min = 0.01});
	type.Field("Falloff", static_cast<float T::*>(&BrushArguments::Falloff),
		{.Note = "0: as strong up to its edge. 1: it gets weaker from its middle on", .Min = 0, .Max = 1});
	type.Field("IsSpray", static_cast<bool T::*>(&BrushArguments::IsSpray),
		{.Note = "False: each place changes once, by how near the line comes to it. True: each point is a place where "
				 "the brush stood for an equal part of the time, as in a drag of the mouse. If the terrain is tilted, "
				 "such points have to lie on it"});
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
		{.Note = "Raise, Lower and Noise: metres. The others: how much of the way they go, 0 to 1", .Min = 0});
	type.Field("Height", &SculptArguments::Height,
		{.Note = "Of Flatten, a number: metres in the world. Without it: as high as it is at the first point"});
	type.Field("Scale", &SculptArguments::Scale,
		{.Note = "Noise: how wide its bumps are. Smooth: bumps that are narrower go. 0: a quarter of the Radius",
			.Unit = "m",
			.Min = 0});
	type.Field("Seed", static_cast<int SculptArguments::*>(&BrushArguments::Seed),
		{.Note = "Of Noise: another number makes other bumps"});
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
		{.Note = "1 to 4: Layer1 to Layer4 of the Terrain say what each looks like",
			.Min = 1,
			.Max = Ground::Layers,
			.IsRequired = true});
	type.Field("Amount", &PaintArguments::Amount, {.Note = "1: nothing but this layer", .Min = 0, .Max = 1});
	type.Field("Erases", &PaintArguments::Erases, {.Note = "Takes the layer away instead"});
	type.Field("SlopeFrom", &PaintArguments::SlopeFrom, {.Note = s_SlopeNote, .Min = 0, .Max = 90});
	type.Field("SlopeTo", &PaintArguments::SlopeTo, {.Min = 0, .Max = 90});
	type.Field("Seed", static_cast<int PaintArguments::*>(&BrushArguments::Seed),
		{.Note = "For many weak strokes over each other: another number each time, or they are lost in rounding"});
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
		{.Note = "A number: only from this height in the world on, with a soft edge of a metre"});
	type.Field("HeightTo", &FillArguments::HeightTo, {.Note = "A number: only up to this height"});
	type.Field("Amount", &FillArguments::Amount, {.Note = "1: nothing but this layer", .Min = 0, .Max = 1});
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
	type.Field("Height", &LevelArguments::Height, {.Note = "In the world", .Unit = "m"});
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
	type.Field("Scale", &SmoothArguments::Scale, {.Note = "Bumps that are narrower go", .Unit = "m", .Min = 0});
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
	type.Field("Seed", &GenerateArguments::Seed, {.Note = "Another number makes another land"});
	type.Field("Height", &GenerateArguments::Height,
		{.Note = "From the lowest valley, which is as high as the entity, to the highest hill",
			.Unit = "m",
			.Min = 0,
			.Max = Ground::Farthest});
	type.Field("Scale", &GenerateArguments::Scale,
		{.Note = "How wide the largest hills are. Four times the Height or more is land one can walk on",
			.Unit = "m",
			.Min = 1});
	type.Field("Roughness", &GenerateArguments::Roughness,
		{.Note = "0: smooth as dunes. 1: full of rocks", .Min = 0, .Max = 1});
	type.Field("Ridges", &GenerateArguments::Ridges, {.Note = "0: round hills. 1: sharp crests", .Min = 0, .Max = 1});
	type.Field("Adds", &GenerateArguments::Adds, {.Note = "True: on top of what is there. False: in place of it"});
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
		{.Note = "A .png, or a .raw or .r16 with 16 bits for each height. Anywhere on the disk, or from the project's "
				 "folder. It is not copied into the project",
			.IsRequired = true});
	type.Field("Lowest", &ImportArguments::Lowest, {.Note = "How high black is in the world", .Unit = "m"});
	type.Field("Highest", &ImportArguments::Highest, {.Note = "How high white is in the world", .Unit = "m"});
	type.Field("Resizes", &ImportArguments::Resizes,
		{.Note =
				"True: the terrain gets as many cells as the picture has pixels, rounded to 128 and at most 4096 along "
				"its longer side. If that is another size, all of it is of the first layer again. False: the picture "
				"is "
				"stretched over it"});
	type.Field("FlipsZ", &ImportArguments::FlipsZ,
		{.Note = "False: the picture's upper edge lies at -Z. True: at +Z, as some programs save them"});
	type.Field("Width", &ImportArguments::Width,
		{.Note = "Of a .raw that is not square: how many heights make a row", .Min = 0});
	type.Field("IsBigEndian", &ImportArguments::IsBigEndian,
		{.Note = "Of a .raw from a program for the Mac: the larger byte comes first. If it is wrong, the land is full "
				 "of spikes"});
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
		{.Note = "Cells that are added at -X, or with less than 0 cut off. All four are multiples of 128"});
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
		{.Note = "[x, y, z] in the world: a corner of a rectangle seen from above. Its y does not count",
			.Unit = "m",
			.IsRequired = true});
	type.Field("To", &SetHeightsArguments::To, {.Note = "The opposite corner", .Unit = "m", .IsRequired = true});
	type.Field("Columns", &SetHeightsArguments::Columns,
		{.Note = "How many heights lie along X, the first and the last on the rectangle's edges",
			.Min = 1,
			.IsRequired = true});
	type.Field("Heights", &SetHeightsArguments::Heights,
		{.Note = "In the world. Row by row, the first at the smallest Z, each from the smallest X on. At most 65536",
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
		{.Note = "[x, y, z] in the world: what the ground is like straight below or above each", .Unit = "m"});
	type.Field("From", &ReadArguments::From,
		{.Note = "[x, y, z] in the world: a corner of a rectangle whose Heights are wanted, as Terrain.SetHeights "
				 "takes them. With To, Columns and Rows"});
	type.Field("To", &ReadArguments::To, {.Note = "The opposite corner"});
	type.Field("Columns", &ReadArguments::Columns, {.Note = "How many heights along X", .Min = 0});
	type.Field("Rows", &ReadArguments::Rows, {.Note = "How many heights along Z", .Min = 0});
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
		{.Note = "Of the new file, from the project's folder: Terrains/Island.terrain. Empty: as the old one, with a "
				 "number"});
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
		{.Note =
				"How high above the ground its Position is: 0.5 for a cube of a metre, whose Position is in its middle",
			.Unit = "m"});
	type.Field("Aligns", &PlaceOnGroundArguments::Aligns,
		{.Note = "True: it is turned so that it stands upright on the slope, as grass or a rock does"});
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
			std::format("\"{}\" has no Terrain. Terrain.Create makes an entity with one", world.NameOf(entity))};
	if (!terrain->Dug)
	{
		if (!terrain->Ground)
			return Error{std::format("the Terrain of \"{}\" has no Ground. Component.Set gives it a .terrain file, and "
									 "Terrain.Create makes a new one",
				world.NameOf(entity))};
		if (const auto ground = session.Assets().Kept<GroundBook>().Load(terrain->Ground); !ground)
			return ground.GetError();
	}
	std::optional<PlacedGround> placed =
		PlaceGround(*terrain, session.Assets(), WorldMatrix(world, entity, session.Animations()));
	if (!placed)
		return Error{std::format("\"{}\" is scaled to nothing", world.NameOf(entity))};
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
	if (terrain && terrain->Ground)
		if (const Result<std::shared_ptr<const Ground>> ground = edit.ReadGround(terrain->Ground); !ground)
			return ground.GetError();
	Result<PlacedGround> placed = FindPlaced(session, edit.Scene(), *entity);
	if (!placed)
		return placed.GetError();
	return Target{*entity, terrain->Ground, placed.Take()};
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
	return Error{
		std::format("\"{}\" stands upright like a wall, so its ground cannot be brought to a height in the world. "
					"Turn it so that it lies",
			edit.Scene().NameOf(target.At))};
}

Result<void> CheckSides(ivec2 cells, float spacing)
{
	const float longest = static_cast<float>(std::max(cells.x, cells.y)) * spacing;
	if (longest <= s_LongestSide)
		return {};
	return Error{std::format("{} x {} cells of {} m are {} m to a side, and {} are the most", cells.x, cells.y, spacing,
		longest, s_LongestSide)};
}

// All entities that show a ground which is to get so many cells. An error if one of them would get too wide.
Result<std::vector<Entity>> FindShowing(const World& world, const Target& target, ivec2 cells)
{
	std::vector<Entity> all;
	for (const Entity entity : world.InOrder())
		if (const Terrain* terrain = world.TryGet<Terrain>(entity); terrain && terrain->Ground == target.Id)
		{
			if (const Result<void> good = CheckSides(cells, terrain->Spacing); !good)
				return entity == target.At ? good.GetError()
										   : Error{std::format("\"{}\" shows the same ground: {}", world.NameOf(entity),
												 good.GetError().Message)};
			all.push_back(entity);
		}
	return all;
}

Result<void> CheckMultiple(const char* name, int cells)
{
	if (cells % Ground::BlockCells == 0)
		return {};
	const int below = (cells / Ground::BlockCells - (cells < 0 ? 1 : 0)) * Ground::BlockCells;
	return Error{std::format("{} has to be a multiple of {}, as {} or {}, not {}", name, Ground::BlockCells, below,
		below + Ground::BlockCells, cells)};
}

// Makes a file for a ground. Without a path it gets a name that is free.
Result<AssetId> CreateFile(
	Session& session, const std::string& path, const std::string& folder, const std::string& name, const Ground& ground)
{
	if (!path.empty() && PathFromUtf8(path).extension() != ".terrain")
		return Error{"the name of a terrain's file has to end in .terrain", path};
	return session.Assets().Create(
		path.empty() ? FreePath(session.ProjectFolder(), folder, name) : path, PackGround(ground));
}

Result<Json> Create(Session& session, EditContext& edit, const CreateArguments& arguments)
{
	AssetDatabase& assets = edit.Assets();
	ivec2 cells(arguments.Width, arguments.Depth);
	if (arguments.Ground)
	{
		if (!arguments.Path.empty())
			return Error{"Path names a new file, and Ground one that is there: only one of them can be given"};
		const Result<std::shared_ptr<const Ground>> ground = assets.Kept<GroundBook>().Load(arguments.Ground);
		if (!ground)
			return ground.GetError();
		cells = (*ground)->Cells();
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
				std::format("nothing can be placed below \"{}\", which is scaled to nothing", world.NameOf(parent))};
		position = vec3(glm::inverse(toWorld) * vec4(position, 1));
	}
	const Result<Entity> entity = edit.Create(arguments.Name, parent);
	if (!entity)
		return entity.GetError();
	edit.SetComponent(*entity, Transform{.Position = position});
	if (arguments.IsSolid)
		if (const Result<void> good = edit.AddComponent(*entity, "Collider", Json::MakeObject({{"Shape", "Terrain"}}));
			!good)
			return good.GetError();

	// The file comes last: it stays, also if something after it goes wrong.
	AssetId id = arguments.Ground;
	if (!id)
	{
		const Result<AssetId> made =
			CreateFile(session, arguments.Path, "Terrains", "Terrain.terrain", Ground(cells / Ground::BlockCells));
		if (!made)
			return made.GetError();
		id = *made;
	}
	edit.SetComponent(*entity, Terrain{.Ground = id, .Spacing = arguments.Spacing});
	return Json::MakeObject(
		{{"Entity", world.IdOf(*entity).ToText()}, {"Ground", id.ToText()}, {"Path", assets.Find(id)->Path}});
}

// ---------------------------------------------------------------------------------------------------------------------

Result<void> CheckWay(const BrushWay& way, const PlacedGround& ground)
{
	const size_t count = way.Points.size();
	if (count == 0)
		return Error{"Points is empty. The brush needs at least one place to go to"};
	if (count > s_MostPoints)
		return Error{std::format("{} points are more than the {} that one stroke can have. Split it, or leave some out",
			count, s_MostPoints)};
	if (WorkOf(ground, way) > s_MostWork)
		return Error{
			std::format("a brush with {} points and a Radius of {} m takes too long. Give it fewer points, or a "
						"smaller Radius",
				count, way.Radius)};
	return {};
}

Result<void> CheckSlopes(float from, float to)
{
	if (from <= to)
		return {};
	return Error{std::format("SlopeFrom is {} and SlopeTo {}: nothing is between them", from, to)};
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
		return "Roughen terrain";
	case TerrainTool::Ramp:
		return "Ramp on terrain";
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
		return Error{std::format("Amount is {}, but for this Tool it says how much of the way it goes: 0 to 1. Only "
								 "Raise, Lower and Noise take metres",
			arguments.Amount)};
	if (tool == TerrainTool::Ramp && arguments.Points.size() < 2)
		return Error{"a Ramp needs at least two points: where it begins and where it ends"};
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
		return Error{std::format("HeightFrom is {} and HeightTo {}: nothing is between them", **from, **to)};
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
		return Error{"File is empty. It names a picture of heights"};
	const Result<GreyImage> picture = ReadHeightPicture(session.ProjectFolder() / PathFromUtf8(arguments.File),
		{.RawWidth = static_cast<uint32_t>(arguments.Width), .IsBigEndian = arguments.IsBigEndian});
	if (!picture)
		return picture.GetError();

	PlacedGround placed = target->Placed;
	const ivec2 wanted = CellsFor(*picture);
	if (arguments.Resizes && wanted != placed.Cells->Cells())
	{
		if (const Result<std::vector<Entity>> all = FindShowing(edit.Scene(), *target, wanted); !all)
			return Error{all.GetError().Message + ". Make Spacing smaller, or give Resizes false"};
		Terrain terrain = *edit.Scene().TryGet<Terrain>(target->At);
		terrain.Dug = std::make_shared<const Ground>(wanted / Ground::BlockCells);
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

// Moves an entity to a place next to it, without what is below it.
void Shift(EditContext& edit, Entity entity, vec3 by)
{
	const World& world = edit.Scene();
	Transform moved = world.Has<Transform>(entity) ? *world.TryGet<Transform>(entity) : Transform();
	moved.Position = vec3(LocalMatrix(moved) * vec4(by, 1));
	edit.SetComponent(entity, moved);
	const std::function<void(Entity)> moveBack = [&](Entity parent)
	{
		for (const Entity child : std::vector(world.ChildrenOf(parent)))
			if (const Transform* transform = world.TryGet<Transform>(child))
			{
				Transform stays = *transform;
				stays.Position -= by;
				edit.SetComponent(child, stays);
			}
			else
				moveBack(child); // It is where its parent is.
	};
	moveBack(entity);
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
			std::format("the terrain has {} x {} cells, and with this it would have less than {} or more than {} "
						"to a side",
				before.Cells().x, before.Cells().y, Each, s_MostCells)};
	const ivec2 has = before.Blocks();
	if (has.x + std::min(margins.West, margins.East) <= 0 || has.y + std::min(margins.North, margins.South) <= 0)
		return Error{"nothing of the old land would be left"};
	const World& world = edit.Scene();
	const Result<std::vector<Entity>> all = FindShowing(world, *target, blocks * Each);
	if (!all)
		return all.GetError();
	Result<Json> answer = Put(edit, *target, Resized(before, margins));
	const vec2 shift = margins.Shift();
	if (shift != vec2(0))
		for (const Entity entity : *all)
		{
			const float spacing = world.TryGet<Terrain>(entity)->Spacing;
			Shift(edit, entity, vec3(shift.x, 0, shift.y) * spacing);
		}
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
		return Error{std::format("{} heights are more than the {} that can be set at once. Fewer of them are stretched "
								 "smoothly over the rectangle",
			count, s_MostHeights)};
	if (count == 0 || count % static_cast<size_t>(arguments.Columns) != 0)
		return Error{std::format("Heights has {} numbers, which make no whole rows of {}", count, arguments.Columns)};
	const auto [low, high] = RectangleOf(arguments.From, arguments.To);
	if (!(low.x < high.x && low.y < high.y))
		return Error{"From and To are opposite corners of a rectangle seen from above: both x and z have to differ"};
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
		return Error{"From, To, Columns and Rows are needed all four for Heights, or none of them"};
	const size_t count = static_cast<size_t>(arguments.Columns) * static_cast<size_t>(arguments.Rows);
	if (count > s_MostHeights || arguments.Points.size() > s_MostHeights)
		return Error{std::format("{} places are more than the {} that can be read at once. Fewer of them over the same "
								 "rectangle show its hills as well",
			std::max(count, arguments.Points.size()), s_MostHeights)};

	const Ground& ground = *placed->Cells;
	const Bounds box = placed->Box();
	const vec2 size = vec2(ground.Cells()) * GroundScale(*placed).CellSize();
	Json out = Json::MakeObject({{"Cells", ToList(ground.Cells())}, {"Size", ToJson(size)},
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
	const AssetEntry& old = *edit.Assets().Find(terrain.Ground);
	const std::filesystem::path path = PathFromUtf8(old.Path);
	const bool isInProject = !old.Path.empty() && old.Provider.empty();
	const Result<AssetId> made =
		CreateFile(session, arguments.Path, isInProject ? PathToUtf8(path.parent_path()) : "Terrains",
			isInProject ? PathToUtf8(path.filename()) : old.Name + ".terrain", *placed->Cells);
	if (!made)
		return made.GetError();
	terrain.Ground = *made;
	edit.SetComponent(*entity, terrain);
	return Json::MakeObject({{"Ground", made->ToText()}, {"Path", edit.Assets().Find(*made)->Path}});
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
			return Error{std::format(
				"\"{}\" hangs on a joint and is where that is, whatever its Transform says", world.NameOf(*entity))};
		wanted.insert(*entity);
	}
	for (const Entity entity : world.InOrder()) // Parents first: where the others are depends on them.
	{
		if (!wanted.contains(entity))
			continue;
		const Entity parent = world.ParentOf(entity);
		const mat4 toWorld = parent == Entity::None ? mat4(1.0f) : WorldMatrix(world, parent, animations);
		if (glm::determinant(mat3(toWorld)) == 0)
			return Error{std::format("\"{}\" cannot be placed in the world, because \"{}\" is scaled to nothing",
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
			"Adds a flat terrain with a new .terrain file, all of its first layer, and returns Entity, Ground (the "
			"file as an asset) and Path. It lies around its Position. Next: Terrain.Generate for hills, "
			"Terrain.Sculpt, Terrain.FillLayer and Terrain.Paint. When this is undone the file stays."},
		run(Create));
	commands.AddEdit<SculptArguments>(
		{"Terrain.Sculpt", "Sculpt terrain",
			"Shapes the ground with a round brush along a line. Radius and heights are metres in the world, however "
			"the entity is scaled. Raise with a line is an even ridge, Lower a river bed, Ramp a road. Changed is "
			"false if the brush reached nothing."},
		run(SculptGround));
	commands.AddEdit<PaintArguments>(
		{"Terrain.Paint", "Paint terrain",
			"Paints one of the terrain's four layers with a round brush along a line. A layer looks like nothing but a "
			"color until Component.Set gives the Terrain a Material for it, as in {\"Layer2.Material\": ...}."},
		run(PaintGround));
	commands.AddEdit<FillArguments>(
		{"Terrain.FillLayer", "Fill layer of terrain",
			"Paints a layer everywhere at once, or only where it is as steep and as high as said. For natural land: "
			"grass everywhere, then rock with SlopeFrom 30, then sand with HeightTo a little above the water."},
		run(Fill));
	commands.AddEdit<LevelArguments>(
		{"Terrain.Level", "Level terrain", "Makes all of a terrain flat. What is painted stays."}, run(LevelGround));
	commands.AddEdit<SmoothArguments>(
		{"Terrain.Smooth", "Smooth terrain",
			"Takes small bumps away everywhere, for example the steps that a height picture with 8 bits leaves."},
		run(SmoothGround));
	commands.AddEdit<GenerateArguments>(
		{"Terrain.Generate", "Generate terrain",
			"Makes hills and valleys everywhere. The same numbers make the same land again. What is painted stays: "
			"Terrain.FillLayer afterwards puts rock on what is steep."},
		run(GenerateGround));
	commands.AddEdit<ImportArguments>(
		{"Terrain.Import", "Import heights",
			"Takes the heights from a picture that another program has made: black is Lowest, white Highest. Returns "
			"Cells, the picture's Pixels and its Bits. With 8 bits there are only 256 heights, which look like steps: "
			"Terrain.Smooth takes them away."},
		run(Import));
	commands.AddEdit<ResizeArguments>(
		{"Terrain.Resize", "Resize terrain",
			"Adds cells at the sides of a terrain, as high as its edge is, or cuts some off. The land stays where it "
			"is: the entity moves, because it is always in the middle, and what is below it does not. In other scenes "
			"that show the same ground the land lies elsewhere afterwards."},
		run(Resize));
	commands.AddEdit<SetHeightsArguments>(
		{"Terrain.SetHeights", "Set heights of terrain",
			"Lays a grid of heights over a rectangle of the terrain, smoothly from one to the next. A few numbers are "
			"enough for wide land. The rest of the terrain stays, so there may be a cliff at the rectangle's edge."},
		run(SetHeights));
	commands.AddQuery<ReadArguments>(
		{"Terrain.Read", "Read terrain",
			"Tells how large a terrain is, between what heights it lies and how much of it each layer covers (Shares, "
			"0 to 1). For each of Points: Height, Slope in degrees, Normal, Layer (1 to 4, the strongest) and Shares, "
			"or null if it is not over the terrain. With From, To, Columns and Rows: Heights row by row, null beside "
			"the terrain. While a game is played: as it is there."},
		[&](const ReadArguments& arguments) { return Read(session, arguments); });
	commands.AddEdit<MakeOwnArguments>(
		{"Terrain.MakeOwn", "Give terrain its own file",
			"Copies the ground of a terrain into a new file and uses that from now on. For a copy of a terrain that "
			"shall become different: until then both show the same ground and change together."},
		run(MakeOwn));
	commands.AddEdit<PlaceOnGroundArguments>({"Entity.PlaceOnGround", "Place on ground",
												 "Moves each entity straight down or up onto the terrain. Its Position "
												 "comes to lie on the ground, not its lower edge: see Offset."},
		run(PlaceOnGround));
}

} // namespace Engine::Editor
