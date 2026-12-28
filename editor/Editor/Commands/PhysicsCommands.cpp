#include "Editor/Commands/PhysicsCommands.h"

#include "Editor/Commands/Answers.h"
#include "Editor/Session.h"
#include "Engine/Math/Outline.h"
#include "Engine/Physics/JointShape.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Physics/SolidShape.h"
#include "Engine/Terrain/Terrain.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <unordered_set>

namespace Engine::Editor
{

namespace
{

constexpr size_t s_FittedPoints = 8; // Of a Polygon. More cost time in every step and are hardly seen.

struct LookFor
{
	std::vector<std::string> Layers;
	bool SeesTriggers = false;
	EntityId Except;
};
template <class T>
void DescribeFilter(StructBuilder<T>& type)
{
	type.Field("Layers", static_cast<std::vector<std::string> T::*>(&LookFor::Layers),
		{.Note = "Only colliders in one of these CollisionLayers of the project. Empty: all"});
	type.Field("SeesTriggers", static_cast<bool T::*>(&LookFor::SeesTriggers));
	type.Field("Except", static_cast<EntityId T::*>(&LookFor::Except),
		{.Note = "An entity to ignore, with everything that belongs to its body"});
}

struct RayArguments : LookFor
{
	vec3 From{0.0f};
	vec3 To{0.0f};
};
void Describe(StructBuilder<RayArguments>& type)
{
	type.Name("RayArguments");
	type.Field("From", &RayArguments::From, {.Unit = "m", .IsRequired = true});
	type.Field("To", &RayArguments::To, {.Unit = "m", .IsRequired = true});
	DescribeFilter(type);
}

struct OverlapArguments : LookFor
{
	vec3 At{0.0f};
	vec3 Size{1.0f};
};
void Describe(StructBuilder<OverlapArguments>& type)
{
	type.Name("OverlapArguments");
	type.Field("At", &OverlapArguments::At, {.Note = "The center of the box", .Unit = "m", .IsRequired = true});
	type.Field("Size", &OverlapArguments::Size,
		{.Note = "The full size of the box. Z is ignored in a flat scene", .Unit = "m", .Min = 0.001});
	DescribeFilter(type);
}

struct ReadArguments
{
	EntityId Entity;
};
void Describe(StructBuilder<ReadArguments>& type)
{
	type.Name("PhysicsReadArguments");
	type.Field("Entity", &ReadArguments::Entity,
		{.Note = "An entity with a RigidBody, a Character, a Collider, a Joint or a Ragdoll. Null: only the total "
				 "numbers"});
}

enum class FitShape : uint8_t
{
	Automatic,
	Box,
	Sphere,
	Capsule,
	Polygon,
	Convex,
	Mesh,
};
void Describe(EnumBuilder<FitShape>& type)
{
	type.Name("FitShape");
	type.Value("Automatic", FitShape::Automatic,
		"The shape of the existing Collider. If there is none: Tiles for a TileMap, Terrain for a Terrain, a Capsule "
		"for a Character and a Box for everything else");
	type.Value("Box", FitShape::Box).Value("Sphere", FitShape::Sphere).Value("Capsule", FitShape::Capsule);
	type.Value("Polygon", FitShape::Polygon, "Around the visible part of a sprite's image, with up to 8 corners");
	type.Value("Convex", FitShape::Convex,
		"The convex hull of its meshes, without dents and holes: for falling objects that are neither a box nor round. "
		"It costs more than a Box, Sphere or Capsule, so prefer one of those where it is close enough");
	type.Value("Mesh", FitShape::Mesh,
		"The exact triangles of its meshes: for objects that do not move, such as rooms, landscapes and whole levels. "
		"It cannot fall");
}

struct FitArguments
{
	std::vector<EntityId> Entities;
	FitShape Shape = FitShape::Automatic;
	bool EachPart = false;
};
void Describe(StructBuilder<FitArguments>& type)
{
	type.Name("FitArguments");
	type.Field("Entities", &FitArguments::Entities, {.IsRequired = true});
	type.Field("Shape", &FitArguments::Shape);
	type.Field("EachPart", &FitArguments::EachPart,
		{.Note = "True: each visible entity below gets its own Collider, instead of one for the whole object. This "
				 "keeps the space between the legs of a table, for example, also when a single RigidBody above them "
				 "makes it fall. Terrain always gets the Shape Terrain"});
}

// ---------------------------------------------------------------------------------------------------------------------

// The bodies of the game that is played or, without one, those a game would begin with.
class Asked
{
public:
	explicit Asked(Session& session)
		: m_Session(session)
	{
		if (session.Game())
			return;
		m_Copy = session.Scene().Copy(); // What makes bodies may write to the world.
		m_Made = std::make_unique<PhysicsWorld>(*m_Copy, session.Assets(), Layers());
		session.Assets().CloseFiles();
	}
	const World& Content() const { return m_Copy ? *m_Copy : m_Session.Game()->Content(); }
	const PhysicsWorld& Physics() const { return m_Made ? *m_Made : m_Session.Game()->Physics(); }

