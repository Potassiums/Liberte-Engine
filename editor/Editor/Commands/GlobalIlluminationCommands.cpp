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

// Between which heights the ground lies in a rectangle of it, in cells.
HeightSpan SpanIn(const Ground& ground, vec2 first, vec2 last)
{
	const ivec2 low(glm::floor(first)), high(glm::ceil(last));
	HeightSpan span;
	constexpr int most = 256; // Beyond that whole squares will do.
	if (high.x - low.x <= most && high.y - low.y <= most)
	{
		for (int z = low.y; z <= high.y; z++)
			for (int x = low.x; x <= high.x; x++)
				span.Add(ground.CornerAt({x, z}));
		return span;
	}
	int level = 0;
	while ((high.x - low.x) / (HeightBlock::FinestSpan << level) > 64 ||
		   (high.y - low.y) / (HeightBlock::FinestSpan << level) > 64)
		level++;
	const int side = HeightBlock::FinestSpan << level;
	for (int z = low.y / side; z * side < high.y; z++)
		for (int x = low.x / side; x * side < high.x; x++)
			span.Add(ground.SpanOf(level, {x, z}));
	return span;
}

// Of terrain a box takes what lies under the things in it, and beside them as far as they are high, because so far they
// light the ground. All of it may be kilometres wide, and is meant only where there is nothing else.
// `bounds` is around the things, in a space of its own in which up is up. Returns what there is of ground.
Bounds AddGround(Bounds& bounds, const RenderScene& scene, AssetView& assets, const mat4& toBox, float spacing)
{
	Bounds around = bounds;
	const float beside = std::max(2 * spacing, bounds.Max.y - bounds.Min.y);
	around.Min -= vec3(beside, 0, beside);
	around.Max += vec3(beside, 0, beside);
	Bounds all;
	for (const RenderTerrain& one : scene.Terrains)
	{
		const std::optional<PlacedGround> placed = PlaceGround(*one.Component, assets, one.WorldFromLocal);
		if (!placed)
			continue;
		const mat4 toCells = placed->CellsFromWorld * glm::transpose(toBox); // It only turns, so this is its inverse.
		vec2 first(0), last(placed->Cells->Cells());
		if (!bounds.IsEmpty())
		{
			const Bounds here = Transformed(around, toCells);
			first = glm::max(first, vec2(here.Min.x, here.Min.z));
			last = glm::min(last, vec2(here.Max.x, here.Max.z));
			if (!(first.x < last.x && first.y < last.y))
				continue;
		}
		const HeightSpan span = SpanIn(*placed->Cells, first, last);
		all.Add(Transformed(
			Bounds{{first.x, span.Lowest, first.y}, {last.x, span.Highest, last.y}}, toBox * placed->WorldFromCells));
	}
	// Where terrains are turned there would be more of them than was asked for.
	if (!bounds.IsEmpty() && !all.IsEmpty())
	{
		all.Min = glm::max(all.Min, vec3(around.Min.x, all.Min.y, around.Min.z));
		all.Max = glm::min(all.Max, vec3(around.Max.x, all.Max.y, around.Max.z));
	}
	bounds.Add(all);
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
	Bounds bounds;
	for (const RenderThing& thing : scene.Things)
		bounds.Add(session.Shapes().BoundsOf(scene, thing, toBox));
	const Bounds ground = AddGround(bounds, scene, session.Assets(), toBox, (*found)->Spacing);
	if (bounds.IsEmpty())
		return Error{
			"nothing in the scene has a mesh or is a terrain, so there is nothing that light could bounce off"};
	if (!ground.IsEmpty())
	{
		// Room over the hilltops, as over a lone floor below. In a large box probes stand farther apart than asked for.
		const ProbeGrid grid = MakeProbeGrid(mat4(1.0f), bounds.Max - bounds.Min, (*found)->Spacing, s_MostProbesInBox);
		bounds.Max.y = std::max(bounds.Max.y, ground.Max.y + 2 * std::max(grid.Spacing.y, (*found)->Spacing));
	}
	// A lone floor is lit from above, so there has to be some room over it.
	const float least = 2 * (*found)->Spacing;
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
			edit.SetFields(*entity, "GlobalIllumination", Json::MakeObject({{"Size", ToJson(size)}}));
		!set)
		return set.GetError();
	return Json::MakeObject({{"HasMoved", canMove}, {"Size", ToJson(size)}});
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
			"Of terrain it takes what lies below and right beside that, or all of it where nothing has a mesh. "
			"An entity that is there for its box alone is moved into the middle; one with other components or with "
			"children stays where it is."},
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
