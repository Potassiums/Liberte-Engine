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
	type.Name("MessageOptions").Note("To whom a message goes, and how");
	type.Field("To", &MessageOptions::To, {.Note = "The number of one peer. 0: all others"});
	type.Field("Way", &MessageOptions::Way,
		{.Note = "\"Reliable\": arrives once, after those that were sent before it. \"Unreliable\": at once or never. "
				 "\"Newest\": the same, and left out when a newer one of the same name was faster: for what is sent in "
				 "every step, as a position"});
}

struct ScriptMember
{
	uint32_t Id = 0;
	std::string Name;
};
void Describe(StructBuilder<ScriptMember>& type)
{
	type.Name("SessionMember").Note("Somebody in the session");
	type.Field("Id", &ScriptMember::Id, {.Note = "The number of the peer. The host is 1"});
	type.Field("Name", &ScriptMember::Name, {.Note = "As they wrote it: may be empty, or the same as another's"});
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
			FailScript("the texts of a lobby need names, as in { code = \"K7QX2M\" }");
		const std::string key = lua_tostring(L, -2);
		if (lua_type(L, -1) != LUA_TSTRING && lua_type(L, -1) != LUA_TNUMBER)
			FailScript(std::format("'{}' has to be a text or a number: others can read nothing else of a lobby", key));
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
		"The session with other players, who are called peers and have numbers. One of them is the host. It goes on "
		"when another scene begins. The script callbacks OnSessionStart, OnPeerJoined, OnMessage and so on tell what "
		"happens in it, and all of this stays the same during a step");
	api.Function("Host", {"address", "options"},
		"Lets others join. What the address begins with says how they are connected: \"udp:\" is the local network, "
		"\"steam:\" goes through Steam, \"memory:name\" is for games in the same program. Gives an empty text, or "
		"why it is not possible. OnSessionStart follows in the next step.",
		[](ScriptCall& call, const std::string& address, const std::optional<SessionOptions>& options)
		{ return Problem(call.Game().Network().StartHosting(address, options.value_or(SessionOptions()))); });
	api.Function("Join", {"address", "options"},
		"Goes into the session of a host, at its Network.Address(). Gives an empty text, or why that cannot even be "
		"tried. It takes a while: then comes OnSessionStart, or OnSessionEnd if nothing came of it.",
		[](ScriptCall& call, const std::string& address, const std::optional<SessionOptions>& options)
		{ return Problem(call.Game().Network().Join(address, options.value_or(SessionOptions()))); });
	api.Function("Leave", {},
		"Ends it for this player, and for all if it is the host. OnSessionEnd follows. Without a session nothing "
		"happens.",
		[](ScriptCall& call) { call.Game().Network().Leave(); });
	api.Function("State", {},
		"\"Idle\", \"Joining\", \"Running\" or \"Ended\". Only while it is Running can something be sent.",
		[](ScriptCall& call)
		{ return ToJson(TypeOf<SessionState>(), &call.Game().Network().View().State).AsString(); });
	api.Function("IsHost", {}, "Whether this player is the host of a session.",
		[](ScriptCall& call) { return call.Game().Network().IsHost(); });
	api.Function("Me", {}, "The number of this player, or 0 while there is no session.",
		[](ScriptCall& call) { return call.Game().Network().Me(); });
	api.Function("Address", {}, "Of a host: what the others give to Network.Join.",
		[](ScriptCall& call) { return call.Game().Network().Address(); });
	api.Function("Members", {}, "A list of all in the session with Id and Name, this player too, as they came.",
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
		"How long a message takes there and back, in seconds. Nil if it is not known: a guest knows only that of the "
		"host.",
		[](ScriptCall& call, uint32_t peer) { return call.Game().Network().Ping(peer); });
	api.Function("Send", {"name", "values", "options"},
		"Calls OnMessage(peer, name, values) in all scripts of the others, or of one of them. The table may have "
		"numbers, texts, true and false, vectors, rotations, lists and tables with names, and no entities: they are "
		"others for each player. Leaves at the end of the step. False: there is no session, or this peer is gone.",
		[](ScriptCall& call, const std::string& name, std::optional<LuaTable> values,
			const std::optional<MessageOptions>& options)
		{
			const MessageOptions how = options.value_or(MessageOptions());
			return call.Game().SendToPeers(call.L, name, values ? values->Index : 0, how.To, how.Way);
		});
	api.Function("Remove", {"peer", "text"},
		"Of a host: sends somebody away, who gets to read the text. False: they are not there, or this is no host.",
		[](ScriptCall& call, uint32_t peer, const std::optional<std::string>& text)
		{ return call.Game().Network().Remove(peer, text.value_or("")).IsOk(); });

	api.Table("Lobbies",
		"How players find a session. A lobby shows one to others, with texts of the game's own: a code, a map. The "
		"service says where: \"local\" is the local network and this computer. Only games with the same Game and "
		"Version in their project's Network find each other");
	api.Function("Open", {"service", "texts"},
		"Of a host: lets others find the session, by texts such as { code = Lobbies.MakeCode() }. It has the "
		"session's address and tells how many are in it, and it is gone with the session. Called again, it gets "
		"other texts. Gives an empty text, or why it is not possible.",
		[](ScriptCall& call, const std::string& service, std::optional<LuaTable> texts)
		{ return Problem(call.Game().Network().OpenLobby(service, ReadTexts(call.L, texts))); });
	api.Function("Close", {}, "Nobody finds the session any more. Who is in it stays.",
		[](ScriptCall& call) { call.Game().Network().CloseLobby(); });
	api.Function("Find", {"service", "texts"},
		"Looks for all lobbies that have each of these texts, or for all there are. The answer comes to OnLobbies, "
		"after about a second. Gives an empty text, or why nobody can be asked.",
		[](ScriptCall& call, const std::string& service, std::optional<LuaTable> texts)
		{ return Problem(call.Game().Network().FindLobbies(service, ReadTexts(call.L, texts))); });
	api.Function("MakeCode", {},
		"Six letters and digits for players to tell each other, as \"K7QX2M\". Always others, also in a game that "
		"begins with the same Seed.",
		[](ScriptCall& call) { return call.Game().Network().MakeCode(); });
	api.Function("Connect", {"service"},
		"Lets a service that knows people begin: \"steam\", with the engine's plugin for it. From then on MyName and "
		"Friends know something and OnInvited is called; Steam shows the player as playing. Open and Find do the same. "
		"Gives an empty text, or why it is not possible: Steam is not running.",
		[](ScriptCall& call, const std::string& service)
		{ return Problem(call.Game().Network().ConnectLobbies(service)); });
	api.Function("MyName", {"service"},
		"What the player's friends call them there, or an empty text: it is not connected, or knows no names, as "
		"\"local\".",
		[](ScriptCall& call, const std::string& service) { return call.Game().Network().MyName(service); });
	api.Function("Friends", {"service"},
		"A list of the player's friends there with Id, Name, IsOnline and IsPlaying. Empty like MyName. It changes "
		"while people come and go, so it can be asked for again every few seconds.",
		[](ScriptCall& call, const std::string& service)
		{
			std::vector<ScriptFriend> all;
			for (LobbyFriend& known : call.Game().Network().Friends(service))
				all.push_back({std::move(known.Id), std::move(known.Name), known.IsOnline, known.IsPlaying});
			return all;
		});
	api.Function("Invite", {"service", "friend"},
		"Asks a friend, by the Id that Friends has, into the lobby that is open there. They get a message in Steam, "
		"and "
		"their game hears of it in OnInvited once they have said yes. Gives an empty text, or why it is not possible.",
		[](ScriptCall& call, const std::string& service, const std::string& id)
		{ return Problem(call.Game().Network().InviteFriend(service, id)); });
}

} // namespace Engine