	Result<PhysicsFilter> FilterOf(const LookFor& wanted) const
	{
		PhysicsFilter filter{wanted.Layers, wanted.SeesTriggers, Entity::None};
		for (const std::string& name : wanted.Layers)
			if (std::ranges::find(Layers(), name, &CollisionLayer::Name) == Layers().end())
			{
				std::string names;
				for (const CollisionLayer& layer : Layers())
					names += (names.empty() ? "" : ", ") + layer.Name;
				return Error{std::format("the project has no CollisionLayer named \"{}\". The layers are {}", name,
					names.empty() ? "none" : names)};
			}
		if (!wanted.Except)
			return filter;
		filter.Except = Content().Find(wanted.Except);
		if (filter.Except == Entity::None)
			return Error{std::format("there is no entity with the id {}", wanted.Except.ToText())};
		return filter;
	}
	Json Name(Entity entity) const
	{
		if (!Content().IsAlive(entity))
			return Json::MakeObject({{"Entity", Json()}}); // It is gone, and that is why they do not touch any more.
		return Json::MakeObject({{"Entity", Content().IdOf(entity).ToText()}, {"Name", Content().NameOf(entity)}});
	}

private:
	const std::vector<CollisionLayer>& Layers() const
	{
		static const std::vector<CollisionLayer> s_None;
		return m_Session.Project() ? m_Session.Project()->CollisionLayers : s_None;
	}

