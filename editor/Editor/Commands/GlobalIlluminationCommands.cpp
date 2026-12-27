#include "Editor/Commands/GlobalIlluminationCommands.h"

#include "Editor/Light/LightBaking.h"
#include "Editor/Session.h"
#include "Engine/Reflect/Value.h"
#include "Engine/Render/GlobalIllumination.h"
#include "Engine/Render/ProbeGrid.h"
#include "Engine/Terrain/Terrain.h"
#include "Engine/World/Transform.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>

namespace Engine::Editor
{

namespace
{

struct BoxArguments
{
	EntityId Entity;
};
void Describe(StructBuilder<BoxArguments>& type)
{
	type.Name("BounceBoxArguments");
	type.Field("Entity", &BoxArguments::Entity, {.IsRequired = true});
}

struct BakeArguments
{
	std::vector<EntityId> Entities;
	std::string Path;
	bool Waits = false;
};
void Describe(StructBuilder<BakeArguments>& type)
{
	type.Name("BakeLightArguments");
	type.Field("Entities", &BakeArguments::Entities,
		{.Note = "Each with a GlobalIllumination. Empty: all that there are in the scene"});
	type.Field("Path", &BakeArguments::Path,
		{.Note = "Only for a single one: a file of the project that ends in .bakedlight. Empty: the one that it shows "
				 "already, or a new one beside the scene"});
	type.Field("Waits", &BakeArguments::Waits,
		{.Note =
				"True: answers when all is done, and the editor's window stands still until then. Otherwise it goes on "
				"in the background, and GlobalIllumination.Read tells how far it is"});
}

struct StopArguments
{
	std::vector<EntityId> Entities;
};
void Describe(StructBuilder<StopArguments>& type)
{
	type.Name("StopBakingArguments");
	type.Field("Entities", &StopArguments::Entities, {.Note = "Only these. Empty: all that are being baked"});
}

// ---------------------------------------------------------------------------------------------------------------------

Result<const GlobalIllumination*> BoxOf(const World& world, Entity entity)
{
	if (const GlobalIllumination* box = world.TryGet<GlobalIllumination>(entity))
		return box;
	return Error{std::format("\"{}\" has no GlobalIllumination", world.NameOf(entity))};
}

Result<Json> ReadBox(Session& session, const BoxArguments& arguments)
{
	const World& world = session.Shown();
	const Entity entity = world.Find(arguments.Entity);
	if (entity == Entity::None)
		return Error{std::format("there is no entity with the id {}", arguments.Entity.ToText())};
	const Result<const GlobalIllumination*> found = BoxOf(world, entity);
	if (!found)
		return found.GetError();
	const GlobalIllumination& box = **found;
	const mat4 place = WorldMatrix(world, entity);
	const auto describe = [&](const ProbeGrid& grid)
	{
		const Bounds around = grid.Box();
		return Json::MakeObject(
			{{"Probes", grid.Probes()}, {"Count", Json::MakeArray({grid.Count.x, grid.Count.y, grid.Count.z})},
				{"Spacing", ToJson(grid.Spacing)}, {"Min", ToJson(around.Min)}, {"Max", ToJson(around.Max)}});
	};
	Json out = Json::MakeObject({{"Live", describe(MakeProbeGrid(place, box.Size, box.Spacing, s_MostProbesInBox))},
		{"Baked", Json()}, {"Problem", Json()}});
	if (box.Baked)
	{
		const Result<std::shared_ptr<const BakedLight>> light = session.Assets().Load<BakedLight>(box.Baked);
		if (light)
			out.Set("Baked", describe(PlaceProbeGrid(place, (*light)->Count, (*light)->Spacing)));
		else
			out.Set("Problem", light.GetError().Describe());
	}
	const std::optional<float> share = session.Baking().ShareOf(arguments.Entity);
	out.Set("Baking", share ? Json(*share) : Json());
	return out;
}

// Adds what of a ground lies between the four sides of a box, square by square, whatever is above and below.
void AddGroundIn(
	const Bounds& sides, const Ground& ground, const mat4& boxFromCells, int level, ivec2 square, Bounds& all)
{
	const HeightSpan span = ground.SpanOf(level, square);
	if (span.Lowest > span.Highest)
		return; // Beside the ground.
	const auto isBeside = [&](const Bounds& one)
	{
		return one.Max.x <= sides.Min.x || one.Min.x >= sides.Max.x || one.Max.z <= sides.Min.z ||
			   one.Min.z >= sides.Max.z;
	};
	const int across = HeightBlock::FinestSpan << level;
	const ivec2 first = square * across, last = glm::min(first + across, ground.Cells());
	const Bounds here =
		Transformed(Bounds{{first.x, span.Lowest, first.y}, {last.x, span.Highest, last.y}}, boxFromCells);
	if (isBeside(here))
		return;
	if (here.Min.x >= sides.Min.x && here.Max.x <= sides.Max.x && here.Min.z >= sides.Min.z &&
		here.Max.z <= sides.Max.z)
	{
		all.Add(here);
		return;
	}
	if (level > 0)
	{
		for (const ivec2 part : {ivec2(0, 0), ivec2(1, 0), ivec2(0, 1), ivec2(1, 1)})
			AddGroundIn(sides, ground, boxFromCells, level - 1, square * 2 + part, all);
		return;
	}
	for (int z = first.y; z < last.y; z++)
		for (int x = first.x; x < last.x; x++)
		{
			Bounds cell;
			for (const ivec2 corner : {ivec2(x, z), ivec2(x + 1, z), ivec2(x, z + 1), ivec2(x + 1, z + 1)})
				cell.Add(vec3(boxFromCells * vec4(corner.x, ground.CornerAt(corner), corner.y, 1)));
			if (!isBeside(cell))
				all.Add(cell);
		}
}

// The ground of all terrains between the sides of a box, in a space of its own.
Bounds GroundBetween(const Bounds& sides, const RenderScene& scene, AssetView& assets, const mat4& toBox)
{
	Bounds all;
	for (const RenderTerrain& one : scene.Terrains)
	{
		const std::optional<PlacedGround> placed = PlaceGround(*one.Component, assets, one.WorldFromLocal);
		if (!placed)
			continue;
		Bounds ground;
		AddGroundIn(sides, *placed->Cells, toBox * placed->WorldFromCells, Ground::Levels - 1, ivec2(0), ground);
		if (ground.IsEmpty() || ground.Min.y > sides.Max.y) // An island in the sky lights nothing down here.
			continue;
		// The cells at its sides reach a little beyond them.
		all.Add(Bounds{{std::max(ground.Min.x, sides.Min.x), ground.Min.y, std::max(ground.Min.z, sides.Min.z)},
			{std::min(ground.Max.x, sides.Max.x), ground.Max.y, std::min(ground.Max.z, sides.Max.z)}});
	}
	return all;
}

// The box around all that light can bounce off, along the entity's own axes.
Result<Json> FitBox(Session& session, EditContext& edit, const BoxArguments& arguments)
{
	const Result<Entity> entity = edit.Find(arguments.Entity);
	if (!entity)
		return entity.GetError();
	const Result<const GlobalIllumination*> found = BoxOf(edit.Scene(), *entity);
	if (!found)
		return found.GetError();
	const World& world = edit.Scene();
	const Placement now = FromMatrix(WorldMatrix(world, *entity));
	// One that is there for its box alone goes to the middle. Whatever else there is to it, or below it, would go
	// along, so then the box grows until it reaches everything from where it is.
	const std::vector<std::string> components = world.ComponentsOf(*entity);
	const bool canMove = world.Has<Transform>(*entity) && world.ChildrenOf(*entity).empty() &&
						 std::ranges::all_of(components, [](const std::string& name)
							 { return name == "Transform" || name == "GlobalIllumination"; });
	const RenderScene scene = GatherScene(world, session.Animations());
	const mat4 toBox = glm::mat4_cast(glm::conjugate(now.Rotation));
	// What lies under a thing lies there in the world, also for a box that is tilted: of its turn only that around the
	// vertical counts for the ground.
	const bool isTilted = now.Rotation.x != 0 || now.Rotation.z != 0;
	const quat ahead(now.Rotation.w, 0, now.Rotation.y, 0);
	const mat4 upright = !isTilted                        ? toBox
						 : glm::dot(ahead, ahead) > 1e-6f ? glm::mat4_cast(glm::conjugate(glm::normalize(ahead)))
														  : mat4(1.0f);
	const mat4 boxFromUpright = isTilted ? toBox * glm::transpose(upright) : mat4(1.0f);
	const float least = 2 * (*found)->Spacing;
	// Of terrain a box takes what lies under the things in it, and beside each of them as far as that is high, because
	// so far it lights the ground. All of it may be kilometres wide, and is meant only where there is nothing else.
	Bounds things, sides;
	for (const RenderThing& thing : scene.Things)
		if (const Bounds one = session.Shapes().BoundsOf(scene, thing, upright); !one.IsEmpty())
		{
			const float beside = std::max(least, one.Max.y - one.Min.y);
			sides.Add(Bounds{one.Min - beside, one.Max + beside});
			things.Add(isTilted ? session.Shapes().BoundsOf(scene, thing, toBox) : one);
		}
	if (things.IsEmpty())
		sides = {vec3(-std::numeric_limits<float>::infinity()), vec3(std::numeric_limits<float>::infinity())};
	Bounds ground = GroundBetween(sides, scene, session.Assets(), upright);
	Bounds bounds = things;
	bounds.Add(Transformed(ground, boxFromUpright));
	if (bounds.IsEmpty() && !scene.Terrains.empty())
		return Error{
			std::format("\"{}\" has no ground that can be read, or is scaled to nothing: look at its Ground and "
						"at its Scale",
				world.NameOf(scene.Terrains[0].Source))};
	if (bounds.IsEmpty())
		return Error{
			"nothing in the scene has a mesh or is a terrain, so there is nothing that light could bounce off"};
	if (const vec3 whole = bounds.Max - bounds.Min; !std::isfinite(whole.x + whole.y + whole.z))
		return Error{"something in the scene is too far away or too large for a box around everything"};
	// Where a box ends on open ground its light has to pass into that outside, or one would see the edge. But only
	// beside the things: what is outside shines through walls.
	float fade = 0;
	if (!things.IsEmpty() && !ground.IsEmpty())
	{
		for (const float room : {things.Min.x - bounds.Min.x, things.Min.z - bounds.Min.z, bounds.Max.x - things.Max.x,
				 bounds.Max.z - things.Max.z})
			if (room >= least * 0.99f && (fade == 0 || room < fade)) // Less where the ground itself ends.
				fade = room;
		bounds.Add(Bounds{things.Min - vec3(fade, 0, fade), things.Max + vec3(fade, 0, fade)});
	}
	if (!ground.IsEmpty())
	{
		// Room over the hilltops, as over a lone floor below. In a large box probes stand farther apart than asked for.
		const ProbeGrid grid = MakeProbeGrid(mat4(1.0f), bounds.Max - bounds.Min, (*found)->Spacing, s_MostProbesInBox);
		ground.Max.y += 2 * std::max(grid.Spacing.y, (*found)->Spacing);
		bounds.Add(Transformed(ground, boxFromUpright));
	}
	// A lone floor is lit from above, so there has to be some room over it.
	vec3 low = bounds.Min, high = bounds.Max;
	if (canMove)
		for (int axis = 0; axis < 3; axis++)
		{
			const float missing = std::max(least - (high[axis] - low[axis]), 0.0f);
			low[axis] -= axis == 1 ? 0 : missing / 2;
			high[axis] += axis == 1 ? missing : missing / 2;
		}
	else
	{
		const vec3 here = glm::conjugate(now.Rotation) * now.Position;
		const vec3 reach = glm::max(glm::max(glm::abs(low - here), glm::abs(high - here)), vec3(least / 2));
		low = here - reach;
		high = here + reach;
	}
	const vec3 scale = glm::max(glm::abs(now.Scale), vec3(1e-6f));
	fade = std::floor(fade * 100 + 0.01f) / 100;
	vec3 size = (high - low) / scale;
	for (int axis = 0; axis < 3; axis++)
		size[axis] = std::ceil(size[axis] * 100 - 0.01f) / 100; // Easier to read, and nothing is left out.
	const vec3 middle = now.Rotation * ((low + high) * 0.5f);
	const Entity parent = world.ParentOf(*entity);
	const mat4 fromWorld = parent == Entity::None ? mat4(1.0f) : glm::inverse(WorldMatrix(world, parent));
	const vec3 position = vec3(fromWorld * vec4(middle, 1));
	if (canMove)
		if (const Result<void> set =
				edit.SetFields(*entity, "Transform", Json::MakeObject({{"Position", ToJson(position)}}));
			!set)
			return set.GetError();
	if (const Result<void> set =
			edit.SetFields(*entity, "GlobalIllumination", Json::MakeObject({{"Size", ToJson(size)}, {"Fade", fade}}));
		!set)
		return set.GetError();
	return Json::MakeObject({{"HasMoved", canMove}, {"Size", ToJson(size)}, {"Fade", fade}});
}

Result<Json> Bake(Session& session, const BakeArguments& arguments)
{
	for (const Result<void>& good :
		{session.CheckNotPlaying("baking light"), session.CheckNoGroupIsOpen("baking light")})
		if (!good)
			return good.GetError();
	std::vector<EntityId> boxes = arguments.Entities;
	const World& world = session.Scene();
	if (boxes.empty())
		for (const World::OutlineEntry& entry : world.Outline())
			if (world.Has<GlobalIllumination>(entry.At))
				boxes.push_back(world.IdOf(entry.At));
	if (boxes.empty())
		return Error{"nothing in the scene has a GlobalIllumination"};
	if (boxes.size() > 1 && !arguments.Path.empty())
		return Error{std::format("Path names one file, and there are {} to bake", boxes.size())};
	const Result<std::vector<std::string>> begun = session.Baking().Begin(boxes, arguments.Path);
	if (!begun)
		return begun.GetError();
	Json files = Json::MakeArray();
	for (size_t i = 0; i < boxes.size(); i++)
		files.Append(Json::MakeObject({{"Entity", boxes[i].ToText()}, {"Path", (*begun)[i]}}));
	if (arguments.Waits)
		if (const Result<void> done = session.Baking().Finish(); !done)
			return done.GetError();
	return Json::MakeObject({{"Files", std::move(files)}, {"IsDone", !session.Baking().IsRunning()}});
}

} // namespace

void AddGlobalIlluminationCommands(CommandRegistry& commands, Session& session)
{
	commands.AddQuery<BoxArguments>(
		{"GlobalIllumination.Read", "Read light that bounces",
			"Where the box of a GlobalIllumination lies in the world and how many probes measure light in it: Live as "
			"it is set, and Baked as it was baked, or null. Problem says why the file of baked light cannot be shown. "
			"Baking is how much is done of what is being baked, 0 to 1, else null."},
		[&](const BoxArguments& arguments) { return ReadBox(session, arguments); });
	commands.AddEdit<BoxArguments>(
		{"GlobalIllumination.Fit", "Fit light to the scene",
			"Gives the box of a GlobalIllumination the Size at which everything in the scene that has a mesh is in it. "
			"Of terrain it takes what lies below that, however far, or close above it, and beside each thing as far "
			"as that is high; there its Fade is as wide, else 0. Where nothing has a mesh it takes all of the "
			"terrain. "
			"An entity that is there for its box alone is moved into the middle; one with other components or with "
			"children stays where it is, and its box grows to both sides alike, whatever hills are on the one where "
			"nothing stands."},
		[&](EditContext& edit, const BoxArguments& arguments) { return FitBox(session, edit, arguments); });
	commands.AddAction<BakeArguments>(
		{"GlobalIllumination.Bake", "Bake light",
			"Computes the light that bounces in the box of a GlobalIllumination, as the scene is now, and writes it to "
			"a file that its Baked shows then. Graphics cards that cannot trace rays need it, and with the Mode Baked "
			"the others use it as well. Only a card that traces rays can bake. What shows the file is a step of the "
			"history, the file itself is not. A copy of a box gets a file of its own."},
		[&](const BakeArguments& arguments) { return Bake(session, arguments); });
	commands.AddAction<StopArguments>(
		{"GlobalIllumination.StopBaking", "Stop baking light", "What is written already stays."},
		[&](const StopArguments& arguments) -> Result<Json>
		{
			if (arguments.Entities.empty())
				session.Baking().Cancel();
			for (const EntityId box : arguments.Entities)
				session.Baking().Cancel(box);
			return Json::MakeObject();
		});
}

} // namespace Engine::Editor
