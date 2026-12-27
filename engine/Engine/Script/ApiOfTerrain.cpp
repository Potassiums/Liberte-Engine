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
		FailScript("there have to be at least 2 columns and 2 rows, because the outer ones are on the edges");
	if (static_cast<int64_t>(columns) * rows > HeightGrid::Most)
		FailScript(std::format("{} columns and {} rows are too many: at most {} numbers are allowed at once", columns,
			rows, HeightGrid::Most));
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
			FailScript(std::format("heights[{}] has to be a number, or false to leave the ground unchanged, not {}", i,
				DescribeAt(L, -1)));
		heights.push_back(isUnknown ? std::numeric_limits<float>::quiet_NaN() : height);
		lua_pop(L, 1);
	}
	return heights;
}

} // namespace

void AddTerrainApi(ApiBuilder& api)
{
	api.Table("Terrain", "The ground of a Terrain. Every function uses the terrain whose ground is nearest, directly "
						 "below or above the position, or the entity given as the last argument. Functions that read "
						 "return nil where there is no ground. Functions that change something return nil if there is "
						 "no terrain, and false if the position is too far from it. Layers are numbered from 1 to 4. "
						 "Changes are visible at once, last until the scene is loaded again and are never saved");
	api.Function("HeightAt", {"place", "terrain"},
		"The height of the ground at this position, in the world: transform.Position = place:With{ y = "
		"Terrain.HeightAt(place) }.",
		[](ScriptCall& call, const vec3& place, const std::optional<LivingEntity>& terrain) -> std::optional<float>
		{
			const std::optional<vec3> ground = TerrainsOf(call).PlaceAt(place, ChosenOf(call, terrain));
			return ground ? std::optional(ground->y) : std::nullopt;
		});
	api.Function("NormalAt", {"place", "terrain"},
		"The normal of the ground at this position, with a length of 1: its y is 1 where the ground is flat and "
		"smaller where it is steeper.",
		[](ScriptCall& call, const vec3& place, const std::optional<LivingEntity>& terrain)
		{ return TerrainsOf(call).NormalAt(place, ChosenOf(call, terrain)); });
	api.Function("LayerAt", {"place", "terrain"},
		"The strongest painted layer at this position: for example for footsteps.",
		[](ScriptCall& call, const vec3& place, const std::optional<LivingEntity>& terrain) -> std::optional<int>
		{
			const std::optional<LayerShares> shares = TerrainsOf(call).SharesAt(place, ChosenOf(call, terrain));
			return shares ? std::optional(StrongestLayer(*shares) + 1) : std::nullopt;
		});
	api.Function("SharesAt", {"place", "terrain"},
		"The strength of each of the four layers at this position: four numbers that add up to 1.",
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
		"The size in metres along its own X and its own Z. Without an argument, that of the first terrain. Its entity "
		"is at the centre, unless Terrain.Resize has added more to one side than to the other.",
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
		   "Returns many heights at once, over a rectangle between two corners: a list, row by row from -Z to +Z, each "
		   "from -X to +X, with the outer ones on the edges. false where there is no ground. At most 65536 numbers. "
		   "Without a terrain argument, the terrain whose ground is nearest to the centre of the rectangle is used; "
		   "the y of the corners only matters for this.",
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
		"Raises the ground by this many metres, or lowers it if the number is negative: fully at the centre, and less "
		"towards the radius. falloff is the part of the radius over which the effect fades out: 0 gives vertical "
		"walls, 1 a round bowl; 0.5 by default. Returns whether the ground has changed.",
		[](ScriptCall& call, const vec3& place, float radius, float metres, std::optional<float> falloff,
			const std::optional<LivingEntity>& terrain)
		{
			const SculptStroke stroke{.Tool = metres < 0 ? TerrainTool::Lower : TerrainTool::Raise,
				.Way = WayOf(place, radius, falloff.value_or(BrushWay().Falloff)),
				.Amount = std::abs(metres)};
			return Change(call, place, terrain, [&](const PlacedGround& ground) { return Sculpt(ground, stroke); });
		});
	api.Function("Flatten", {"place", "radius", "height", "strength", "terrain"},
		"Flattens the ground at a height in the world, so that something can stand on it. With a strength below 1 it "
		"only moves part of the way, for gradual changes. Returns the same as Raise.",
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
		"Removes bumps that are narrower than a quarter of the radius, or than three cells if that is more. Returns "
		"the same as Raise.",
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
		"Paints a layer, 1 to 4: tracks, ash around a fire. With a strength below 1 it is mixed with the existing "
		"layers. Returns the same as Raise.",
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
		   "Sets the ground to a grid of heights, in the same order as Heights: they are spread over the rectangle "
		   "between two corners, with the given number of columns in each row, and interpolated smoothly. A few "
		   "heights are enough for wide hills. false: the ground stays unchanged there. Without a terrain argument, "
		   "the same terrain as in Heights is used. Returns the same as Raise.",
		   [](ScriptCall& call, const vec3& from, const vec3& to, int columns, LuaTable heights,
			   const std::optional<LivingEntity>& terrain)
		   {
			   const size_t count = lua_rawlen(call.L, heights.Index);
			   if (count > static_cast<size_t>(HeightGrid::Most))
				   FailScript(std::format(
					   "heights has {} numbers, but at most {} are allowed at once", count, HeightGrid::Most));
			   if (columns >= 2 && count % static_cast<size_t>(columns) != 0)
				   FailScript(
					   std::format("heights has {} numbers, which do not make complete rows of {}", count, columns));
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
