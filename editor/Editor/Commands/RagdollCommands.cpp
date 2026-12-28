#include "Editor/Commands/RagdollCommands.h"

#include "Editor/Commands/EditContext.h"
#include "Editor/Commands/RagdollEdit.h"
#include "Editor/Session.h"
#include "Editor/View/RagdollFigure.h"
#include "Engine/Game/Simulation.h"

#include <algorithm>
#include <format>

namespace Engine::Editor
{

namespace
{

struct RagdollArguments
{
	EntityId Entity;
};
void Describe(StructBuilder<RagdollArguments>& type)
{
	type.Name("RagdollArguments");
	type.Field("Entity", &RagdollArguments::Entity,
		{.Note = "The entity with the Animator. It does not need a Ragdoll yet: the result shows what one would find",
			.IsRequired = true});
}

struct SetPartArguments
{
	EntityId Entity;
	std::string Joint;
	Json Values;
	bool BothSides = false;
};
void Describe(StructBuilder<SetPartArguments>& type)
{
	type.Name("SetPartArguments");
	type.Field("Entity", &SetPartArguments::Entity, {.Note = "The entity with the Ragdoll", .IsRequired = true});
	type.Field("Joint", &SetPartArguments::Joint,
		{.Note = "The joint of its skeleton that belongs to the part", .IsRequired = true});
	type.Field("Values", &SetPartArguments::Values,
		{.Note = "The new values, by their names in Ragdoll.Read: {\"Radius\": 0.06, \"Position.y\": 0.1}. "
				 "{\"IsPart\": false} makes it move with its parent part",
			.IsRequired = true});
	type.Field("BothSides", &SetPartArguments::BothSides,
		{.Note = "Also changes the part on the other side of the body, mirrored: LeftArm and RightArm"});
}

struct ResetPartArguments
{
	EntityId Entity;
	std::string Joint;
	std::vector<std::string> Values;
	bool BothSides = false;
};
void Describe(StructBuilder<ResetPartArguments>& type)
{
	type.Name("ResetPartArguments");
	type.Field("Entity", &ResetPartArguments::Entity, {.Note = "The entity with the Ragdoll", .IsRequired = true});
	type.Field("Joint", &ResetPartArguments::Joint, {.Note = "Which part. Empty: all parts"});
	type.Field("Values", &ResetPartArguments::Values,
		{.Note = "Which of its values: [\"Radius\"]. Empty: all that were changed"});
	type.Field(
		"BothSides", &ResetPartArguments::BothSides, {.Note = "Also resets the part on the other side of the body"});
}

Error CannotFall(const World& world, Entity entity, const Error& why)
{
	return Error{std::format("\"{}\" cannot fall as a Ragdoll: {}", world.NameOf(entity), why.Message)};
}

// By the names of RagdollPartValues, so that what is read here can be set.
Json TellPart(const RagdollShape& shape, size_t number)
{
	const auto nameOf = [&](const RagdollPart& part) -> const std::string&
	{ return shape.Bones->Joints[static_cast<size_t>(part.Joint)].Name; };
	const RagdollPart& part = shape.Parts[number];
	Json out = Json::MakeObject({{"Joint", nameOf(part)},
		{"Parent", part.Parent < 0 ? Json() : Json(nameOf(shape.Parts[static_cast<size_t>(part.Parent)]))}});
	const RagdollPartValues values = ValuesOf(part);
	const Type& type = TypeOf<RagdollPartValues>();
	for (const Field& field : type.Fields)
		if (field.Name != "IsPart" && Counts(type, field, &values) && (part.Parent >= 0 || !IsBend(field.Name)))
			out.Set(field.Name, ToJson(*field.ValueType, reinterpret_cast<const std::byte*>(&values) + field.Offset));
	return out;
}

// What was found in place of all that is changed of the part.
Json TellFound(const RagdollShape& shape, size_t number, const RagdollChange& change)
{
	Json out = Json::MakeObject();
	const Type& type = TypeOf<RagdollPartValues>();
	for (const std::string& name : ChangedFields(change))
	{
		const Field& field = *type.FindField(name);
		out.Set(
			name, ToJson(*field.ValueType, reinterpret_cast<const std::byte*>(&shape.Found[number]) + field.Offset));
	}
	return out;
}

Result<Json> ReadRagdoll(Session& session, const RagdollArguments& arguments)
{
	const World& world = session.Game() ? session.Game()->Content() : session.Scene();
	const Entity entity = world.Find(arguments.Entity);
	if (entity == Entity::None)
		return Error{std::format("there is no entity with the id {}", arguments.Entity.ToText())};
	const Result<RagdollFigure> figure = FindRagdollFigure(world, session.Assets(), session.Animations(), entity);
	session.Assets().CloseFiles();
	if (!figure)
		return CannotFall(world, entity, figure.GetError());

	const Ragdoll* own = world.TryGet<Ragdoll>(entity);
	const Ragdoll ragdoll = own ? *own : Ragdoll();
	const RagdollShape& shape = *figure->Shape;
	Json parts = Json::MakeArray(), leftOut = Json::MakeArray(), unknown = Json::MakeArray();
	for (size_t i = 0; i < shape.Parts.size(); i++)
	{
		Json one = TellPart(shape, i);
		one.Set("Mass", ragdoll.Mass * shape.Parts[i].Share);
		one.Set("JointAt", ToJson(figure->Stands[i].Position));
		const auto change = std::ranges::find(ragdoll.Parts, figure->NameOf(i), &RagdollChange::Joint);
		if (change != ragdoll.Parts.end())
			one.Set("Found", TellFound(shape, i, *change));
		parts.Append(std::move(one));
	}
	for (const RagdollChange& change : ragdoll.Parts)
		if (shape.Bones->Find(change.Joint) < 0)
			unknown.Append(change.Joint);
		else if (shape.Find(change.Joint) < 0)
			leftOut.Append(change.Joint);
	Json out = Json::MakeObject({{"HasRagdoll", own != nullptr}, {"IsOn", ragdoll.IsOn}, {"IsAsleep", ragdoll.IsAsleep},
		{"Scale", figure->Stands[0].Scale.x}});
	Entity still = entity;
	while (still != Entity::None && !world.Has<Character>(still) && !world.Has<RigidBody>(still) &&
		   !world.Has<Collider>(still))
		still = world.ParentOf(still);
	out.Set("StandsStill", still == Entity::None ? Json()
												 : Json::MakeObject({{"Entity", world.IdOf(still).ToText()},
													   {"Name", world.NameOf(still)}}));
	out.Set("Parts", std::move(parts));
	if (!leftOut.AsArray().empty())
		out.Set("LeftOut", std::move(leftOut));
	if (!unknown.AsArray().empty())
		out.Set("UnknownJoints", std::move(unknown));
	return out;
}

// Changes what the Ragdoll of the entity says of its parts, and tells what became of those that are different now.
Result<Json> EditParts(
	Session& session, EditContext& edit, EntityId id, const std::function<Result<void>(RagdollEdit&)>& change)
{
	const Result<Entity> entity = edit.Find(id);
	if (!entity)
		return entity.GetError();
	const World& world = edit.Scene();
	const Ragdoll* own = world.TryGet<Ragdoll>(*entity);
	if (!own)
		return Error{std::format(
			"\"{}\" has no Ragdoll whose parts could be changed. Component.Add gives it one", world.NameOf(*entity))};
	Result<RagdollEdit> parts = RagdollEdit::Begin(own->Parts,
		[&](const std::vector<RagdollChange>& changes) -> Result<std::shared_ptr<const RagdollShape>>
		{
			const Result<RagdollFigure> figure =
				FindRagdollFigure(world, session.Assets(), session.Animations(), *entity, &changes);
			return figure ? Result<std::shared_ptr<const RagdollShape>>(figure->Shape)
						  : CannotFall(world, *entity, figure.GetError());
		});
	const Result<void> good = parts ? change(*parts) : parts.GetError();
	session.Assets().CloseFiles();
	if (!good)
		return good.GetError();

	Ragdoll ragdoll = *own;
	Json out = Json::MakeArray();
	const auto wasOf = [&](const std::string& joint)
	{
		const auto was = std::ranges::find(own->Parts, joint, &RagdollChange::Joint);
		return was == own->Parts.end() ? Json::MakeObject() : was->Values;
	};
	std::vector<std::string> joints;
	for (const auto* list : {&own->Parts, &parts->Changes()})
		for (const RagdollChange& each : *list)
			if (std::ranges::find(joints, each.Joint) == joints.end())
				joints.push_back(each.Joint);
	for (const std::string& joint : joints)
	{
		const auto now = std::ranges::find(parts->Changes(), joint, &RagdollChange::Joint);
		const bool isChanged = now != parts->Changes().end();
		if ((isChanged ? now->Values : Json::MakeObject()) == wasOf(joint))
			continue;
		const int number = parts->Shape().Find(joint);
		Json one = number < 0 ? Json::MakeObject({{"Joint", joint}, {"IsPart", false}})
							  : TellPart(parts->Shape(), static_cast<size_t>(number));
		if (number >= 0 && isChanged)
			one.Set("Found", TellFound(parts->Shape(), static_cast<size_t>(number), *now));
		out.Append(std::move(one));
	}
	if (!out.AsArray().empty())
	{
		ragdoll.Parts = parts->Changes();
		edit.SetComponent(*entity, ragdoll);
	}
	return Json::MakeObject({{"Parts", std::move(out)}});
}

} // namespace

void AddRagdollCommands(CommandRegistry& commands, Session& session)
{
	commands.AddQuery<RagdollArguments>(
		{"Ragdoll.Read", "Read ragdoll",
			"Returns what a character with an Animator consists of when it falls: its Parts, each with the Joint that "
			"it moves, its Parent, the Place in the body that its name stands for, its shape, its Share of the Mass, "
			"how far it bends in degrees, and JointAt, the present position of its joint in the world. Lengths are "
			"without the Scale of the character, as Ragdoll.SetPart takes them. For a part that was changed, Found "
			"has the values that were found. LeftOut lists the joints that were set to move with their parent part. "
			"StandsStill is the entity that does not move and is not solid meanwhile. If a part is not as it should "
			"be, change it with Ragdoll.SetPart. If many are not, the names of the joints do not say what they are, "
			"or the meshes do not follow them. Render.Screenshot with Colliders shows the parts in green and how far "
			"they bend in blue. To see it fall, set IsOn before Play.Start, or with Script.Run while the game is "
			"running."},
		[&](const RagdollArguments& arguments) { return ReadRagdoll(session, arguments); });
	commands.AddEdit<SetPartArguments>(
		{"Ragdoll.SetPart", "Change ragdoll part",
			"Changes a part of a Ragdoll that was not found as it should be. Only the differences are saved. The rest "
			"is found again whenever the model changes. Set the Place first, because it determines how the part "
			"bends. Returns the parts that have changed."},
		[&](EditContext& edit, const SetPartArguments& arguments)
		{
			return EditParts(session, edit, arguments.Entity,
				[&](RagdollEdit& parts) { return parts.Set(arguments.Joint, arguments.Values, arguments.BothSides); });
		});
	commands.AddEdit<ResetPartArguments>(
		{"Ragdoll.ResetPart", "Reset ragdoll part",
			"Resets a part of a Ragdoll, or only some of its Values, to what was found. Without a Joint: all parts. "
			"Also removes changes to joints that the skeleton does not have. Returns the parts that have changed."},
		[&](EditContext& edit, const ResetPartArguments& arguments)
		{
			return EditParts(session, edit, arguments.Entity,
				[&](RagdollEdit& parts)
				{
					return arguments.Joint.empty()
							   ? parts.ResetAll(arguments.Values)
							   : parts.Reset(arguments.Joint, arguments.Values, arguments.BothSides);
				});
		});
}

} // namespace Engine::Editor
