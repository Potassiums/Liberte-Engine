// What components have beside the fields that their descriptions name: what they are told, and how they stand while the
// game is played.
#include "Engine/Animation/Animation.h"
#include "Engine/Animation/AnimationGraph.h"
#include "Engine/Animation/Animator.h"
#include "Engine/Animation/SpriteAnimator.h"
#include "Engine/Assets/Texture.h"
#include "Engine/Core/Text.h"
#include "Engine/Particles/ParticleEffect.h"
#include "Engine/Particles/ParticleSource.h"
#include "Engine/Render/SpriteComponents.h"
#include "Engine/Render/SpriteShape.h"
#include "Engine/Script/ScriptBind.h"
#include "Engine/World/Transform.h"

#include <algorithm>
#include <array>
#include <format>
#include <span>

namespace Engine
{

namespace
{

ScriptGame::Place ListAt(ScriptCall& call, const LuaPart& part)
{
	const ScriptGame::Place place = call.Game().Locate(part);
	if (place.ValueType->Kind != TypeKind::List)
		FailScript("works only with a list");
	return place;
}

void ReadElement(ScriptCall& call, const ScriptGame::Place& list, void* at, LuaAnything value)
{
	ReadValue(call.L, value.Index, *list.ValueType->Element, at, list.Limits, {"value"});
}

ivec2 CellOf(int x, int y)
{
	if (std::max(std::abs(int64_t(x)), std::abs(int64_t(y))) >= Tile::FarthestCell)
		FailScript(
			std::format("{}, {} is too far away: a tile map extends {} cells to each side", x, y, Tile::FarthestCell));
	return {x, y};
}

std::shared_ptr<const AnimationGraph> GraphOf(ScriptCall& call, const Animator& animator)
{
	Result<std::shared_ptr<const AnimationGraph>> graph = call.Game().Assets().Load<AnimationGraph>(animator.Graph);
	if (!graph)
		FailScript("it has no Animation Graph that can be read");
	return graph.Take();
}

// Whether the graph wants three numbers, a rotation or one number can only be said where the graph is known. `given`:
// Vec3, Quat, or Number for all that is one.
void CheckKind(ScriptCall& call, const Animator& animator, const std::string& name, ParameterKind given)
{
	const auto graph = animator.Graph ? call.Game().Assets().Load<AnimationGraph>(animator.Graph)
									  : Result<std::shared_ptr<const AnimationGraph>>(nullptr);
	const GraphParameter* parameter = graph && *graph ? (*graph)->FindParameter(name) : nullptr;
	if (!parameter)
		return;
	const bool isVec3 = parameter->Kind == ParameterKind::Vec3, isQuat = parameter->Kind == ParameterKind::Quat;
	if (isVec3 && given != ParameterKind::Vec3)
		FailScript(std::format("{} is a Vec3 in its Animation Graph, as in Vec3(0, 1.6, 2)", parameter->Name));
	if (isQuat && given != ParameterKind::Quat)
		FailScript(std::format(
			"{} is a Quat in its Animation Graph: a Rotation, as in Rotation.Degrees(0, 90, 0)", parameter->Name));
	if (!isVec3 && !isQuat && given != ParameterKind::Number)
		FailScript(std::format("{} is not a {} in its Animation Graph, but a number or a switch", parameter->Name,
			given == ParameterKind::Vec3 ? "Vec3" : "Quat"));
}

template <class T>
T ReadOfKind(ScriptCall& call, LuaAnything value, const std::string& parameter, std::string_view kind)
{
	if (!Detail::LuaType<T>::Is(call.L, value.Index))
		FailScript(std::format("{} is {}, not {}", parameter, kind, DescribeAt(call.L, value.Index)));
	return Detail::LuaType<T>::Get(call.L, value.Index, {"value"});
}

vec4 ReadParticleValue(ScriptCall& call, const ParticleSource& source, const std::string& name, LuaAnything value)
{
	const auto effect = source.Effect ? call.Game().Assets().Load<ParticleEffect>(source.Effect)
									  : Result<std::shared_ptr<const ParticleEffect>>(nullptr);
	if (!effect || !*effect)
		FailScript("it has no Effect that can be read");
	const ParticleParameter* parameter = (*effect)->FindParameter(name);
	if (!parameter)
	{
		std::vector<std::string> known;
		for (const ParticleParameter& each : (*effect)->Parameters)
			known.push_back(each.Name);
		FailScript(std::format("its effect has no parameter \"{}\".{}{}", name, Suggest(name, known),
			known.empty() ? "" : " The parameters are " + JoinWords(known)));
	}
	switch (parameter->Kind)
	{
	case ParticleParameterKind::Vector:
		return vec4(ReadOfKind<vec3>(call, value, parameter->Name, "a Vec3"), 0);
	case ParticleParameterKind::Color:
		if (Detail::LuaType<vec3>::Is(call.L, value.Index)) // Color(1, 0, 0), all of it there.
			return vec4(Detail::LuaType<vec3>::Get(call.L, value.Index, {"value"}), 1);
		return ReadOfKind<vec4>(call, value, parameter->Name, "a Color");
	case ParticleParameterKind::Number:
		break;
	}
	return vec4(ReadOfKind<float>(call, value, parameter->Name, "a number"));
}

// Of the newest stay in a state of this name: how far its heaviest clip has come. One without a clip stays at 0.
std::optional<float> ProgressInGraph(ScriptCall& call, const Animator& animator, const std::string& stateName)
{
	const std::shared_ptr<const AnimationGraph> graph = GraphOf(call, animator);
	for (const GraphMachinePlay& machine : animator.InGraph.Machines)
		for (auto stay = machine.Stays.rbegin(); stay != machine.Stays.rend(); ++stay)
		{
			const GraphState* state = graph->FindState(stay->State);
			if (!state || state->Name != stateName)
				continue;
			GraphClipPlay heaviest;
			for (const GraphClipPlay& clip :
				std::span(animator.InGraph.Clips).subspan(stay->FirstClip, stay->ClipCount))
				if (clip.Weight > heaviest.Weight)
					heaviest = clip;
			const auto clip = call.Game().Assets().Load<Animation>(heaviest.Clip);
			return clip && (*clip)->Seconds > 0 ? std::min(heaviest.Seconds / (*clip)->Seconds, 1.0f) : 0;
		}
	return std::nullopt;
}

} // namespace

void AddComponentApi(ApiBuilder& api)
{
	api.Object("Component",
		"A component of an entity, or a part of one. Its fields are available by name. This is a "
		"reference and not a copy, so body.Mass = 5 changes the body. pairs() iterates over the fields");
	api.Function("Change", {"values"},
		"Sets several fields at once, all or none: joint:Change{ Min = 10, Max = 20 }. Parts are given by their "
		"path: [\"Position.y\"] = 2.",
		[](ScriptCall& call, LuaPart* self, LuaTable values)
		{
			ScriptGame& game = call.Game();
			const ScriptGame::Place place = game.Locate(*self);
			if (place.ValueType->Kind != TypeKind::Struct)
				FailScript("works only with something that has fields");
			const Json json = ToJson(call.L, values.Index, place.ValueType, nullptr, {self->Component->Name});
			if (const Result<void> good = SetFields(*place.ValueType, place.Value, json, self->Component->Name); !good)
				FailScript(good.GetError().Message);
			game.Changed(*self);
		});
	api.Function("ToTable", {}, "Returns a copy of all its values as a plain table.",
		   [](ScriptCall& call, LuaPart* self)
		   {
			   const ScriptGame::Place place = call.Game().Locate(*self);
			   PushValue(call.L, *place.ValueType, place.Value);
			   return Results{1};
		   })
		.Returns = "table";

	api.Object("List", "A list in a component, from 1 to #list. list[i] is a reference to the element and not a copy; "
					   "list[#list + 1] = value appends an element");
	api.Function("Add", {"value"}, "Adds an element at the end.",
		[](ScriptCall& call, LuaPart* self, LuaAnything value)
		{
			const ScriptGame::Place list = ListAt(call, *self);
			AnyValue made(*list.ValueType->Element);
			ReadElement(call, list, made.Data(), value);
			const size_t count = list.ValueType->ListCount(list.Value);
			list.ValueType->ListResize(list.Value, count + 1);
			list.ValueType->Element->MoveAssign(list.ValueType->ListAt(list.Value, count), made.Data());
			call.Game().Changed(*self);
		});
	api.Function("Insert", {"index", "value"}, "Inserts an element there, and moves the following ones up by one.",
		[](ScriptCall& call, LuaPart* self, size_t index, LuaAnything value)
		{
			const ScriptGame::Place list = ListAt(call, *self);
			const size_t count = list.ValueType->ListCount(list.Value);
			if (index < 1 || index > count + 1)
				FailScript(std::format("index has to be from 1 to {}, not {}", count + 1, index));
			AnyValue made(*list.ValueType->Element);
			ReadElement(call, list, made.Data(), value);
			list.ValueType->ListResize(list.Value, count + 1);
			for (size_t i = count; i >= index; i--)
				list.ValueType->Element->MoveAssign(
					list.ValueType->ListAt(list.Value, i), list.ValueType->ListAt(list.Value, i - 1));
			list.ValueType->Element->MoveAssign(list.ValueType->ListAt(list.Value, index - 1), made.Data());
			call.Game().Changed(*self);
		});
	api.Function("Remove", {"index"},
		"Removes an element; the following ones move down by one. Without an index, the last one.",
		[](ScriptCall& call, LuaPart* self, std::optional<size_t> index)
		{
			const ScriptGame::Place list = ListAt(call, *self);
			const size_t count = list.ValueType->ListCount(list.Value);
			const size_t at = index.value_or(count);
			if (at < 1 || at > count)
				FailScript(
					count ? std::format("index has to be from 1 to {}, not {}", count, at) : "the list is empty");
			for (size_t i = at; i < count; i++)
				list.ValueType->Element->MoveAssign(
					list.ValueType->ListAt(list.Value, i - 1), list.ValueType->ListAt(list.Value, i));
			list.ValueType->ListResize(list.Value, count - 1);
			call.Game().Changed(*self);
		});
	api.Function("Clear", {}, "Removes all elements.",
		[](ScriptCall& call, LuaPart* self)
		{
			const ScriptGame::Place list = ListAt(call, *self);
			list.ValueType->ListResize(list.Value, 0);
			call.Game().Changed(*self);
		});
	api.Function("ToTable", {}, "Returns a copy of all its values as a plain table.",
		   [](ScriptCall& call, LuaPart* self)
		   {
			   const ScriptGame::Place list = ListAt(call, *self);
			   PushValue(call.L, *list.ValueType, list.Value);
			   return Results{1};
		   })
		.Returns = "table";

	api.Component("RigidBody");
	api.Function("Push", {"impulse"},
		"Applies an impulse, in kg m/s: changes the velocity at once, by impulse / Mass. Takes effect in the next "
		"physics step.",
		[](PartOf<RigidBody> self, const vec3& impulse) { self->Push(impulse); });
	api.Function("PushAt", {"impulse", "place"},
		"Applies an impulse at a position in the world, which also makes the body rotate.",
		[](PartOf<RigidBody> self, const vec3& impulse, const vec3& place) { self->PushAt(impulse, place); });
	api.Function("Force", {"force"},
		"Applies a force in newtons for one step. For a continuous force, such as an engine, call it in every "
		"FixedUpdate.",
		[](PartOf<RigidBody> self, const vec3& force) { self->Force(force); });
	api.Function("ForceAt", {"force", "place"}, "Applies a force at a position in the world.",
		[](PartOf<RigidBody> self, const vec3& force, const vec3& place) { self->ForceAt(force, place); });
	api.Function("Turn", {"impulse"},
		"Applies an angular impulse around an axis, whose length is the strength, in kg m²/s.",
		[](PartOf<RigidBody> self, const vec3& impulse) { self->Turn(impulse); });
	api.Field("IsAsleep", "Whether it has come to rest. It then costs nothing until something touches it.",
		[](PartOf<RigidBody> self) { return self->IsAsleep; });

	api.Component("Ragdoll");
	api.Function("Push", {"impulse"},
		"Applies an impulse, in kg m/s, to the whole body: changes its velocity by impulse / Mass. Takes effect in the "
		"next physics step, and only while it IsOn.",
		[](PartOf<Ragdoll> self, const vec3& impulse) { self->Push(impulse); });
	api.Function("PushAt", {"impulse", "place"},
		"Applies an impulse at a position in the world, such as the Position of a shot's Hit. The part there is pushed "
		"the most.",
		[](PartOf<Ragdoll> self, const vec3& impulse, const vec3& place) { self->PushAt(impulse, place); });
	api.Function("PlaceOf", {"joint"},
		"The position of a joint of its skeleton in the world, even while it does not fall: for a camera that follows "
		"it.",
		[](ScriptCall& call, PartOf<Ragdoll> self, const std::string& joint)
		{
			const World& world = call.Game().Content();
			const Animator* animator = world.TryGet<Animator>(self.At);
			const auto skeleton = animator && animator->Skeleton
									  ? call.Game().Assets().Load<Skeleton>(animator->Skeleton)
									  : Result<std::shared_ptr<const Skeleton>>(nullptr);
			if (!skeleton || !*skeleton)
				FailScript("there is no Animator with a readable Skeleton on the same entity");
			const int number = (*skeleton)->Find(joint);
			if (number < 0)
			{
				std::vector<std::string> known;
				for (const SkeletonJoint& each : (*skeleton)->Joints)
					known.push_back(each.Name);
				FailScript(std::format("its skeleton has no joint \"{}\".{}", joint, Suggest(joint, known)));
			}
			return vec3(call.Game().Poses().PlaceInWorld(world, self.At, **skeleton, number)[3]);
		});
	api.Field("IsAsleep", "Whether it has come to rest. It then costs nothing until something touches it.",
		[](PartOf<Ragdoll> self) { return self->IsAsleep; });

	api.Component("Character");
	api.Field(
		"FallsThrough", "While this is true, it falls through colliders that are IsOneWay.", [](PartOf<Character> self)
		{ return self->FallsThrough; }, [](PartOf<Character> self, bool falls) { self->FallsThrough = falls; });
	api.Field("IsOnGround", "Whether it is standing on ground that is not too steep.",
		[](PartOf<Character> self) { return self->IsOnGround; });
	api.Field("IsAtWall", "Whether something blocks it from the side.",
		[](PartOf<Character> self) { return self->IsAtWall; });
	api.Field("IsAtCeiling", "Whether something blocks it from above.",
		[](PartOf<Character> self) { return self->IsAtCeiling; });
	api.Field("GroundNormal",
		"The normal of the surface under it, even if that is too steep to stand on. All 0 in the air.",
		[](PartOf<Character> self) { return self->GroundNormal; });
	api.Field("GroundVelocity", "The velocity of the surface it stands on, in m/s.",
		[](PartOf<Character> self) { return self->GroundVelocity; });
	api.Field("Ground", "The entity it stands on, or nil.",
		[](ScriptCall& call, PartOf<Character> self) -> std::optional<Entity>
		{
			const Entity ground = call.Game().Content().Find(self->Ground);
			return ground == Entity::None ? std::nullopt : std::optional(ground);
		});

	api.Component("Joint");
	api.Field(
		"IsBroken",
		"Set it to true to release the joint. Set it back to false to connect the two again, in their current "
		"positions.",
		[](PartOf<Joint> self) { return self->IsBroken; },
		[](PartOf<Joint> self, bool isBroken) { self->IsBroken = isBroken; });
	api.Field("Travel", "How far it has rotated or moved, in degrees or meters. For Distance: its length.",
		[](PartOf<Joint> self) { return self->Travel; });
	api.Field("Force", "The force it holds with, in N.", [](PartOf<Joint> self) { return self->Force; });
	api.Field("Torque", "The torque it holds with, in N m.", [](PartOf<Joint> self) { return self->Torque; });

	api.Component("Animator");
	api.Function("Play", {"motion"}, "Plays one of its Motions from the start, even if it is already playing.",
		[](PartOf<Animator> self, const std::string& motion)
		{
			if (!self->Find(motion))
			{
				std::vector<std::string> known;
				for (const Motion& each : self->Motions)
					known.push_back(each.Name);
				FailScript(std::format("it has no motion \"{}\".{}{}", motion, Suggest(motion, known),
					known.empty() ? "" : " The motions are " + JoinWords(known)));
			}
			self->Play(motion);
		});
	api.Function("Set", {"parameter", "value"},
		"Sets a parameter of its Animation Graph: a number, true or false, a Vec3 such as the WorldPosition that a "
		"Look At node follows, or for a Quat a Rotation such as the WorldRotation of the ground under a foot.",
		[](ScriptCall& call, PartOf<Animator> self, const std::string& parameter, LuaAnything value)
		{
			const bool isVec3 = Detail::LuaType<vec3>::Is(call.L, value.Index),
					   isRotation = Detail::LuaType<quat>::Is(call.L, value.Index);
			CheckKind(call, *self.Is, parameter,
				isVec3       ? ParameterKind::Vec3
				: isRotation ? ParameterKind::Quat
							 : ParameterKind::Number);
			if (isVec3)
				self->Set(parameter, Detail::LuaType<vec3>::Get(call.L, value.Index, {"value"}));
			else if (isRotation)
				self->Set(parameter, Detail::LuaType<quat>::Get(call.L, value.Index, {"value"}));
			else if (lua_type(call.L, value.Index) == LUA_TBOOLEAN)
				self->Set(parameter, lua_toboolean(call.L, value.Index) != 0);
			else if (Detail::LuaType<float>::Is(call.L, value.Index))
				self->Set(parameter, static_cast<float>(lua_tonumber(call.L, value.Index)));
			else
				FailScript(std::format("value has to be a number, true or false, a Vec3 or a Rotation, not {}",
					DescribeAt(call.L, value.Index)));
		});
	api.Function("Fire", {"trigger"}, "Activates a trigger of its Animation Graph.",
		[](PartOf<Animator> self, const std::string& trigger) { self->Fire(trigger); });
	api.Function("Progress", {"motion"},
		"The progress of a motion, or of a state of its Animation Graph, from 0 to 1, or nil if it is not playing.",
		[](ScriptCall& call, PartOf<Animator> self, const std::string& motion) -> std::optional<float>
		{
			if (self->Graph)
				return ProgressInGraph(call, *self.Is, motion);
			for (auto track = self->Tracks.rbegin(); track != self->Tracks.rend(); ++track)
				if (track->Name == motion)
					return track->Phase;
			return std::nullopt;
		});
	api.Function("State", {"machine"},
		"The name of the current state of a State Machine in its Animation Graph. Without a machine name, the first "
		"one is used.",
		[](ScriptCall& call, PartOf<Animator> self,
			const std::optional<std::string>& machine) -> std::optional<std::string>
		{
			const std::shared_ptr<const AnimationGraph> graph = GraphOf(call, *self.Is);
			for (const GraphMachinePlay& play : self->InGraph.Machines)
			{
				const GraphNode* node = graph->Find(play.Node);
				if (!node || play.Stays.empty() || (machine && !IsSameName(node->Label, *machine)))
					continue;
				const GraphState* state = graph->FindState(play.Stays.back().State);
				return state ? std::optional(state->Name) : std::nullopt;
			}
			return std::nullopt;
		});

	api.Component("SpriteAnimator");
	api.Function("Play", {"clip"}, "Plays a clip of its texture from the start, even if it is already playing.",
		[](PartOf<SpriteAnimator> self, const std::string& clip) { self->Play(clip); });
	api.Field("HasEnded", "Whether the clip has ended: only for clips that do not loop and have no clip to follow.",
		[](PartOf<SpriteAnimator> self) { return self->HasEnded; });
	api.Field("Seconds", "The current time in the clip.", [](PartOf<SpriteAnimator> self) { return self->Seconds; });

	api.Component("ParticleSource");
	api.Function("Play", {},
		"Plays it from the start, even if it is already playing. This removes its existing particles; setting "
		"IsPlaying keeps them.",
		[](PartOf<ParticleSource> self) { self->Play(); });
	api.Function("Set", {"parameter", "value"},
		"Sets a parameter of its effect, for this source alone: a number, a Vec3 or a Color.",
		[](ScriptCall& call, PartOf<ParticleSource> self, const std::string& parameter, LuaAnything value)
		{ self->Set(parameter, ReadParticleValue(call, *self.Is, parameter, value)); });
	api.Field("Seconds", "How long it has been playing, in its own time. Negative: it has not started yet.",
		[](PartOf<ParticleSource> self) { return self->Seconds; });

	api.Component("SoundSource");
	api.Function("Play", {}, "Plays it from the start, even if it is already playing.",
		[](PartOf<SoundSource> self) { self->Play(); });
	api.Field("Seconds", "The current time in the sound.", [](PartOf<SoundSource> self) { return self->Seconds; });

	api.Component("TileMap");
	api.Function("Get", {"x", "y"},
		"The frame number in a cell, from 0, or nil for an empty cell. Cell 0, 0 is directly above and to the right of "
		"the entity.",
		[](PartOf<TileMap> self, int x, int y) -> std::optional<int>
		{
			const int tile = self->At(CellOf(x, y));
			return tile == Tile::Nothing ? std::nullopt : std::optional(Tile::Unpack(tile).Frame);
		});
	api.Function("Put", {"x", "y", "tile"},
		"Sets the tile of a cell: a frame number from 0, or the name of an auto tile of the texture's Sheet. nil "
		"empties it. The edges of neighboring auto tiles are updated, except when a number is set.",
		[](ScriptCall& call, PartOf<TileMap> self, int x, int y, std::optional<LuaAnything> tile)
		{
			const ivec2 cell = CellOf(x, y);
			const AutoTileRules& rules = call.Game().TilesOf(self->Texture).Rules;
			int number = Tile::Nothing;
			if (tile && Detail::LuaType<std::string>::Is(call.L, tile->Index))
			{
				const std::string name = Detail::LuaType<std::string>::Get(call.L, tile->Index, {"tile"});
				const int found = rules.Find(name);
				if (found == AutoTileRules::None)
					FailScript(std::format("the Sheet of its texture has no auto tile named \"{}\"", name));
				if (!rules.HasTiles(found))
					FailScript(std::format("the auto tile \"{}\" has no Frames", name));
				number = AutoTileRules::Choice(found);
			}
			else if (tile)
			{
				if (!Detail::LuaType<int>::Is(call.L, tile->Index))
					FailScript(std::format("tile is {}, not a number from 0, the name of an auto tile or nil",
						DescribeAt(call.L, tile->Index)));
				number = Detail::LuaType<int>::Get(call.L, tile->Index, {"tile"});
				if (number < 0 || number >= Tile::MostFrames)
					FailScript(std::format("there is no frame {}: frame numbers start at 0", number));
			}
			for (const auto& [place, now] : rules.Choose(*self.Is, std::array{CellTile(cell, number)}))
				self->Put(place, now);
			if (number == Tile::Nothing)
				self->DropEmpty();
		});
	api.Function("GetAutoTile", {"x", "y"}, "Returns the name of the auto tile that a cell belongs to, or nil.",
		[](ScriptCall& call, PartOf<TileMap> self, int x, int y) -> std::optional<std::string>
		{
			const AutoTileRules& rules = call.Game().TilesOf(self->Texture).Rules;
			const int found = rules.Of(self->At(CellOf(x, y)));
			return found == AutoTileRules::None ? std::nullopt : std::optional(rules.NameOf(found));
		});
	api.Function("CellAt", {"place"}, "Returns the two numbers of the cell at a position in the world.",
		   [](ScriptCall& call, LuaPart* self, const vec3& place)
		   {
			   ScriptGame& game = call.Game();
			   const TileMap* map = game.Content().TryGet<TileMap>(self->At);
			   if (!map)
				   FailScript("it is not a TileMap");
			   const vec2 size = CellSizeOf(*map, {.Size = game.TilesOf(map->Texture).FirstFrame});
			   const vec3 local = vec3(glm::inverse(WorldMatrix(game.Content(), self->At)) * vec4(place, 1));
			   lua_pushinteger(call.L, static_cast<lua_Integer>(std::floor(local.x / size.x)));
			   lua_pushinteger(call.L, static_cast<lua_Integer>(std::floor(local.y / size.y)));
			   return Results{2};
		   })
		.Returns = "integer, integer";
}

} // namespace Engine
