#include "Engine/Script/ScriptEvents.h"

#include "Engine/World/World.h"

namespace Engine
{

void Describe(StructBuilder<ScriptTouch>& type)
{
	type.Name("Touch").Note("Two things that touch, seen from the one whose script is told");
	type.Field("Other", &ScriptTouch::Other, {.Note = "Nil if it is gone already"});
	type.Field("Part", &ScriptTouch::Part, {.Note = "With the Collider that touches, if a body has several"});
	type.Field("OtherPart", &ScriptTouch::OtherPart, {.Note = "The same of the other one"});
	type.Field("IsTrigger", &ScriptTouch::IsTrigger, {.Note = "One of the two is a trigger, so nothing is stopped"});
	type.Field("Position", &ScriptTouch::Position, {.Note = "Where, in the world"});
	type.Field("Normal", &ScriptTouch::Normal, {.Note = "Of the other's surface, towards this one"});
	type.Field("Speed", &ScriptTouch::Speed, {.Note = "How fast they came together", .Unit = "m/s"});
	type.Field(
		"Joint", &ScriptTouch::Joint, {.Note = "Of its skeleton, if a Ragdoll falls: \"Head\". Otherwise it is empty"});
	type.Field("OtherJoint", &ScriptTouch::OtherJoint, {.Note = "The same of the other one"});
}

ScriptTouch Tellable(const World& world, const Touch& touch)
{
	const auto id = [&](Entity entity) { return world.IsAlive(entity) ? world.IdOf(entity) : EntityId(); };
	return {id(touch.Other), id(touch.Part), id(touch.OtherPart), touch.IsTrigger, touch.Position, touch.Normal,
		touch.Speed, touch.Joint, touch.OtherJoint};
}

void Describe(StructBuilder<ScriptBreak>& type)
{
	type.Name("JointBreak").Note("A joint that had to hold more than it can");
	type.Field("Position", &ScriptBreak::Position, {.Note = "Where it held, in the world"});
	type.Field("Force", &ScriptBreak::Force, {.Note = "What it had to hold", .Unit = "N"});
	type.Field("Torque", &ScriptBreak::Torque, {.Unit = "N m"});
}

void Describe(StructBuilder<ScriptEvent>& type)
{
	type.Name("AnimationEvent").Note("Something that a clip told while it was played");
	type.Field("Name", &ScriptEvent::Name, {.Note = "As the clip calls it: \"Step\""});
	type.Field("Motion", &ScriptEvent::Motion, {.Note = "Which motion or clip it was"});
}

void Describe(StructBuilder<ScriptLobby>& type)
{
	type.Name("Lobby").Note("A session that was found. Others wrote all of this");
	type.Field("Address", &ScriptLobby::Address, {.Note = "For Network.Join"});
	type.Field("Name", &ScriptLobby::Name, {.Note = "Of the host, as they wrote it"});
	type.Field("Members", &ScriptLobby::Members, {.Note = "How many are in it, with the host"});
	type.Field("Most", &ScriptLobby::Most, {.Note = "How many can be in it"});
	type.Field("Data", &ScriptLobby::Data, {.Note = "Its texts by their names, as they were given to Lobbies.Open"});
}

ScriptLobby Tellable(const Lobby& lobby)
{
	Json data = Json::MakeObject();
	for (const auto& [key, text] : lobby.Data)
		data.Set(key, text);
	return {lobby.Address, lobby.Name, lobby.Members, lobby.Most, std::move(data)};
}

void Describe(StructBuilder<ScriptFriend>& type)
{
	type.Name("Friend").Note("Somebody whom the player knows, in a service such as Steam");
	type.Field("Id", &ScriptFriend::Id, {.Note = "For Lobbies.Invite"});
	type.Field("Name", &ScriptFriend::Name, {.Note = "As they call themselves there"});
	type.Field("IsOnline", &ScriptFriend::IsOnline, {.Note = "Whether they would see an invitation now"});
	type.Field("IsPlaying", &ScriptFriend::IsPlaying, {.Note = "This very game"});
}

} // namespace Engine
