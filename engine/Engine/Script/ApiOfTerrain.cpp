// The ground of a level: how it is somewhere, and digging in it.
#include "Engine/Script/ScriptBind.h"
#include "Engine/Terrain/GameTerrains.h"
#include "Engine/Terrain/HeightGrid.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine
{

namespace
{

GameTerrains TerrainsOf(const ScriptCall& call)
{
	const ScriptGame& game = call.Game();
	return {game.Content(), game.Assets(), [&game](Entity entity) { return game.IsGoing(entity); }};
}

// None: the nearest one is meant.
Entity ChosenOf(const ScriptCall& call, const std::optional<LivingEntity>& terrain)
{
	if (!terrain)
		return Entity::None;
	const World& world = call.Game().Content();
	if (!world.TryGet<Terrain>(terrain->At))
		FailScript(
			std::format("terrain has to be an entity with a Terrain, and \"{}\" has none", world.NameOf(terrain->At)));
	return terrain->At;
}

void ExpectShare(float value, std::string_view name)
{
	if (!(value >= 0 && value <= 1))
		FailScript(std::format("{} has to be from 0 to 1, not {}", name, value));
}

BrushWay WayOf(const vec3& place, float radius, float falloff = BrushWay().Falloff)
{
	if (!(radius > 0))
		FailScript(std::format("radius has to be more than 0, not {}", radius));
	ExpectShare(falloff, "falloff");
	return {.Points = {place}, .Radius = radius, .Falloff = falloff};
}

// Nil: there is no ground. Otherwise whether it is another one now.
std::optional<bool> Change(const ScriptCall& call, const vec3& place, const std::optional<LivingEntity>& terrain,
	const std::function<Ground(const PlacedGround& ground)>& change)
{
	GameTerrains terrains = TerrainsOf(call);
	const std::optional<GameTerrains::Found> found = terrains.Find(place, ChosenOf(call, terrain));
	return found ? std::optional(terrains.Put(*found, change(found->Placed))) : std::nullopt;
}

struct Rectangle
{
	vec2 Low{0.0f}, High{0.0f};
};
Rectangle RectangleOf(const ScriptCall& call, const vec3& from, const vec3& to, int columns, int rows)
{
	if (columns < 2 || rows < 2)
		FailScript("there have to be 2 columns and 2 rows or more, because the outer ones lie on the edges");
	if (static_cast<int64_t>(columns) * rows > HeightGrid::Most)
		FailScript(std::format(
			"{} columns and {} rows are too many at once: at most {} numbers", columns, rows, HeightGrid::Most));
	if (from.x == to.x || from.z == to.z)
		FailScript(
			"from and to have to be two corners of a rectangle as seen from above, so both x and z have to differ");
	LuaHooks::Count(call.L, columns * rows);
	return {.Low = {std::min(from.x, to.x), std::min(from.z, to.z)},
		.High = {std::max(from.x, to.x), std::max(from.z, to.z)}};
}

std::vector<float> HeightsAt(lua_State* L, int index, size_t count)
{
	std::vector<float> heights;
	heights.reserve(count);
	for (size_t i = 1; i <= count; i++)
	{
		const int type = lua_rawgeti(L, index, static_cast<lua_Integer>(i));
		const auto height = static_cast<float>(lua_tonumber(L, -1));
		const bool isUnknown = type == LUA_TBOOLEAN && !lua_toboolean(L, -1);
		if (!isUnknown && (type != LUA_TNUMBER || !std::isfinite(height)))
			FailScript(std::format("heights[{}] has to be a number, or false where the ground stays as it is, not {}",
				i, DescribeAt(L, -1)));
		heights.push_back(isUnknown ? std::numeric_limits<float>::quiet_NaN() : height);
		lua_pop(L, 1);
	}
	return heights;
}

} // namespace

void AddTerrainApi(ApiBuilder& api)
{
	api.Table("Terrain",
		"The ground of a Terrain. Every function takes the one whose ground is nearest, straight below or above the "
		"place, or the entity given as the last argument. What asks gives nil where there is no ground. What changes "
		"something gives nil if there is no terrain to change, and false if the place is too far from it. Layers are "
		"counted from 1 to 4. What is changed is seen at once, lasts until the scene is loaded anew and is never "
		"saved");
	api.Function("HeightAt", {"place", "terrain"},
		"How high the ground lies there, in the world: transform.Position = place:With{ y = Terrain.HeightAt(place) }.",
		[](ScriptCall& call, const vec3& place, const std::optional<LivingEntity>& terrain) -> std::optional<float>
		{
			const std::optional<vec3> ground = TerrainsOf(call).PlaceAt(place, ChosenOf(call, terrain));
			return ground ? std::optional(ground->y) : std::nullopt;
		});
	api.Function("NormalAt", {"place", "terrain"},
		"Which way is up from the ground there, of length 1: its y is 1 where it is flat and less the steeper it is.",
		[](ScriptCall& call, const vec3& place, const std::optional<LivingEntity>& terrain)
		{ return TerrainsOf(call).NormalAt(place, ChosenOf(call, terrain)); });
	api.Function("LayerAt", {"place", "terrain"}, "The layer that is painted there more than any other: for footsteps.",
		[](ScriptCall& call, const vec3& place, const std::optional<LivingEntity>& terrain) -> std::optional<int>
		{
			const std::optional<LayerShares> shares = TerrainsOf(call).SharesAt(place, ChosenOf(call, terrain));
			return shares ? std::optional(StrongestLayer(*shares) + 1) : std::nullopt;
		});
	api.Function("SharesAt", {"place", "terrain"},
		"How much of each of the four layers is painted there: four numbers, together 1.",
		[](ScriptCall& call, const vec3& place,
			const std::optional<LivingEntity>& terrain) -> std::optional<std::vector<float>>
		{
			const std::optional<LayerShares> shares = TerrainsOf(call).SharesAt(place, ChosenOf(call, terrain));
			if (!shares)
				return {};
			std::vector<float> out;
			for (const uint8_t share : *shares)
				out.push_back(static_cast<float>(share) / 255);
			return out;
		});
	api.Function("Size", {"terrain"},
		"How many metres it is wide along its own X and along its own Z. Without an argument that of the first one "
		"there is. Its entity stands in the middle, unless Terrain.Resize gave one side more than the other.",
		[](ScriptCall& call, const std::optional<LivingEntity>& terrain) -> std::optional<vec2>
		{
			const GameTerrains terrains = TerrainsOf(call);
			const Entity chosen = ChosenOf(call, terrain);
			const std::optional<GameTerrains::Found> found =
				chosen == Entity::None ? terrains.FindFirst() : terrains.Find(vec3(0), chosen);
			if (!found)
				return {};
			const mat4& world = found->Placed.WorldFromCells;
			return vec2(found->Placed.Cells->Cells()) * vec2(glm::length(vec3(world[0])), glm::length(vec3(world[2])));
		});
	api.Function("Heights", {"from", "to", "columns", "rows", "terrain"},
		   "Many heights at once, over a rectangle between two corners: a list, row by row from -Z to +Z, each from -X "
		   "to +X, with the outer ones on the edges. False where there is no ground. At most 65536 numbers. Without a "
		   "terrain it is the one whose ground is nearest to the middle between the corners, and only for that their y "
		   "counts.",
		   [](ScriptCall& call, const vec3& from, const vec3& to, int columns, int rows,
			   const std::optional<LivingEntity>& terrain)
		   {
			   const Rectangle where = RectangleOf(call, from, to, columns, rows);
			   const std::optional<GameTerrains::Found> found =
				   TerrainsOf(call).Find((from + to) * 0.5f, ChosenOf(call, terrain));
			   if (!found)
			   {
				   lua_pushnil(call.L);
				   return Results{1};
			   }
			   const HeightGrid grid = ReadHeights(found->Placed, where.Low, where.High, columns, rows);
			   lua_createtable(call.L, static_cast<int>(grid.Heights.size()), 0);
			   for (size_t i = 0; i < grid.Heights.size(); i++)
			   {
				   if (std::isnan(grid.Heights[i]))
					   lua_pushboolean(call.L, false);
				   else
					   lua_pushnumber(call.L, grid.Heights[i]);
				   lua_rawseti(call.L, -2, static_cast<lua_Integer>(i) + 1);
			   }
			   return Results{1};
		   })
		.Returns = "list of number?";

	api.Function("Raise", {"place", "radius", "metres", "falloff", "terrain"},
		"Raises the ground, or digs with less than 0 metres: so much in the middle, and less towards the radius. "
		"falloff is the part of the radius over which it gets less: 0 is a pit with upright walls, 1 a round bowl, and "
		"0.5 without it. Gives back whether the ground is another one now.",
		[](ScriptCall& call, const vec3& place, float radius, float metres, std::optional<float> falloff,
			const std::optional<LivingEntity>& terrain)
		{
			const SculptStroke stroke{.Tool = metres < 0 ? TerrainTool::Lower : TerrainTool::Raise,
				.Way = WayOf(place, radius, falloff.value_or(BrushWay().Falloff)),
				.Amount = std::abs(metres)};
			return Change(call, place, terrain, [&](const PlacedGround& ground) { return Sculpt(ground, stroke); });
		});
	api.Function("Flatten", {"place", "radius", "height", "strength", "terrain"},
		"Brings the ground to a height in the world, so that something can stand on it. With a strength below 1 only "
		"that part of the way, for what happens little by little. Answers like Raise.",
		[](ScriptCall& call, const vec3& place, float radius, float height, std::optional<float> strength,
			const std::optional<LivingEntity>& terrain)
		{
			const SculptStroke stroke{.Tool = TerrainTool::Flatten,
				.Way = WayOf(place, radius),
				.Amount = strength.value_or(1),
				.Height = height};
			ExpectShare(stroke.Amount, "strength");
			return Change(call, place, terrain, [&](const PlacedGround& ground) { return Sculpt(ground, stroke); });
		});
	api.Function("Smooth", {"place", "radius", "strength", "terrain"},
		"Takes away bumps that are narrower than a quarter of the radius, or than three cells if that is more. Answers "
		"like Raise.",
		[](ScriptCall& call, const vec3& place, float radius, std::optional<float> strength,
			const std::optional<LivingEntity>& terrain)
		{
			SculptStroke stroke{
				.Tool = TerrainTool::Smooth, .Way = WayOf(place, radius), .Amount = strength.value_or(1)};
			ExpectShare(stroke.Amount, "strength");
			return Change(call, place, terrain,
				[&](const PlacedGround& ground)
				{
					// Nothing is narrower than a cell, so with a small radius nothing would happen at all.
					const float cell = glm::length(vec3(ground.WorldFromCells[0]));
					stroke.Scale = std::max(radius / 4, 3 * cell);
					return Sculpt(ground, stroke);
				});
		});
	api.Function("Paint", {"place", "radius", "layer", "strength", "terrain"},
		"Paints a layer, 1 to 4: tracks, ash around a fire. With a strength below 1 it only goes that part of the way "
		"from what is there. Answers like Raise.",
		[](ScriptCall& call, const vec3& place, float radius, int layer, std::optional<float> strength,
			const std::optional<LivingEntity>& terrain)
		{
			if (layer < 1 || layer > Ground::Layers)
				FailScript(std::format("layer has to be from 1 to {}, not {}", Ground::Layers, layer));
			const PaintStroke stroke{.Way = WayOf(place, radius),
				.Layer = layer - 1,
				.Amount = strength.value_or(1),
				.Seed = call.Game().NextStroke()};
			ExpectShare(stroke.Amount, "strength");
			return Change(call, place, terrain, [&](const PlacedGround& ground) { return Paint(ground, stroke); });
		});
	api.Function("SetHeights", {"from", "to", "columns", "heights", "terrain"},
		   "Gives the ground a form by numbers, in the order of Heights: they lie over the rectangle between two "
		   "corners, with as many to each row as there are columns, and between them it runs smoothly. So few of them "
		   "make wide hills. False: there it stays as it is. Without a terrain it is the one that Heights would read. "
		   "Answers like Raise.",
		   [](ScriptCall& call, const vec3& from, const vec3& to, int columns, LuaTable heights,
			   const std::optional<LivingEntity>& terrain)
		   {
			   const size_t count = lua_rawlen(call.L, heights.Index);
			   if (count > static_cast<size_t>(HeightGrid::Most))
				   FailScript(
					   std::format("heights has {} numbers, and at most {} go at once", count, HeightGrid::Most));
			   if (columns >= 2 && count % static_cast<size_t>(columns) != 0)
				   FailScript(std::format(
					   "heights has {} numbers, which does not come out even with {} in each row", count, columns));
			   const Rectangle where = RectangleOf(
				   call, from, to, columns, columns >= 2 ? static_cast<int>(count / static_cast<size_t>(columns)) : 0);
			   const HeightGrid grid{.Columns = columns, .Heights = HeightsAt(call.L, heights.Index, count)};
			   return Change(call, (from + to) * 0.5f, terrain,
				   [&](const PlacedGround& ground) { return PutHeights(ground, grid, where.Low, where.High); });
		   })
		.Parameters[3]
		.Type = "list of number";
}

} // namespace Engine
