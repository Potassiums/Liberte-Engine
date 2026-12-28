#include "Engine/Physics/PhysicsComponents.h"

#include "Engine/Math/Outline.h"
#include "Engine/Physics/RagdollValues.h"
#include "Engine/Reflect/Value.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine
{

void Describe(EnumBuilder<ColliderShape>& type)
{
	type.Name("ColliderShape");
	type.Value("Box", ColliderShape::Box, "Uses the Size: a rectangle in a flat scene");
	type.Value("Sphere", ColliderShape::Sphere, "Uses the Radius: a circle in a flat scene");
	type.Value("Capsule", ColliderShape::Capsule, "Vertical, with round ends: uses the Radius and the Height");
	type.Value("Polygon", ColliderShape::Polygon, "Uses the Points, in the entity's XY plane");
	type.Value("Tiles", ColliderShape::Tiles,
		"All tiles of the TileMap on the same entity. Tiles with a shape in TileShapes of the texture's Sheet use that "
		"shape; put tiles that are visible but not solid into another map");
	type.Value("Convex", ColliderShape::Convex,
		"The convex hull of a mesh, as if it were tightly wrapped: for falling objects without a simpler shape. If "
		"dents or holes matter, use several colliders below one body");
	type.Value("Mesh", ColliderShape::Mesh,
		"The exact triangles of a mesh, solid from their visible side: for levels, landscapes and everything that does "
		"not move. Its body has to be Kinematic or Static");
	type.Value("Terrain", ColliderShape::Terrain,
		"The ground of the Terrain on the same entity, solid from above. The friction comes from the Terrain's layers. "
		"Its body has to be Kinematic or Static");
}

void Describe(StructBuilder<Collider>& type)
{
	type.Name("Collider")
		.Note(
			"Makes the entity solid. It belongs to the RigidBody on the same entity or on a parent; without one it is "
			"part of the static world. Collider.Fit fits it to the visible parts of the entity");
	type.Field("Shape", &Collider::Shape);
	type.Field("Center", &Collider::Center,
		{.Note = "Relative to the entity", .Unit = "m", .GoesWith = "Shape: Box, Sphere, Capsule, Polygon"});
	type.Field("Size", &Collider::Size,
		{.Note = "The full size of a Box. A Polygon and Tiles only use Z, as their thickness. Z is ignored in a flat "
				 "scene",
			.Unit = "m",
			.Min = 0.001,
			.GoesWith = "Shape: Box, Polygon, Tiles"});
	type.Field("Radius", &Collider::Radius, {.Unit = "m", .Min = 0.001, .GoesWith = "Shape: Sphere, Capsule"});
	type.Field("Height", &Collider::Height,
		{.Note = "Along Y, including the round ends. Less than twice the Radius makes it a Sphere",
			.Unit = "m",
			.Min = 0.001,
			.GoesWith = "Shape: Capsule"});
	type.Field("Points", &Collider::Points,
		{.Note = "The corners in order, 3 to 32, which have to form a convex shape. For other shapes use several "
				 "colliders on entities below the body",
			.Unit = "m",
			.GoesWith = "Shape: Polygon"});
	type.Field("Mesh", &Collider::Mesh,
		{.Note = "The mesh it is made from: a simple mesh can replace a detailed one. Null: the visible meshes of the "
				 "entity and of all entities below it that have no Collider, RigidBody or Character of their own, so "
				 "that one collider makes a whole model solid. Skinned meshes are left out",
			.AssetKind = "Mesh",
			.GoesWith = "Shape: Convex, Mesh"});
	type.Field("Friction", &Collider::Friction,
		{.Note = "0: like ice, 1: like rubber. For two objects in contact, the square root of the product is used",
			.Min = 0,
			.Max = 10,
			.GoesWith = "Shape: Box, Sphere, Capsule, Polygon, Tiles, Convex, Mesh"});
	type.Field("Bounce", &Collider::Bounce,
		{.Note =
				"0: no bounce, 1: bounces back at the same speed. For two objects in contact, the larger value is used",
			.Min = 0,
			.Max = 1});
	type.Field("IsTrigger", &Collider::IsTrigger,
		{.Note = "It does not block anything, and only reports the objects in it: for coins, doors and the ends of "
				 "levels. A Mesh only reports what touches its triangles, not what is inside, and a Terrain cannot be "
				 "a trigger"});
	type.Field("IsOneWay", &Collider::IsOneWay,
		{.Note = "It is only solid from above, in the direction of its Y: for platforms that can be jumped onto from "
				 "below"});
	type.Field("Layer", &Collider::Layer,
		{.Note = "One of the project's CollisionLayers, which define what collides with what. Empty: it collides with "
				 "everything"});
	type.Check(
		[](const Collider& collider) -> Result<void>
		{
			if (collider.Shape != ColliderShape::Polygon)
				return {};
			if (const Result<void> good = CheckOutline(collider.Points); !good)
				return Error{std::format("the Polygon {}", good.GetError().Message)};
			return {};
		});
}

void Describe(EnumBuilder<BodyKind>& type)
{
	type.Name("BodyKind");
	type.Value("Dynamic", BodyKind::Dynamic, "Falls, is pushed and pushes others");
	type.Value("Kinematic", BodyKind::Kinematic,
		"Is only moved by its Velocity, an animation or a script, and nothing stops it: for elevators and doors");
	type.Value("Static", BodyKind::Static, "Does not move");
}

void Describe(StructBuilder<RigidBody>& type)
{
	type.Name("RigidBody")
		.FormerName("Body")
		.Note("Lets physics move the entity, together with all Colliders on it and below it. In a flat "
			  "scene it moves in the XY plane and only rotates around Z");
	type.Field("Kind", &RigidBody::Kind);
	type.Field("Mass", &RigidBody::Mass, {.Unit = "kg", .Min = 0.001, .Max = 1e6});
	type.Field("GravityScale", &RigidBody::GravityScale, {.Note = "0: it floats, negative: it rises"});
	type.Field("Damping", &RigidBody::Damping,
		{.Note = "Slows down all movement, like air resistance. 0: none", .Min = 0, .Max = 100});
	type.Field("AngularDamping", &RigidBody::AngularDamping, {.Note = "Slows down all rotation", .Min = 0, .Max = 100});
	type.Field("CanRotate", &RigidBody::CanRotate,
		{.Note = "False: it never rotates, whatever hits it", .FormerName = "CanTurn"});
	type.Field("ContinuousCollision", &RigidBody::ContinuousCollision,
		{.Note = "For bullets: it also collides with objects that are thinner than the distance it moves in one step. "
				 "Costs more",
			.FormerName = "IsFast"});
	type.Field("Velocity", &RigidBody::Velocity,
		{.Note = "The velocity at the start, and the current one in a game", .Unit = "m/s"});
	type.Field("AngularVelocity", &RigidBody::AngularVelocity,
		{.Note = "The rotation around each axis of the world. In a flat scene only Z is used", .Unit = "degrees/s"});
}

void Describe(StructBuilder<Character>& type)
{
	type.Name("Character")
		.Note("A character that is controlled by its Velocity: it walks, climbs steps, slides along walls, rides on "
			  "moving ground and never falls over. Its shape is the Collider on the same entity, a Box, Sphere or "
			  "Capsule. It does not need a RigidBody");
	type.Field("Velocity", &Character::Velocity,
		{.Note = "The velocity relative to the ground it stands on. A script sets X to walk and, when it is on the "
				 "ground, Y to jump; gravity and obstacles change it",
			.Unit = "m/s"});
	type.Field("GravityScale", &Character::GravityScale, {.Note = "0: it floats"});
	type.Field("MaxSlope", &Character::MaxSlope,
		{.Note = "It slides down steeper slopes", .Unit = "degrees", .Min = 0, .Max = 89});
	type.Field("StepHeight", &Character::StepHeight,
		{.Note = "It climbs steps of up to this height without jumping", .Unit = "m", .Min = 0});
	type.Field(
		"Mass", &Character::Mass, {.Note = "The weight on whatever it stands on", .Unit = "kg", .Min = 0, .Max = 1e6});
	type.Field("Strength", &Character::Strength,
		{.Note = "The force with which it pushes bodies in its way. 0: it treats them like walls",
			.Unit = "N",
			.Min = 0});
}

void Describe(StructBuilder<RagdollChange>& type)
{
	type.Name("RagdollChange").Note("A changed part of a Ragdoll. Ragdoll.SetPart writes these");
	type.Field("Joint", &RagdollChange::Joint, {.Note = "A joint of its skeleton", .IsRequired = true});
	type.Field("Values", &RagdollChange::Values,
		{.Note = "The values of the part that differ from what was found, by their names in Ragdoll.Read: "
				 "{\"Radius\": 0.06}"});
	type.Check(
		[](const RagdollChange& change) -> Result<void>
		{
			RagdollPartValues values;
			return change.Values.IsNull()
					   ? Result<void>()
					   : SetFields(TypeOf<RagdollPartValues>(), &values, change.Values, change.Joint);
		});
}

void Describe(StructBuilder<Ragdoll>& type)
{
	type.Name("Ragdoll").Note(
		"Lets a character fall down as a physical body. It belongs on the same entity as the Animator: while it IsOn, "
		"physics moves the joints of the skeleton, starting from their present pose and velocity. It finds the parts "
		"of the body and how far they bend by itself, and Ragdoll.Read returns them. The entity stays where it is. "
		"Meanwhile the nearest Character or RigidBody, on it or on a parent, does not move and is not solid");
	type.Field("IsOn", &Ragdoll::IsOn, {.Note = "On: it falls. Off: the Animator moves it"});
	type.Field("Mass", &Ragdoll::Mass,
		{.Note = "The total mass, divided among its parts by their size. It is used when it starts to fall",
			.Unit = "kg",
			.Min = 0.01,
			.Max = 1e6});
	type.Field("Friction", &Ragdoll::Friction,
		{.Note = "0 is as slippery as ice. The values of the two objects that touch are combined",
			.Min = 0,
			.Max = 10});
	type.Field("Damping", &Ragdoll::Damping,
		{.Note = "Slows its parts down everywhere, like air. 0: not at all", .Min = 0, .Max = 100});
	type.Field("Stiffness", &Ragdoll::Stiffness,
		{.Note = "How hard its joints are to bend. 0: limp. 1: they can just hold the weight of what is attached to "
				 "them",
			.Min = 0,
			.Max = 100});
	type.Field("Layer", &Ragdoll::Layer,
		{.Note = "One of the project's CollisionLayers, for all its parts. Empty: it collides with everything"});
	type.Field("HitLayer", &Ragdoll::HitLayer,
		{.Note = "One of the project's CollisionLayers, in which rays and shapes hit its parts even while it stands, "
				 "where the Animator has them. So a shot knows whether it hit the head. They block nothing, and an "
				 "object held in a hand is not part of them. Empty: only its Collider is hit"});
	type.Field("Parts", &Ragdoll::Parts,
		{.Note = "The parts that differ from what was found. Changes take effect with the next fall or shot",
			.KeyedBy = "Joint",
			.IsSet = true});
}

void Describe(EnumBuilder<JointKind>& type)
{
	type.Name("JointKind");
	type.Value("Fixed", JointKind::Fixed, "Connects the two rigidly until it breaks");
	type.Value("Hinge", JointKind::Hinge, "Rotates around the Axis: for doors, wheels and planks of a bridge");
	type.Value(
		"Slider", JointKind::Slider, "Moves along the Axis without rotating: for elevators, drawers and pistons");
	type.Value("Ball", JointKind::Ball, "Rotates freely around the Position: for chains, lamps and trailers");
	type.Value("Distance", JointKind::Distance,
		"Keeps the distance between the Position and the ConnectedAnchor at the start of the game, like a rod. With "
		"HasLimits a rope, with a Frequency a spring");
}

void Describe(EnumBuilder<JointMotor>& type)
{
	type.Name("JointMotor");
	type.Value("Off", JointMotor::Off, "Moves freely");
	type.Value("Speed", JointMotor::Speed, "Keeps the Speed. With a Speed of 0 it is a brake");
	type.Value("Target", JointMotor::Target, "Moves to the Target and stays there");
}

void Describe(StructBuilder<Joint>& type)
{
	type.Name("Joint").Note(
		"Connects the RigidBody on this entity, or on its nearest parent, to another body or to the world. For several "
		"joints on one body, add them to entities below it. The positions of the two at the start of the game count as "
		"0, so place them as they belong together. In a flat scene it works in the XY plane");
	type.Field("Kind", &Joint::Kind);
	type.Field("ConnectedBody", &Joint::ConnectedBody,
		{.Note =
				"What it is connected to: an entity with a RigidBody, or below one, or with only a Collider. Null: the "
				"world",
			.FormerName = "Other"});
	type.Field("Position", &Joint::Position,
		{.Note = "The position of the joint relative to its entity: at the edge of a door, in the center of a wheel",
			.Unit = "m"});
	type.Field("Axis", &Joint::Axis,
		{.Note = "The axis that a Hinge rotates around or a Slider moves along, or the center of the cone of a Ball, "
				 "relative to its entity. In a flat scene a Hinge always rotates around Z, counterclockwise, or "
				 "clockwise if the Z of its Axis is negative",
			.GoesWith = "Kind: Hinge, Slider, Ball"});
	type.Field("ConnectedAnchor", &Joint::ConnectedAnchor,
		{.Note = "Its other end, relative to the ConnectedBody or, without one, in the world",
			.Unit = "m",
			.GoesWith = "Kind: Distance",
			.FormerName = "OtherPosition"});
	type.Field("HasLimits", &Joint::HasLimits,
		{.Note = "It only moves between Min and Max", .GoesWith = "Kind: Hinge, Slider, Ball, Distance"});
	type.Field("Min", &Joint::Min,
		{.Note = "In degrees, or in meters for a Slider and a Distance. 0 or less, for a Distance 0 or more",
			.GoesWith = "Kind: Hinge, Slider, Distance; HasLimits: true",
			.FormerName = "Least"});
	type.Field("Max", &Joint::Max,
		{.Note = "In degrees, or in meters for a Slider and a Distance. For a Ball the maximum angle from its Axis. "
				 "For a Distance 0 means the distance at the start of the game: a rope that is just taut",
			.GoesWith = "Kind: Hinge, Slider, Ball, Distance; HasLimits: true",
			.FormerName = "Most"});
	type.Field("Frequency", &Joint::Frequency,
		{.Note = "0: its limits, or the length of a Distance, are hard. More: they are springs with this many "
				 "oscillations per second. 1 is soft, 5 firm. A Slider with limits of 0 and 0 is the suspension of a "
				 "wheel",
			.Unit = "Hz",
			.Min = 0,
			.Max = 30,
			.GoesWith = "Kind: Hinge, Slider, Distance"});
	type.Field("Damping", &Joint::Damping,
		{.Note = "The damping of that spring. 0: it oscillates forever, 1: it returns without oscillating",
			.Min = 0,
			.Max = 10,
			.GoesWith = "Kind: Hinge, Slider, Distance"});
	type.Field("Motor", &Joint::Motor, {.GoesWith = "Kind: Hinge, Slider"});
	type.Field("Speed", &Joint::Speed,
		{.Note = "In degrees/s, or in m/s for a Slider. Negative: the other direction. With a Target the maximum speed "
				 "toward it; 0: as fast as possible",
			.GoesWith = "Kind: Hinge, Slider; Motor: Speed, Target"});
	type.Field("Target", &Joint::Target,
		{.Note = "In degrees, or in meters for a Slider. A script can change it to open a door or call an elevator",
			.GoesWith = "Kind: Hinge, Slider; Motor: Target"});
	type.Field("Strength", &Joint::Strength,
		{.Note = "The maximum strength of the motor, in N m, or in N for a Slider. Lifting needs more than 10 N for "
				 "each kg",
			.Min = 0,
			.Max = 1e9,
			.GoesWith = "Kind: Hinge, Slider; Motor: Speed, Target"});
	type.Field("BreakForce", &Joint::BreakForce,
		{.Note = "The joint breaks when the force on it exceeds this. 0: never. Physics.Read returns the current force "
				 "in a game",
			.Unit = "N",
			.Min = 0});
	type.Field("BreakTorque", &Joint::BreakTorque,
		{.Note = "The same for torque, which bends or twists it. 0: never",
			.Unit = "N m",
			.Min = 0,
			.GoesWith = "Kind: Fixed, Hinge, Slider, Ball"});
	type.Field("EnableCollision", &Joint::EnableCollision,
		{.Note = "True: the two collide with each other. False: they pass through each other, such as a door and its "
				 "frame",
			.FormerName = "Collides"});
	type.Check(CheckJoint);
}

Result<void> CheckJoint(const Joint& joint)
{
	const auto isNumber = [](float value) { return std::isfinite(value); };
	const auto isPlace = [](const vec3& value) { return glm::all(glm::lessThanEqual(glm::abs(value), vec3(1e5f))); };
	if (!isPlace(joint.Position) || !isPlace(joint.ConnectedAnchor) || !isPlace(joint.Axis))
		return Error{"its Position, Axis and ConnectedAnchor have to be numbers within 100 km"};
	for (const float value : {joint.Min, joint.Max, joint.Speed, joint.Target})
		if (!isNumber(value))
			return Error{"Min, Max, Speed and Target have to be numbers"};
	for (const float value : {joint.Frequency, joint.Damping, joint.Strength, joint.BreakForce, joint.BreakTorque})
		if (!isNumber(value) || value < 0)
			return Error{"Frequency, Damping, Strength, BreakForce and BreakTorque cannot be negative"};
	const bool hasAxis = joint.Kind != JointKind::Fixed && joint.Kind != JointKind::Distance;
	if (hasAxis && glm::length(joint.Axis) < 1e-6f)
		return Error{"the Axis has no length"};
	if (!joint.HasLimits || joint.Kind == JointKind::Fixed)
		return {};
	if (joint.Kind == JointKind::Distance)
	{
		if (joint.Min < 0 || joint.Max < 0)
			return Error{"Min and Max of a Distance cannot be negative"};
		if (joint.Max > 0 && joint.Min > joint.Max)
			return Error{"the Min distance is larger than the Max"};
		return {};
	}
	if ((joint.Min > 0 && joint.Kind != JointKind::Ball) || joint.Max < 0)
		return Error{"Min has to be 0 or less and Max 0 or more, because 0 is the position of the two at the start "
					 "of the game"};
	return {};
}

void Describe(StructBuilder<PhysicsRules>& type)
{
	type.Name("PhysicsRules")
		.Note("The physics settings of this scene. Only one is needed; without one, the gravity of the earth is used");
	type.Field("Gravity", &PhysicsRules::Gravity, {.Note = "0, 0, 0 for a top-down game", .Unit = "m/s²"});
	type.Field("IsFlat", &PhysicsRules::IsFlat,
		{.Note = "For a 2D game. Everything collides in the XY plane at Z = 0, regardless of its Z, and only rotates "
				 "around Z"});
}

void Describe(StructBuilder<CollisionLayer>& type)
{
	type.Name("CollisionLayer");
	type.Field("Name", &CollisionLayer::Name, {.Note = "The name that Collider.Layer uses", .IsRequired = true});
	type.Field("Ignores", &CollisionLayer::Ignores,
		{.Note = "The names of the layers that it does not collide with, which can include its own. It is enough if "
				 "one of the two layers lists the other"});
}

Result<void> CheckLayers(const std::vector<CollisionLayer>& layers)
{
	if (layers.size() > CollisionLayer::Most)
		return Error{
			std::format("there can be at most {} CollisionLayers, not {}", CollisionLayer::Most, layers.size())};
	for (size_t i = 0; i < layers.size(); i++)
	{
		if (layers[i].Name.empty())
			return Error{std::format("CollisionLayers[{}] needs a Name", i)};
		if (std::ranges::find(layers.begin(), layers.begin() + static_cast<std::ptrdiff_t>(i), layers[i].Name,
				&CollisionLayer::Name) != layers.begin() + static_cast<std::ptrdiff_t>(i))
			return Error{std::format("two CollisionLayers have the name \"{}\"", layers[i].Name)};
		for (const std::string& name : layers[i].Ignores)
			if (std::ranges::find(layers, name, &CollisionLayer::Name) == layers.end())
				return Error{std::format(
					"the CollisionLayer \"{}\" ignores \"{}\", which does not exist", layers[i].Name, name)};
	}
	return {};
}

} // namespace Engine
