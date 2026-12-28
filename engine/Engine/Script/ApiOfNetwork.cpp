// The session with other players, and what scripts send each other in it.
#include "Engine/Network/LobbyService.h"
#include "Engine/Reflect/Value.h"
#include "Engine/Script/ScriptBind.h"
#include "Engine/Script/ScriptEvents.h"

#include <format>

namespace Engine
{

namespace
{

struct MessageOptions
{
	uint32_t To = 0;
	SendWay Way = SendWay::Reliable;
};
void Describe(StructBuilder<MessageOptions>& type)
{
	type.Name("MessageOptions").Note("Who receives a message, and how");
	type.Field("To", &MessageOptions::To, {.Note = "The number of a single peer. 0: all others"});
	type.Field("Way", &MessageOptions::Way,
		{.Note = "\"Reliable\": always arrives once, in order. \"Unreliable\": arrives at once or never. \"Newest\": "
				 "the same, but dropped if a newer message with the same name has already arrived: for values that are "
				 "sent in every step, such as a position"});
}

struct ScriptMember
{
	uint32_t Id = 0;
	std::string Name;
};
void Describe(StructBuilder<ScriptMember>& type)
{
	type.Name("SessionMember").Note("A player in the session");
	type.Field("Id", &ScriptMember::Id, {.Note = "The number of the peer. The host is 1"});
	type.Field("Name", &ScriptMember::Name,
		{.Note = "The name that they chose: it can be empty, or the same as another player's"});
}

std::string Problem(const Result<void>& result)
{
	return result ? "" : result.GetError().Message;
}

// Of a table such as { code = "K7QX2M", rounds = 3 }.
LobbyData ReadTexts(lua_State* L, const std::optional<LuaTable>& table)
{
	LobbyData data;
	if (!table)
		return data;
	lua_pushnil(L);
	while (lua_next(L, table->Index))
	{
		// A key is not made a text in its place: lua_next would lose its way.
		if (lua_type(L, -2) != LUA_TSTRING)
			FailScript("the texts of a lobby need names, such as { code = \"K7QX2M\" }");
		const std::string key = lua_tostring(L, -2);
		if (lua_type(L, -1) != LUA_TSTRING && lua_type(L, -1) != LUA_TNUMBER)
			FailScript(std::format("'{}' has to be a text or a number: a lobby cannot contain anything else", key));
		data[key] = lua_tostring(L, -1);
		lua_pop(L, 1);
	}
	if (const Result<void> good = CheckLobbyData(data); !good)
		FailScript(good.GetError().Message);
	return data;
}

} // namespace

void AddNetworkApi(ApiBuilder& api)
{
	api.Table("Network",
		"The session with other players, who are called peers and have numbers. One of them is the host. It "
		"continues when another scene is loaded. The script callbacks OnSessionStart, OnPeerJoined, "
		"OnMessage and others report what happens in it, and none of its values change during a step");
	api.Function("Host", {"address", "options"},
		"Lets others join. The prefix of the address decides how they connect: \"udp:\" is the local network, "
		"\"steam:\" uses Steam, \"memory:name\" is for games in the same program. Returns an empty text, or the reason "
		"why it failed. OnSessionStart follows in the next step.",
		[](ScriptCall& call, const std::string& address, const std::optional<SessionOptions>& options)
		{ return Problem(call.Game().Network().StartHosting(address, options.value_or(SessionOptions()))); });
	api.Function("Join", {"address", "options"},
		"Joins the session of a host, using the host's Network.Address(). Returns an empty text, or the reason why it "
		"cannot be tried. This takes a while: then OnSessionStart is called, or OnSessionEnd if it failed.",
		[](ScriptCall& call, const std::string& address, const std::optional<SessionOptions>& options)
		{ return Problem(call.Game().Network().Join(address, options.value_or(SessionOptions()))); });
	api.Function("Leave", {},
		"Leaves the session, and ends it for everybody if this player is the host. OnSessionEnd follows. Does nothing "
		"without a session.",
		[](ScriptCall& call) { call.Game().Network().Leave(); });
	api.Function("State", {},
		"\"Idle\", \"Joining\", \"Running\" or \"Ended\". Messages can only be sent while it is Running.",
		[](ScriptCall& call)
		{ return ToJson(TypeOf<SessionState>(), &call.Game().Network().View().State).AsString(); });
	api.Function("IsHost", {}, "Whether this player is the host of a session.",
		[](ScriptCall& call) { return call.Game().Network().IsHost(); });
	api.Function("Me", {}, "The number of this player, or 0 while there is no session.",
		[](ScriptCall& call) { return call.Game().Network().Me(); });
	api.Function("Address", {}, "For a host: the address that others pass to Network.Join.",
		[](ScriptCall& call) { return call.Game().Network().Address(); });
	api.Function("Members", {},
		"Returns a list of all players in the session with Id and Name, including this one, in the order in which they "
		"joined.",
		[](ScriptCall& call)
		{
			std::vector<ScriptMember> all;
			for (const SessionMember& member : call.Game().Network().Members())
				all.push_back({member.Id, member.Name});
			return all;
		});
	api.Function("Peers", {}, "A list of the numbers of all others in the session.",
		[](ScriptCall& call)
		{
			std::vector<uint32_t> others;
			for (const SessionMember& member : call.Game().Network().Members())
				if (member.Id != call.Game().Network().Me())
					others.push_back(member.Id);
			return others;
		});
	api.Function("Ping", {"peer"},
		"The round-trip time of a message in seconds. nil if it is unknown: a client only knows that of the host.",
		[](ScriptCall& call, uint32_t peer) { return call.Game().Network().Ping(peer); });
	api.Function("Send", {"name", "values", "options"},
		"Calls OnMessage(peer, name, values) in all scripts of the other players, or of one of them. The table can "
		"contain numbers, texts, true and false, vectors, rotations, lists and tables with text keys, but no entities: "
		"they are different for each player. It is sent at the end of the step. Returns false if there is no session, "
		"or the peer has left.",
		[](ScriptCall& call, const std::string& name, std::optional<LuaTable> values,
			const std::optional<MessageOptions>& options)
		{
			const MessageOptions how = options.value_or(MessageOptions());
			return call.Game().SendToPeers(call.L, name, values ? values->Index : 0, how.To, how.Way);
		});
	api.Function("Remove", {"peer", "text"},
		"For a host: removes a player, who can read the text. Returns false if they are not in the session, or this is "
		"not the host.",
		[](ScriptCall& call, uint32_t peer, const std::optional<std::string>& text)
		{ return call.Game().Network().Remove(peer, text.value_or("")).IsOk(); });

	api.Table("Lobbies",
		"Lobbies let players find a session. A lobby shows a session to others, with the game's own texts, "
		"such as a code or a map. The service says where: \"local\" is the local network and this computer. "
		"Only games with the same Game and Version in their project's Network settings find each other");
	api.Function("Open", {"service", "texts"},
		"For a host: lets others find the session, by texts such as { code = Lobbies.MakeCode() }. The lobby contains "
		"the session's address and the number of players, and closes with the session. Calling this again changes its "
		"texts. Returns an empty text, or the reason why it failed.",
		[](ScriptCall& call, const std::string& service, std::optional<LuaTable> texts)
		{ return Problem(call.Game().Network().OpenLobby(service, ReadTexts(call.L, texts))); });
	api.Function("Close", {}, "New players can no longer find the session. Players who have joined stay.",
		[](ScriptCall& call) { call.Game().Network().CloseLobby(); });
	api.Function("Find", {"service", "texts"},
		"Searches for all lobbies that match each of these texts, or for all lobbies. The result arrives in OnLobbies, "
		"after about a second. Returns an empty text, or the reason why the search is not possible.",
		[](ScriptCall& call, const std::string& service, std::optional<LuaTable> texts)
		{ return Problem(call.Game().Network().FindLobbies(service, ReadTexts(call.L, texts))); });
	api.Function("MakeCode", {},
		"Returns six random letters and digits that players can tell each other, such as \"K7QX2M\". They are always "
		"different, even in a game that starts with the same Seed.",
		[](ScriptCall& call) { return call.Game().Network().MakeCode(); });
	api.Function("Connect", {"service"},
		"Connects to a service with user accounts: \"steam\", with the engine's plugin for it. After that MyName and "
		"Friends return data and OnInvited is called; Steam shows that the player is playing. Open and Find also "
		"connect. Returns an empty text, or the reason why it failed, for example because Steam is not running.",
		[](ScriptCall& call, const std::string& service)
		{ return Problem(call.Game().Network().ConnectLobbies(service)); });
	api.Function("MyName", {"service"},
		"The player's name in the service, or an empty text if it is not connected or has no names, such as \"local\".",
		[](ScriptCall& call, const std::string& service) { return call.Game().Network().MyName(service); });
	api.Function("Friends", {"service"},
		"Returns a list of the player's friends in the service with Id, Name, IsOnline and IsPlaying. Empty in the "
		"same cases as MyName. It changes when friends come and go, so call it again every few seconds.",
		[](ScriptCall& call, const std::string& service)
		{
			std::vector<ScriptFriend> all;
			for (LobbyFriend& known : call.Game().Network().Friends(service))
				all.push_back({std::move(known.Id), std::move(known.Name), known.IsOnline, known.IsPlaying});
			return all;
		});
	api.Function("Invite", {"service", "friend"},
		"Invites a friend, by the Id from Friends, to the open lobby in that service. They receive a message in Steam, "
		"and their game receives OnInvited once they have accepted. Returns an empty text, or the reason why it "
		"failed.",
		[](ScriptCall& call, const std::string& service, const std::string& id)
		{ return Problem(call.Game().Network().InviteFriend(service, id)); });
}

} // namespace Engine