	Session& m_Session;
	std::unique_ptr<World> m_Copy;
	std::unique_ptr<PhysicsWorld> m_Made;
};

Result<Json> CastRay(Session& session, const RayArguments& arguments)
{
	if (arguments.From == arguments.To)
		return Error{"From and To are the same position, so there is no ray between them"};
	const Asked asked(session);
	const Result<PhysicsFilter> filter = asked.FilterOf(arguments);
	if (!filter)
		return filter.GetError();
	const vec3 way = arguments.To - arguments.From;
	const std::optional<PhysicsHit> hit = asked.Physics().CastRay(arguments.From, way, glm::length(way), *filter);
	if (!hit)
		return Json::MakeObject({{"Entity", Json()}});
	Json out = asked.Name(hit->Thing);
	if (hit->Part != hit->Thing)
		out.Set("Collider", asked.Content().IdOf(hit->Part).ToText());
	out.Set("Position", ToJson(hit->Position));
	out.Set("Normal", ToJson(hit->Normal));
	out.Set("Distance", hit->Distance);
	if (!hit->Joint.empty())
		out.Set("Joint", hit->Joint);
	return out;
}

Result<Json> FindInBox(Session& session, const OverlapArguments& arguments)
{
	const Asked asked(session);
	const Result<PhysicsFilter> filter = asked.FilterOf(arguments);
	if (!filter)
		return filter.GetError();
	Json entities = Json::MakeArray();
	const Collider box{.Shape = ColliderShape::Box, .Size = arguments.Size};
	for (const Entity entity : asked.Physics().Overlap(box, arguments.At, quat(1, 0, 0, 0), *filter))
		entities.Append(asked.Name(entity));
	return Json::MakeObject({{"Entities", std::move(entities)}});
}

const char* NameOf(TouchPhase phase)
{
	return phase == TouchPhase::Begins ? "Begins" : phase == TouchPhase::Stays ? "Stays" : "Ends";
}

Result<Json> ReadPhysics(Session& session, const ReadArguments& arguments)
{
	const Asked asked(session);
	const World& world = asked.Content();
	if (!arguments.Entity)
	{
		const PhysicsCounts counts = asked.Physics().Counts();
		Json breaks = Json::MakeArray();
		for (const JointBreak& broken : asked.Physics().Breaks())
		{
			Json one = asked.Name(broken.Joint);
			one.Set("Position", ToJson(broken.Position));
			one.Set("Force", broken.Force);
			one.Set("Torque", broken.Torque);
			breaks.Append(std::move(one));
		}
		return Json::MakeObject({{"Things", counts.Things}, {"Awake", counts.Awake}, {"Touches", counts.Touches},
			{"Joints", counts.Joints}, {"Breaks", std::move(breaks)}});
	}
	const Entity entity = world.Find(arguments.Entity);
	if (entity == Entity::None)
		return Error{std::format("there is no entity with the id {}", arguments.Entity.ToText())};
	const RigidBody* body = world.TryGet<RigidBody>(entity);
	const Character* character = world.TryGet<Character>(entity);
	const Joint* joint = world.TryGet<Joint>(entity);
	const Ragdoll* ragdoll = world.TryGet<Ragdoll>(entity);
	if (!body && !character && !joint && !ragdoll && !world.Has<Collider>(entity))
		return Error{
			std::format("\"{}\" has no RigidBody, Character, Collider, Joint or Ragdoll", world.NameOf(entity))};
	Json out = Json::MakeObject();
	if (character)
	{
		out.Set("Velocity", ToJson(character->Velocity));
		out.Set("IsOnGround", character->IsOnGround);
		out.Set("IsAtWall", character->IsAtWall);
		out.Set("IsAtCeiling", character->IsAtCeiling);
		const Entity ground = world.Find(character->Ground);
		out.Set("Ground", ground == Entity::None ? Json() : asked.Name(ground));
		out.Set("GroundNormal", ToJson(character->GroundNormal));
		out.Set("GroundVelocity", ToJson(character->GroundVelocity));
	}
	else if (body)
	{
		out.Set("Velocity", ToJson(body->Velocity));
		out.Set("AngularVelocity", ToJson(body->AngularVelocity));
		out.Set("IsAsleep", body->IsAsleep);
	}
	if (joint)
	{
		Json held = Json::MakeObject({{"IsBroken", joint->IsBroken}, {"Travel", joint->Travel}, {"Force", joint->Force},
			{"Torque", joint->Torque}});
		if (const Result<JointEnds> ends = FindEnds(world, entity, *joint); !ends)
			held.Set("Problem", ends.GetError().Message);
		else
		{
			held.Set("Holds", asked.Name(ends->Own));
			held.Set("To", ends->Other == Entity::None ? Json("the world") : asked.Name(ends->Other));
		}
		out.Set("Joint", std::move(held));
	}
	if (ragdoll)
		out.Set("Ragdoll", Json::MakeObject({{"IsOn", ragdoll->IsOn}, {"IsAsleep", ragdoll->IsAsleep}}));
	Json touches = Json::MakeArray();
	asked.Physics().EachTouch(entity,
		[&](const Touch& touch)
		{
			Json one = asked.Name(touch.Other);
			one.Set("Phase", NameOf(touch.Phase));
			one.Set("IsTrigger", touch.IsTrigger);
			one.Set("Position", ToJson(touch.Position));
			one.Set("Normal", ToJson(touch.Normal));
			if (touch.Phase == TouchPhase::Begins)
				one.Set("Speed", touch.Speed);
			if (!touch.Joint.empty())
				one.Set("Joint", touch.Joint);
			if (!touch.OtherJoint.empty())
				one.Set("OtherJoint", touch.OtherJoint);
			touches.Append(std::move(one));
		});
	out.Set("Touches", std::move(touches));
	return out;
}

// ---------------------------------------------------------------------------------------------------------------------

// What an entity shows, together with all below it that is not solid in a way of its own. Seen from the entity.
struct Extent
{
	Bounds Box;
	std::vector<vec2> Edges; // Of its sprites.
	bool HasDepth = false;
};

// It, and all below it that is not solid in a way of its own. Parents come first.
std::vector<Entity> OwnOf(const World& world, Entity entity)
{
	std::vector<Entity> out{entity};
	for (size_t i = 0; i < out.size(); i++)
		for (const Entity below : world.ChildrenOf(out[i]))
			if (!world.Has<Collider>(below) && !world.Has<RigidBody>(below) && !world.Has<Character>(below))
				out.push_back(below);
	return out;
}

Result<Extent> ExtentOf(
	Session& session, const World& world, const RenderScene& scene, Entity entity, const std::vector<Entity>& parts)
{
	const mat4 toWorld = WorldMatrix(world, entity, session.Animations());
	if (std::abs(glm::determinant(glm::mat3(toWorld))) < 1e-12f)
		return Error{std::format("\"{}\" has a scale of 0", world.NameOf(entity))};
	const mat4 toEntity = glm::inverse(toWorld);
	const std::unordered_set<Entity> own(parts.begin(), parts.end());

	Extent extent;
	SceneShapes& shapes = session.Shapes();
	for (const RenderThing& thing : scene.Things)
		if (own.contains(thing.Source))
			if (const Bounds box = shapes.BoundsOf(scene, thing, toEntity); !box.IsEmpty())
			{
				extent.Box.Add(box);
				extent.HasDepth = true;
			}
	for (const RenderTerrain& terrain : scene.Terrains)
		if (own.contains(terrain.Source))
			if (const Bounds box = shapes.BoundsOf(terrain, toEntity); !box.IsEmpty())
			{
				extent.Box.Add(box);
				extent.HasDepth = true;
			}
	for (const RenderFlat& flat : scene.Flats)
	{
		if (!own.contains(flat.Source))
			continue;
		if (flat.Sprite)
			for (const vec3& edge : shapes.EdgesOf(flat))
			{
				const vec3 at(toEntity * vec4(edge, 1));
				extent.Box.Add(at);
				extent.Edges.emplace_back(at);
			}
		else if (!flat.Map->IsEmpty())
		{
			RenderFlat moved = flat;
			moved.WorldFromLocal = toEntity * flat.WorldFromLocal;
			extent.Box.Add(shapes.BoundsOf(moved));
		}
	}
	if (extent.Box.IsEmpty())
		return Error{std::format("\"{}\" has nothing visible that a Collider could be fitted to. Component.Set can "
								 "give the Collider any size",
			world.NameOf(entity))};
	return extent;
}

ColliderShape ShapeFor(const World& world, Entity entity, const Collider* before, FitShape wanted)
{
	switch (wanted)
	{
	case FitShape::Box:
		return ColliderShape::Box;
	case FitShape::Sphere:
		return ColliderShape::Sphere;
	case FitShape::Capsule:
		return ColliderShape::Capsule;
	case FitShape::Polygon:
		return ColliderShape::Polygon;
	case FitShape::Convex:
		return ColliderShape::Convex;
	case FitShape::Mesh:
		return ColliderShape::Mesh;
	case FitShape::Automatic:
		break;
	}
	const bool hasTiles = world.Has<TileMap>(entity);
	const bool hasGround = world.Has<Terrain>(entity);
	if (before && (before->Shape != ColliderShape::Tiles || hasTiles) &&
		(before->Shape != ColliderShape::Terrain || hasGround))
		return before->Shape;
	if (hasGround)
		return ColliderShape::Terrain;
	return hasTiles ? ColliderShape::Tiles : world.Has<Character>(entity) ? ColliderShape::Capsule : ColliderShape::Box;
}

// To a hundredth of a millimetre: what is calculated would stand in the file as 0.9999999 otherwise.
float Rounded(float metres)
{
	return std::round(metres * 1e5f) / 1e5f + 0.0f;
}

void RoundAll(Collider& collider)
{
	for (int axis = 0; axis < 3; axis++)
	{
		collider.Center[axis] = Rounded(collider.Center[axis]);
		collider.Size[axis] = Rounded(collider.Size[axis]);
	}
	collider.Radius = Rounded(collider.Radius);
	collider.Height = Rounded(collider.Height);
	for (vec2& point : collider.Points)
		point = {Rounded(point.x), Rounded(point.y)};
}

Result<Collider> Fit(Session& session, const World& world, const RenderScene& scene, Entity entity,
	const std::vector<Entity>& parts, ColliderShape shape)
{
	const Collider* before = world.TryGet<Collider>(entity);
	Collider collider = before ? *before : Collider();
	collider.Shape = shape;
	if (collider.Shape == ColliderShape::Tiles || collider.Shape == ColliderShape::Terrain ||
		IsOfMeshes(collider.Shape))
		return collider; // They are as large as they are.
	const Result<Extent> extent = ExtentOf(session, world, scene, entity, parts);
	if (!extent)
		return extent.GetError();

	constexpr float Least = 0.001f;
	const bool isFlat = FindRules(world).Rules.IsFlat;
	const vec3 half = extent->Box.HalfSize();
	const vec3 scale = glm::abs(FromMatrix(WorldMatrix(world, entity, session.Animations())).Scale);
	collider.Center = extent->Box.Center();
	// Round things stay round however their entity is stretched, so it is their size in the world that has to fit.
	const float across = isFlat ? scale.x : std::max(scale.x, scale.z);
	const float width = std::max(half.x * scale.x, isFlat ? 0 : half.z * scale.z);
	switch (collider.Shape)
	{
	case ColliderShape::Box:
		collider.Size = glm::max(vec3(vec2(half) * 2.0f, extent->HasDepth ? half.z * 2 : collider.Size.z), Least);
		break;
	case ColliderShape::Sphere:
		collider.Radius = std::max(std::max(width, half.y * scale.y) / std::max(across, scale.y), Least);
		break;
	case ColliderShape::Capsule:
		collider.Radius = std::max(width / across, Least);
		collider.Height = std::max(half.y * 2, Least);
		break;
	case ColliderShape::Polygon:
		if (extent->Edges.empty())
			return Error{
				std::format("\"{}\" has no sprite for a Polygon. A Box, Sphere or Capsule works with everything",
					world.NameOf(entity))};
		collider.Center = vec3(0);
		collider.Points = OutlineAround(extent->Edges, s_FittedPoints);
		break;
	case ColliderShape::Tiles:
	case ColliderShape::Convex:
	case ColliderShape::Mesh:
	case ColliderShape::Terrain:
		break;
	}
	RoundAll(collider);
	if (collider.Shape == ColliderShape::Polygon)
		if (const Result<void> good = CheckOutline(collider.Points); !good)
			return Error{std::format("the Polygon around \"{}\" {}", world.NameOf(entity), good.GetError().Message)};
	return collider;
}

Error NotSolid(const World& world, Entity entity, std::string_view why)
{
	return Error{std::format("\"{}\" cannot get this collider: {}", world.NameOf(entity), why)};
}

// None, or the entity whose RigidBody makes this one fall.
Entity WhoMakesFall(const World& world, Entity entity)
{
	for (Entity at = entity; at != Entity::None && !world.Has<Character>(at); at = world.ParentOf(at))
		if (const RigidBody* body = world.TryGet<RigidBody>(at))
			return body->Kind == BodyKind::Dynamic ? at : Entity::None;
	return Entity::None;
}

// What comes of a Terrain. The same as when a game is played, where only the log would tell.
Result<Json> TellOfGround(Session& session, const World& world, Entity entity, const Collider& collider)
{
	if (collider.IsTrigger)
		return NotSolid(world, entity, "a Terrain has no volume that a trigger could detect. Use a Box");
	if (const Entity falls = WhoMakesFall(world, entity); falls != Entity::None)
		return NotSolid(world, entity,
			std::format("the RigidBody of \"{}\" is Dynamic, but a Terrain cannot fall. Make the RigidBody Kinematic "
						"or Static, or remove it",
				world.NameOf(falls)));
	const Terrain& terrain = *world.TryGet<Terrain>(entity);
	const std::shared_ptr<const Ground> ground = GroundOf(terrain, session.Assets());
	const Result<Placement> place = MeasureGround(ground ? *ground : Ground(), terrain.Spacing,
		WorldMatrix(world, entity, session.Animations()), FindRules(world).Rules.IsFlat);
	if (!place)
		return NotSolid(world, entity, place.GetError().Message);
	if (ground)
		return Json::MakeObject({{"Triangles", 2 * int64_t(ground->Cells().x) * ground->Cells().y}});
	Json remarks = Json::MakeArray();
	remarks.Append("its Terrain has no usable TerrainData, so it has no collision yet");
	return Json::MakeObject({{"Triangles", 0}, {"Remarks", std::move(remarks)}});
}

// What comes of a Convex or a Mesh, once all are there. It is worked out here already and kept, so a game that is
// played does not wait for it.
Result<Json> TellOfMeshes(Session& session, const World& world, Entity entity, const Collider& collider)
{
	if (const Entity falls = WhoMakesFall(world, entity);
		falls != Entity::None && collider.Shape == ColliderShape::Mesh)
		return NotSolid(world, entity,
			std::format("the RigidBody of \"{}\" is Dynamic, but the triangles of a Mesh cannot fall. Use Convex, with "
						"EachPart if the dents matter, or make the RigidBody Kinematic or Static",
				world.NameOf(falls)));
	std::vector<MeshSource> sources;
	MeshFinder(world).Find(entity, collider, sources);
	const ShownMeshes shown{session.Assets().Kept<SolidMeshes>(), sources};
	const Result<SolidShape> solid =
		Measure(collider, WorldMatrix(world, entity, session.Animations()), FindRules(world).Rules.IsFlat, &shown);
	if (!solid)
		return NotSolid(world, entity, solid.GetError().Message);
	size_t corners = solid->Points.size(), triangles = 0;
	Json remarks = Json::MakeArray();
	for (const PlacedMesh& mesh : solid->Meshes)
	{
		corners += mesh.Solid->Points.size();
		triangles += mesh.Solid->Triangles.size();
		if (!mesh.Solid->Remark.empty())
			remarks.Append(mesh.Solid->Remark);
	}
	Json out = collider.Shape == ColliderShape::Convex ? Json::MakeObject({{"Corners", corners}})
													   : Json::MakeObject({{"Triangles", triangles}});
	if (!remarks.AsArray().empty())
		out.Set("Remarks", std::move(remarks));
	return out;
}

Result<Json> FitAll(Session& session, EditContext& edit, const FitArguments& arguments)
{
	std::vector<std::pair<Entity, Collider>> fitted;
	{
		const World& world = edit.Scene();
		const RenderScene scene = GatherScene(world, session.Animations());
		std::unordered_set<Entity> showing;
		for (const RenderThing& thing : scene.Things)
			showing.insert(thing.Source);
		for (const RenderFlat& flat : scene.Flats)
			showing.insert(flat.Source);
		for (const RenderTerrain& terrain : scene.Terrains)
			showing.insert(terrain.Source);
		const auto fit = [&](Entity entity, const std::vector<Entity>& parts, ColliderShape shape) -> Result<void>
		{
			Result<Collider> collider = Fit(session, world, scene, entity, parts, shape);
			session.Assets().CloseFiles();
			if (!collider)
				return collider.GetError();
			fitted.emplace_back(entity, collider.Take());
			return {};
		};
		const auto shapeFor = [&](Entity entity)
		{ return ShapeFor(world, entity, world.TryGet<Collider>(entity), arguments.Shape); };
		for (const EntityId id : arguments.Entities)
		{
			const Result<Entity> entity = edit.Find(id);
			if (!entity)
				return entity.GetError();
			const std::vector<Entity> own = OwnOf(world, *entity);
			if (!arguments.EachPart)
			{
				if (const Result<void> good = fit(*entity, own, shapeFor(*entity)); !good)
					return good.GetError();
				continue;
			}
			const size_t before = fitted.size();
			for (const Entity part : own)
			{
				if (!showing.contains(part))
					continue;
				// Ground is of no other shape, whatever the things on it get, and whatever it had.
				const ColliderShape shape = world.Has<Terrain>(part) ? ColliderShape::Terrain : shapeFor(part);
				if (const Result<void> good = fit(part, {part}, shape); !good)
					return good.GetError();
			}
			if (fitted.size() == before)
				return Error{std::format("\"{}\" has no visible parts", world.NameOf(*entity))};
		}
	}
	for (const auto& [entity, collider] : fitted)
		edit.SetComponent(entity, collider);
	Json out = Json::MakeArray();
	for (const auto& [entity, collider] : fitted)
	{
		Json one = Json::MakeObject({{"Entity", edit.Scene().IdOf(entity).ToText()}, {"Collider", ToJson(collider)}});
		const bool isGround = collider.Shape == ColliderShape::Terrain;
		if (isGround || IsOfMeshes(collider.Shape))
		{
			Result<Json> told = isGround ? TellOfGround(session, edit.Scene(), entity, collider)
										 : TellOfMeshes(session, edit.Scene(), entity, collider);
			session.Assets().CloseFiles();
			if (!told)
				return told.GetError();
			one.Set("Solid", told.Take());
		}
		out.Append(std::move(one));
	}
	return Json::MakeObject({{"Entities", std::move(out)}});
}

} // namespace

void AddPhysicsCommands(CommandRegistry& commands, Session& session)
{
	commands.AddEdit<FitArguments>(
		{"Collider.Fit", "Fit collider",
			"Makes entities solid: adds a Collider of the size of their visible parts, including all children, or "
			"resizes the existing one. The empty areas of a sprite are ignored. To fall, an entity also needs a "
			"RigidBody. Box, Sphere and Capsule are best for simple shapes. A model with many parts that does not move "
			"becomes solid as a whole with the Shape Mesh on its top entity; to fall it needs Convex. "
			"Render.Screenshot with Colliders shows them."},
		[&](EditContext& edit, const FitArguments& arguments) { return FitAll(session, edit, arguments); });
	commands.AddQuery<RayArguments>(
		{"Physics.CastRay", "Cast ray",
			"Returns the first solid object on the straight line between two positions: the Entity with its RigidBody "
			"or Character, or null if there is none, the Collider if that is on another entity, and the position of "
			"the hit. Objects that the ray starts in are ignored. Uses the game while it is running, otherwise the "
			"scene."},
		[&](const RayArguments& arguments) { return CastRay(session, arguments); });
	commands.AddQuery<OverlapArguments>(
		{"Physics.Overlap", "Overlap box",
			"Returns the solid objects that are in a box or overlap it, for example to test whether there is enough "
			"space for something. Uses the game while it is running, otherwise the scene."},
		[&](const OverlapArguments& arguments) { return FindInBox(session, arguments); });
	commands.AddQuery<ReadArguments>(
		{"Physics.Read", "Read physics",
			"Returns the state of a body or a character in the game: its velocity, whether it is asleep or on the "
			"ground, and what it touched in the last step. A Normal points from the other object toward it. For a "
			"Joint: how far it has moved, what it connects, its force, and the reason if it does not hold anything. "
			"Without an Entity: the total numbers, and the joints that broke in the last step."},
		[&](const ReadArguments& arguments) { return ReadPhysics(session, arguments); });
}

} // namespace Engine::Editor
