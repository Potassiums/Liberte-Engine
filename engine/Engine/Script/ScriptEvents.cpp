#include "Engine/Script/ScriptEvents.h"

#include "Engine/World/World.h"

namespace Engine
{

void Describe(StructBuilder<ScriptTouch>& type)
{
	type.Name("Touch").Note("A contact between two objects, seen from the one whose script is called");
	type.Field("Other", &ScriptTouch::Other, {.Note = "nil if it no longer exists"});
	type.Field(
		"Part", &ScriptTouch::Part, {.Note = "The entity with the Collider that is touched, if a body has several"});
	type.Field("OtherPart", &ScriptTouch::OtherPart, {.Note = "The same for the other object"});
	type.Field("IsTrigger", &ScriptTouch::IsTrigger, {.Note = "One of the two is a trigger, so nothing is blocked"});
	type.Field("Position", &ScriptTouch::Position, {.Note = "The position, in the world"});
	type.Field("Normal", &ScriptTouch::Normal, {.Note = "The normal of the other object's surface, toward this one"});
	type.Field("Speed", &ScriptTouch::Speed, {.Note = "The speed at which they met", .Unit = "m/s"});
	type.Field("Joint", &ScriptTouch::Joint,
		{.Note = "The joint of its skeleton, if it is a falling Ragdoll: \"Head\". Otherwise it is empty"});
	type.Field("OtherJoint", &ScriptTouch::OtherJoint, {.Note = "The same for the other object"});
}

ScriptTouch Tellable(const World& world, const Touch& touch)
{
	const auto id = [&](Entity entity) { return world.IsAlive(entity) ? world.IdOf(entity) : EntityId(); };
	return {id(touch.Other), id(touch.Part), id(touch.OtherPart), touch.IsTrigger, touch.Position, touch.Normal,
		touch.Speed, touch.Joint, touch.OtherJoint};
}

void Describe(StructBuilder<ScriptBreak>& type)
{
	type.Name("JointBreak").Note("A joint that broke because the force was too great");
	type.Field("Position", &ScriptBreak::Position, {.Note = "The position of the joint, in the world"});
	type.Field("Force", &ScriptBreak::Force, {.Note = "The force on the joint", .Unit = "N"});
	type.Field("Torque", &ScriptBreak::Torque, {.Unit = "N m"});
}

void Describe(StructBuilder<ScriptEvent>& type)
{
	type.Name("AnimationEvent").Note("An event from an animation clip");
	type.Field("Name", &ScriptEvent::Name, {.Note = "The event's name in the clip: \"Step\""});
	type.Field("Motion", &ScriptEvent::Motion, {.Note = "The motion or clip that contains it"});
}

void Describe(StructBuilder<ScriptLobby>& type)
{
	type.Name("Lobby").Note("A session that was found. All of this was written by other players");
	type.Field("Address", &ScriptLobby::Address, {.Note = "For Network.Join"});
	type.Field("Name", &ScriptLobby::Name, {.Note = "The host's name, as they entered it"});
	type.Field("Members", &ScriptLobby::Members, {.Note = "The number of players, including the host"});
	type.Field("Max", &ScriptLobby::Max, {.Note = "The maximum number of players", .FormerName = "Most"});
	type.Field("Data", &ScriptLobby::Data, {.Note = "Its texts by name, as given to Lobbies.Open"});
}

ScriptLobby Tellable(const Lobby& lobby)
{
	Json data = Json::MakeObject();
	for (const auto& [key, text] : lobby.Data)
		data.Set(key, text);
	return {lobby.Address, lobby.Name, lobby.Members, lobby.Max, std::move(data)};
}

void Describe(StructBuilder<ScriptFriend>& type)
{
	type.Name("Friend").Note("A friend of the player in a service such as Steam");
	type.Field("Id", &ScriptFriend::Id, {.Note = "For Lobbies.Invite"});
	type.Field("Name", &ScriptFriend::Name, {.Note = "Their name in the service"});
	type.Field("IsOnline", &ScriptFriend::IsOnline, {.Note = "Whether they would see an invitation now"});
	type.Field("IsPlaying", &ScriptFriend::IsPlaying, {.Note = "Whether they are playing this game"});
}

} // namespace Engine
