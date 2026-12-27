// Entities: what they are called, where they are, what they have, and which there are.
#include "Engine/Core/Text.h"
#include "Engine/Script/ScriptBind.h"
#include "Engine/Script/ScriptEvents.h"
#include "Engine/World/Transform.h"

#include <algorithm>
#include <format>

namespace Engine
{

namespace
{

std::optional<Entity> Some(Entity entity)
{
	return entity == Entity::None ? std::nullopt : std::optional(entity);
}

Transform& TransformOf(World& world, Entity entity)
{
	Transform* transform = world.TryGet<Transform>(entity);
	return transform ? *transform : world.Add<Transform>(entity);
}

quat WorldRotation(const World& world, Entity entity)
{
	return entity == Entity::None ? quat(1, 0, 0, 0) : FromMatrix(WorldMatrix(world, entity)).Rotation;
}

void PlaceInWorld(World& world, Entity entity, const vec3& position)
{
	const Entity parent = world.ParentOf(entity);
	TransformOf(world, entity).Position =
		parent == Entity::None ? position : vec3(glm::inverse(WorldMatrix(world, parent)) * vec4(position, 1));
}

void TurnInWorld(World& world, Entity entity, const quat& rotation)
{
	TransformOf(world, entity).Rotation =
		glm::normalize(glm::conjugate(WorldRotation(world, world.ParentOf(entity))) * rotation);
}

const ComponentType& TypeNamed(const World& world, const std::string& name)
{
	const ComponentType* type = world.Registry().Find(name);
	if (!type)
		FailScript(world.Registry().DescribeUnknown(name));
	return *type;
}

// `values`: a place on the stack, or 0 for what it has by itself.
void AddComponent(ScriptCall& call, Entity entity, const std::string& name, int values)
{
	World& world = call.Game().Content();
	const ComponentType& type = TypeNamed(world, name);
	if (world.TryGet(entity, type))
		FailScript(std::format("\"{0}\" already has the component {1}: entity.{1}", world.NameOf(entity), name));
	AnyValue value(type.Description);
	if (values)
	{
		if (lua_type(call.L, values) != LUA_TTABLE)
			FailScript(std::format("the values of {} have to be a table, not {}", name, DescribeAt(call.L, values)));
		const Json json = ToJson(call.L, values, &type.Description, nullptr, {name});
		if (const Result<void> good = FromJson(type.Description, value.Data(), json, name); !good)
			FailScript(good.GetError().Message);
	}
	type.Description.MoveAssign(world.Add(entity, type), value.Data());
}

template <class Run>
void EachBelow(const World& world, Entity from, Run&& run) // Not that one itself.
{
	for (const Entity entity : world.InOrder(from))
		if (entity != from && !run(entity))
			return;
}

std::optional<Entity> FindBelow(ScriptCall& call, Entity from, const std::string& name)
{
	const ScriptGame& game = call.Game();
	std::optional<Entity> found;
	EachBelow(game.Content(), from,
		[&](Entity entity)
		{
			if (game.Content().NameOf(entity) == name && !game.IsGoing(entity))
				found = entity;
			return !found;
		});
	return found;
}

} // namespace

void AddWorldApi(ApiBuilder& api)
{
	api.Object("Entity",
		"An object in the scene. Its components are available by name: entity.RigidBody is nil if it has "
		"none, and its fields are read and set like entity.RigidBody.Mass. Two references to the same "
		"entity are ==, and an entity can be the key of a table");
	api.Field(
		"Name", "The name shown in the Outliner.",
		[](ScriptCall& call, LivingEntity self) { return call.Game().Content().NameOf(self.At); },
		[](ScriptCall& call, LivingEntity self, const std::string& name)
		{ call.Game().Content().SetName(self.At, name); });
	api.Field("Id", "A unique id of 16 digits that never changes.",
		[](ScriptCall& call, LivingEntity self) { return call.Game().Content().IdOf(self.At).ToText(); });
	api.Field(
		"Parent",
		"The entity that it moves with, or nil. When it is changed, the entity keeps the values of its Transform.",
		[](ScriptCall& call, LivingEntity self) { return Some(call.Game().Content().ParentOf(self.At)); },
		[](ScriptCall& call, LivingEntity self, std::optional<LivingEntity> parent)
		{
			World& world = call.Game().Content();
			if (parent && world.IsInside(parent->At, self.At))
				FailScript("an entity cannot be its own child");
			world.SetParent(self.At, parent ? parent->At : Entity::None);
		});
	api.Field("Children", "A list of its direct children.",
		[](ScriptCall& call, LivingEntity self) { return call.Game().Content().ChildrenOf(self.At); });
	api.Field(
		"WorldPosition", "Its position in the world. entity.Transform.Position is the position relative to its parent.",
		[](ScriptCall& call, LivingEntity self) { return vec3(WorldMatrix(call.Game().Content(), self.At)[3]); },
		[](ScriptCall& call, LivingEntity self, const vec3& position)
		{ PlaceInWorld(call.Game().Content(), self.At, position); });
	api.Field(
		"WorldRotation", "Its rotation in the world.",
		[](ScriptCall& call, LivingEntity self) { return WorldRotation(call.Game().Content(), self.At); },
		[](ScriptCall& call, LivingEntity self, const quat& rotation)
		{ TurnInWorld(call.Game().Content(), self.At, rotation); });
	api.Field("Forward", "Its forward direction in the world: -z.", [](ScriptCall& call, LivingEntity self)
		{ return WorldRotation(call.Game().Content(), self.At) * vec3(0, 0, -1); });
	api.Field("Right", "Its right direction in the world: +x.", [](ScriptCall& call, LivingEntity self)
		{ return WorldRotation(call.Game().Content(), self.At) * vec3(1, 0, 0); });
	api.Field("Up", "Its up direction in the world: +y.", [](ScriptCall& call, LivingEntity self)
		{ return WorldRotation(call.Game().Content(), self.At) * vec3(0, 1, 0); });
	api.Function("IsAlive", {}, "Whether it still exists. Nothing else can be used on a destroyed entity.",
		[](ScriptCall& call, Entity self)
		{ return call.Game().Content().IsAlive(self) && !call.Game().IsGoing(self); });
	api.Function("Has", {"component"}, "Whether it has this component.",
		[](ScriptCall& call, LivingEntity self, const std::string& component)
		{
			const World& world = call.Game().Content();
			return world.TryGet(self.At, TypeNamed(world, component)) != nullptr;
		});
	api.Function("Add", {"component", "values"},
		   "Adds a component: entity:Add(\"RigidBody\", { Mass = 5 }). Fields that are not given have their default "
		   "value.",
		   [](ScriptCall& call, LivingEntity self, const std::string& component, std::optional<LuaTable> values)
		   {
			   AddComponent(call, self.At, component, values ? values->Index : 0);
			   call.Game().Begin(self.At);
			   call.Game().PushPart(call.L, self.At, TypeNamed(call.Game().Content(), component));
			   return Results{1};
		   })
		.Returns = "Component";
	api.Function("Remove", {"component"}, "Removes a component. Returns false if it had none.",
		[](ScriptCall& call, LivingEntity self, const std::string& component)
		{
			World& world = call.Game().Content();
			const ComponentType& type = TypeNamed(world, component);
			if (!world.TryGet(self.At, type))
				return false;
			world.Remove(self.At, type);
			return true;
		});
	api.Function("Destroy", {},
		"Removes it from the game with all its children, after all scripts have been updated. Until then it still "
		"exists, but IsAlive returns false.",
		[](ScriptCall& call, LivingEntity self) { call.Game().Destroy(self.At); });
	api.Function("Copy", {"parent"},
		"Duplicates it with all its children and scripts, with the same parent or another one.",
		[](ScriptCall& call, LivingEntity self, std::optional<LivingEntity> parent)
		{
			ScriptGame& game = call.Game();
			if (parent && game.Content().IsInside(parent->At, self.At))
				FailScript("a copy cannot be a child of its original");
			return game.Copy(self.At, parent ? parent->At : game.Content().ParentOf(self.At));
		});
	api.Function("Find", {"name"}, "Returns the first entity with this name anywhere below it, or nil.",
		[](ScriptCall& call, LivingEntity self, const std::string& name) { return FindBelow(call, self.At, name); });
	api.Function("IsInside", {"other"}, "Whether it is anywhere below the other one, or the same.",
		[](ScriptCall& call, LivingEntity self, LivingEntity other)
		{ return call.Game().Content().IsInside(self.At, other.At); });
	api.Function("LookAt", {"place"}, "Rotates it to face a position in the world.",
		[](ScriptCall& call, LivingEntity self, const vec3& place)
		{
			World& world = call.Game().Content();
			const vec3 direction = place - vec3(WorldMatrix(world, self.At)[3]);
			if (glm::length(direction) > 1e-6f)
				TurnInWorld(world, self.At, LookRotation(direction));
		});
	api.Function("ToWorld", {"place"}, "Converts a position relative to this entity to a position in the world.",
		[](ScriptCall& call, LivingEntity self, const vec3& place)
		{ return vec3(WorldMatrix(call.Game().Content(), self.At) * vec4(place, 1)); });
	api.Function("ToLocal", {"place"}, "Converts a position in the world to a position relative to this entity.",
		[](ScriptCall& call, LivingEntity self, const vec3& place)
		{ return vec3(glm::inverse(WorldMatrix(call.Game().Content(), self.At)) * vec4(place, 1)); });
	api.Function("Touches", {}, "Everything that touches it now, as of the last physics step.",
		[](ScriptCall& call, LivingEntity self)
		{
			std::vector<ScriptTouch> touches;
			call.Game().Physics().EachTouch(self.At,
				[&](const Touch& touch)
				{
					if (touch.Phase != TouchPhase::Ends)
						touches.push_back(Tellable(call.Game().Content(), touch));
				});
			return touches;
		});
	api.Function("Script", {"name"},
		   "Returns the self of its script with this name, or nil: door:Script(\"Door\"):Open(). Without a name, the "
		   "first one.",
		   [](ScriptCall& call, LivingEntity self, const std::optional<std::string>& name)
		   {
			   call.Game().PushScript(call.L, self.At, name.value_or(""));
			   return Results{1};
		   })
		.Returns = "Script?";
	api.Function("AddScript", {"script", "values"},
		   "Attaches a script and calls its Create at once: enemy:AddScript(\"Scripts/Enemy.lua\", { Speed = 3 }).",
		   [](ScriptCall& call, LivingEntity self, AssetOf<Script> script, std::optional<LuaTable> values)
		   {
			   call.Game().AddScript(call.L, self.At, script.Id, values ? values->Index : 0);
			   return Results{1};
		   })
		.Returns = "Script?";
	api.Function("RemoveScript", {"name"}, "Removes a script, at the end of the current FixedUpdate or Update phase.",
		[](ScriptCall& call, LivingEntity self, const std::string& name) { call.Game().RemoveScript(self.At, name); });

	api.Table("World", "The scene that is being played");
	api.Function("Create", {"name", "components", "parent"},
		"Creates an entity: World.Create(\"Ball\", { Transform = { Position = Vec3(0, 5, 0) }, RigidBody = {} }). It "
		"always has a Transform. Its scripts start at once.",
		[](ScriptCall& call, const std::string& name, std::optional<LuaTable> components,
			std::optional<LivingEntity> parent)
		{
			ScriptGame& game = call.Game();
			game.ExpectRoom(1);
			lua_State* L = call.L;
			std::vector<std::string> names;
			if (components)
			{
				lua_pushnil(L);
				while (lua_next(L, components->Index))
				{
					if (lua_type(L, -2) != LUA_TSTRING)
						FailScript("components are given by name: { RigidBody = { Mass = 2 } }");
					names.emplace_back(lua_tostring(L, -2));
					lua_pop(L, 1);
				}
			}
			std::ranges::sort(names);
			const Entity made =
				game.Content().Create(name, parent ? parent->At : Entity::None, World::AtEnd, game.NewId());
			try
			{
				for (const std::string& each : names)
				{
					lua_getfield(L, components->Index, each.c_str());
					AddComponent(call, made, each, lua_gettop(L));
					lua_pop(L, 1);
				}
			}
			catch (const ScriptFailure&)
			{
				game.Content().Destroy(made); // All or nothing.
				throw;
			}
			TransformOf(game.Content(), made);
			game.Begin(made);
			return made;
		});
	api.Function("Spawn", {"prefab", "position", "rotation", "parent"},
		"Creates an instance of a prefab: World.Spawn(\"Prefabs/Shot.prefab\", self.Entity.WorldPosition). The "
		"position is in the world; without it the instance is at the position of its parent. Its scripts start at "
		"once.",
		[](ScriptCall& call, AssetOf<Prefab> prefab, std::optional<vec3> position, std::optional<quat> rotation,
			std::optional<LivingEntity> parent)
		{
			World& world = call.Game().Content();
			return call.Game().Spawn(prefab.Id, parent ? parent->At : Entity::None,
				[&](Entity made)
				{
					Transform& local = TransformOf(world, made);
					local.Position = vec3(0);
					local.Rotation = quat(1, 0, 0, 0);
					if (position)
						PlaceInWorld(world, made, *position);
					if (rotation)
						TurnInWorld(world, made, *rotation);
				});
		});
	api.Function("Find", {"name"}, "Returns the first entity with this name in the order of the Outliner, or nil.",
		[](ScriptCall& call, const std::string& name) { return FindBelow(call, Entity::None, name); });
	api.Function("FindAll", {"name"},
		"Returns all entities with this name, in which * stands for any text: World.FindAll(\"Coin*\").",
		[](ScriptCall& call, const std::string& name)
		{
			const ScriptGame& game = call.Game();
			std::vector<Entity> found;
			EachBelow(game.Content(), Entity::None,
				[&](Entity entity)
				{
					if (MatchesPattern(game.Content().NameOf(entity), name) && !game.IsGoing(entity))
						found.push_back(entity);
					return true;
				});
			return found;
		});
	api.Function("With", {"component"}, "Returns all entities that have this component, in the order of the Outliner.",
		[](ScriptCall& call, const std::string& component)
		{
			const ScriptGame& game = call.Game();
			const ComponentType& type = TypeNamed(game.Content(), component);
			std::vector<Entity> found;
			for (const World::OutlineEntry& entry : game.Content().Outline())
				if (game.Content().TryGet(entry.At, type) && !game.IsGoing(entry.At))
					found.push_back(entry.At);
			return found;
		});
	api.Function("Roots", {}, "Returns all entities without a parent.",
		[](ScriptCall& call) { return call.Game().Content().ChildrenOf(Entity::None); });
	api.Function("Load", {"path"},
		"Loads another scene after all scripts have been updated: World.Load(\"Scenes/Level2.scene\"). Use the table "
		"Shared for data that has to be kept.",
		[](ScriptCall& call, const std::string& path)
		{
			if (path.empty())
				FailScript("the path of a scene is required: \"Scenes/Level2.scene\"");
			call.Game().LoadScene(path);
		});
	api.Function("Reload", {}, "Restarts this scene.", [](ScriptCall& call) { call.Game().LoadScene({}); });
	api.Function("Scene", {}, "The path of this scene.", [](ScriptCall& call) { return call.Game().Scene(); });
}

} // namespace Engine
