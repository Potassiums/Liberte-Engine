#include "Editor/Commands/NetworkCommands.h"

#include "Editor/Commands/Answers.h"
#include "Editor/Session.h"
#include "Engine/Reflect/Value.h"

#include <format>

namespace Engine::Editor
{

namespace
{

struct HostArguments
{
	std::string Address;
	std::string Name;
	uint32_t Most = 0;
};
void Describe(StructBuilder<HostArguments>& type)
{
	type.Name("HostArguments");
	type.Field("Address", &HostArguments::Address,
		{.Note = "The address where others can join. Network.Read returns the Ways, which are the valid prefixes of an "
				 "address: \"udp:\" for the local network",
			.IsRequired = true});
	type.Field("Name", &HostArguments::Name, {.Note = "The name that the others see"});
	type.Field("Most", &HostArguments::Most,
		{.Note = "The maximum number of players, including the host. 0: as set in the project's Network settings",
			.Min = 0,
			.Max = 1000});
}

struct JoinArguments
{
	std::string Address;
	std::string Name;
};
void Describe(StructBuilder<JoinArguments>& type)
{
	type.Name("JoinArguments");
	type.Field("Address", &JoinArguments::Address,
		{.Note = "The host's address, as its Network.Read returns it", .IsRequired = true});
	type.Field("Name", &JoinArguments::Name, {.Note = "The name that the others see"});
}

struct LobbyArguments
{
	std::string Service = "local";
	Json Texts = Json::MakeObject();
};
void Describe(StructBuilder<LobbyArguments>& type)
{
	type.Name("LobbyArguments");
	type.Field("Service", &LobbyArguments::Service,
		{.Note =
				"The service: \"local\" is the local network and this computer. Network.Read lists all LobbyServices"});
	type.Field("Texts", &LobbyArguments::Texts,
		{.Note = "The game's own texts by name: {\"code\": \"K7QX2M\"}. For a search: what a lobby has to match"});
}

struct ServiceArguments
{
	std::string Service;
};
void Describe(StructBuilder<ServiceArguments>& type)
{
	type.Name("ServiceArguments");
	type.Field("Service", &ServiceArguments::Service,
		{.Note = "One of the LobbyServices from Network.Read: \"steam\"", .IsRequired = true});
}

struct InviteArguments
{
	std::string Service;
	std::string Friend;
};
void Describe(StructBuilder<InviteArguments>& type)
{
	type.Name("InviteArguments");
	type.Field(
		"Service", &InviteArguments::Service, {.Note = "The service where the lobby is open", .IsRequired = true});
	type.Field("Friend", &InviteArguments::Friend, {.Note = "The Id from Network.ReadFriends", .IsRequired = true});
}

struct InvitationArguments
{
	std::string Address;
	std::string Name;
	Json Texts = Json::MakeObject();
};
void Describe(StructBuilder<InvitationArguments>& type)
{
	type.Name("InvitationArguments");
	type.Field("Address", &InvitationArguments::Address, {.Note = "The address of their session", .IsRequired = true});
	type.Field("Name", &InvitationArguments::Name, {.Note = "The name of its host"});
	type.Field("Texts", &InvitationArguments::Texts, {.Note = "The texts of the lobby: {\"map\": \"Harbour\"}"});
}

Result<LobbyData> ReadTexts(const Json& texts)
{
	const Error wrong{"Texts has to be an object of texts, such as {\"code\": \"K7QX2M\"}"};
	if (!texts.IsObject())
		return wrong;
	LobbyData data;
	for (const auto& [key, text] : texts.AsObject())
	{
		if (!text.IsString())
			return wrong;
		data[key] = text.AsString();
	}
	return data;
}

Json WriteTexts(const LobbyData& data)
{
	Json texts = Json::MakeObject();
	for (const auto& [key, text] : data)
		texts.Set(key, text);
	return texts;
}

Json ReadLobbies(const GameNetwork& network)
{
	Json found = Json::MakeArray();
	for (const Lobby& lobby : network.LastFound().Lobbies)
		found.Append(Json::MakeObject(
			{{"Address", lobby.Address}, {"Name", lobby.Name}, {"Members", static_cast<int64_t>(lobby.Members)},
				{"Most", static_cast<int64_t>(lobby.Most)}, {"Texts", WriteTexts(lobby.Data)}}));
	return found;
}

Json ReadMembers(const NetworkSession& network)
{
	Json members = Json::MakeArray();
	for (const SessionMember& member : network.Members())
	{
		Json one = Json::MakeObject({{"Id", static_cast<int64_t>(member.Id)}, {"Name", member.Name}});
		if (const std::optional<PeerNumbers> numbers = network.Numbers(member.Id))
		{
			one.Set("Ping", numbers->Ping ? Json(*numbers->Ping) : Json());
			one.Set("Loss", numbers->Loss);
			one.Set("BytesWaiting", static_cast<int64_t>(numbers->BytesWaiting));
			one.Set("BytesSent", static_cast<int64_t>(numbers->BytesSent));
			one.Set("BytesReceived", static_cast<int64_t>(numbers->BytesReceived));
		}
		members.Append(std::move(one));
	}
	return members;
}

Json ReadNetwork(const Session& session)
{
	const NetworkSession* network = session.Game() ? session.Game()->Network().Session() : nullptr;
	const SessionState state = network ? network->State() : SessionState::Idle;
	Json out = Json::MakeObject({{"IsPlaying", session.Game() != nullptr}, {"State", ToJson(state)}});
	const bool isIn = state == SessionState::Joining || state == SessionState::Running;
	out.Set("IsHost", isIn && network->IsHost());
	out.Set("Me", isIn ? static_cast<int64_t>(network->Me()) : 0);
	out.Set("Address", TextOrNull(isIn ? network->Address() : std::string()));
	out.Set("Members", isIn ? ReadMembers(*network) : Json::MakeArray());
	const GameNetwork* game = session.Game() ? &session.Game()->Network() : nullptr;
	out.Set("Lobby", game && !game->LobbyIn().empty()
						 ? Json::MakeObject({{"Service", game->LobbyIn()}, {"Texts", WriteTexts(game->LobbyTexts())}})
						 : Json());
	out.Set("IsLooking", game && game->IsLooking());
	out.Set("Found", game ? ReadLobbies(*game) : Json::MakeArray());
	out.Set("FindProblem", TextOrNull(game ? game->LastFound().Problem : std::string()));
	out.Set("Conditions", ToJson(session.UserPreferences().BadNetwork));
	Json ways = Json::MakeArray();
	for (const TransportKind& kind : session.Transports())
		ways.Append(
			Json::MakeObject({{"Address", kind.Name + ":"}, {"Plugin", TextOrNull(kind.Owner)}, {"Note", kind.Note}}));
	out.Set("Ways", std::move(ways));
	Json services = Json::MakeArray();
	for (const LobbyKind& kind : session.Lobbies())
		services.Append(
			Json::MakeObject({{"Service", kind.Name}, {"Plugin", TextOrNull(kind.Owner)}, {"Note", kind.Note}}));
	out.Set("LobbyServices", std::move(services));
	return out;
}

} // namespace

void AddNetworkCommands(CommandRegistry& commands, Session& session)
{
	const auto begin = [&session](bool isHost, const std::string& address, const SessionOptions& options)
	{
		if (!session.Game())
			return Result<Json>(Error{"a session needs a running game. Play.Start starts one"});
		return EmptyOr(session.Game()->Network().BeginFromOutside(isHost, address, options));
	};
	commands.AddAction<HostArguments>(
		{"Network.Host", "Host session",
			"Lets others join the running game. Its scripts are notified in the next step, as if one of them had "
			"called Network.Host. The session only continues while the game runs: if it is paused, the others "
			"disconnect after 15 seconds."},
		[begin](const HostArguments& arguments)
		{ return begin(true, arguments.Address, {.Name = arguments.Name, .Most = arguments.Most}); });
	commands.AddAction<JoinArguments>(
		{"Network.Join", "Join session",
			"Joins the running game to another game's session. This takes a few steps; Network.Read returns the State "
			"Running when it is done. If the State is Ended, it failed, and the Output Log gives the reason. Both "
			"games need the same Network.Game and Network.Version in their projects."},
		[begin](const JoinArguments& arguments) { return begin(false, arguments.Address, {.Name = arguments.Name}); });
	commands.AddAction<NoArguments>(
		{"Network.Leave", "Leave session",
			"Leaves the session of the running game, and ends it for everybody if it is the host."},
		[&](const NoArguments&) -> Result<Json>
		{
			if (!session.Game())
				return Error{"no game is running, so there is no session"};
			session.Game()->Network().LeaveFromOutside();
			return Json::MakeObject();
		});
	commands.AddAction<LobbyArguments>(
		{"Network.OpenLobby", "Open lobby",
			"Lets others find the session that the game hosts, by its Texts. The lobby shows the address and the "
			"number of players, and closes with the session. Calling this again changes its Texts."},
		[&](const LobbyArguments& arguments) -> Result<Json>
		{
			if (!session.Game())
				return Error{"no game is running, so there is no session to find"};
			const Result<LobbyData> texts = ReadTexts(arguments.Texts);
			if (!texts)
				return texts.GetError();
			return EmptyOr(session.Game()->Network().OpenLobbyFromOutside(arguments.Service, *texts));
		});
	commands.AddAction<NoArguments>({"Network.CloseLobby", "Close lobby",
										"New players can no longer find the session. Players who have joined stay."},
		[&](const NoArguments&) -> Result<Json>
		{
			if (!session.Game())
				return Error{"no game is running, so there is no lobby"};
			session.Game()->Network().CloseLobby();
			return Json::MakeObject();
		});
	commands.AddAction<LobbyArguments>(
		{"Network.FindLobbies", "Search for lobbies",
			"Searches for sessions of the same game that match all of these Texts, or for all sessions. This takes "
			"about a second of game time: when Network.Read returns IsLooking false, Found contains them with the "
			"Address for Network.Join. The game's scripts receive them in OnLobbies."},
		[&](const LobbyArguments& arguments) -> Result<Json>
		{
			if (!session.Game())
				return Error{"searching for lobbies needs a running game. Play.Start starts one"};
			const Result<LobbyData> texts = ReadTexts(arguments.Texts);
			if (!texts)
				return texts.GetError();
			return EmptyOr(session.Game()->Network().FindLobbiesFromOutside(arguments.Service, *texts));
		});
	commands.AddAction<ServiceArguments>(
		{"Network.ConnectLobbies", "Connect to lobby service",
			"Connects to a lobby service with user accounts, as a script does with Lobbies.Connect. On Steam, the "
			"user's friends then see the user playing the game."},
		[&](const ServiceArguments& arguments) -> Result<Json>
		{
			if (!session.Game())
				return Error{"connecting to a lobby service needs a running game. Play.Start starts one"};
			return EmptyOr(session.Game()->Network().ConnectLobbiesFromOutside(arguments.Service));
		});
	commands.AddQuery<ServiceArguments>(
		{"Network.ReadFriends", "Read friends",
			"Returns the user's Name in a lobby service and their Friends there, once it is connected: "
			"Network.ConnectLobbies. Name is null before that, and in a service without accounts."},
		[&](const ServiceArguments& arguments) -> Result<Json>
		{
			if (!session.Game())
				return Error{"a lobby service needs a running game. Play.Start starts one"};
			const GameNetwork& network = session.Game()->Network();
			Json friends = Json::MakeArray();
			for (const LobbyFriend& known : network.FriendsIn(arguments.Service))
				friends.Append(Json::MakeObject({{"Id", known.Id}, {"Name", known.Name}, {"IsOnline", known.IsOnline},
					{"IsPlaying", known.IsPlaying}}));
			return Json::MakeObject(
				{{"Name", TextOrNull(network.NameIn(arguments.Service))}, {"Friends", std::move(friends)}});
		});
	commands.AddAction<InviteArguments>(
		{"Network.Invite", "Invite friend",
			"Invites a friend of the user to the open lobby. This is a real person who receives a message from the "
			"user at once: only do it if the user wants to invite this friend."},
		[&](const InviteArguments& arguments) -> Result<Json>
		{
			if (!session.Game())
				return Error{"no game is running, so there is no lobby"};
			return EmptyOr(session.Game()->Network().InviteFriendFromOutside(arguments.Service, arguments.Friend));
		});
	commands.AddAction<InvitationArguments>(
		{"Network.SimulateInvite", "Simulate invitation",
			"Simulates that the user has accepted a friend's invitation to a lobby. The game's scripts receive it in "
			"OnInvited, in the next step. For testing without Steam and without a friend."},
		[&](const InvitationArguments& arguments) -> Result<Json>
		{
			if (!session.Game())
				return Error{"an invitation needs a running game. Play.Start starts one"};
			Result<LobbyData> texts = ReadTexts(arguments.Texts);
			if (!texts)
				return texts.GetError();
			return EmptyOr(session.Game()->Network().InviteFromOutside(
				{.Address = arguments.Address, .Name = arguments.Name, .Data = texts.Take()}));
		});
	commands.AddAction<NetworkConditions>(
		{"Network.SetConditions", "Set network emulation",
			"Simulates a bad network for everything that games in this editor send, to test how they cope with it: at "
			"once, and in every game until it is changed again. Everything that is left out is 0, so without arguments "
			"the network is normal again. This is saved in the user's preferences, not in the project. Only outgoing "
			"data is affected: for both directions, set it in the other editor as well."},
		[&](const NetworkConditions& conditions) -> Result<Json>
		{
			session.SetNetworkConditions(conditions);
			return EmptyOr(session.SavePreferences());
		});
	commands.AddQuery<NoArguments>(
		{"Network.Read", "Network state",
			"Returns the session of the running game: State is Idle, Joining, Running or Ended. Ping is the round trip "
			"in seconds; a client only knows its values for the host. Ways are the valid prefixes of an address; "
			"plugins can add some. Lobby is the open lobby, and Found the result of the last search. Conditions are "
			"the values from Network.SetConditions."},
		[&](const NoArguments&) { return ReadNetwork(session); });
}

} // namespace Engine::Editor
