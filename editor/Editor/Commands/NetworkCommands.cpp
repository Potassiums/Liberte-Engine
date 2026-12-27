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
		{.Note = "Where others can join. Network.Read has the Ways, with what an address begins with: "
				 "\"udp:\" for the local network",
			.IsRequired = true});
	type.Field("Name", &HostArguments::Name, {.Note = "What the others see"});
	type.Field("Most", &HostArguments::Most,
		{.Note = "How many may be in it, with the host. 0: as the project's Network says", .Min = 0, .Max = 1000});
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
		{.Note = "That of the host, as its Network.Read has it", .IsRequired = true});
	type.Field("Name", &JoinArguments::Name, {.Note = "What the others see"});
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
		{.Note = "Where: \"local\" is the local network and this computer. Network.Read has all LobbyServices"});
	type.Field("Texts", &LobbyArguments::Texts,
		{.Note = "Texts of the game's own by their names: {\"code\": \"K7QX2M\"}. To find: what a lobby must have"});
}

struct ServiceArguments
{
	std::string Service;
};
void Describe(StructBuilder<ServiceArguments>& type)
{
	type.Name("ServiceArguments");
	type.Field("Service", &ServiceArguments::Service,
		{.Note = "One of the LobbyServices of Network.Read: \"steam\"", .IsRequired = true});
}

struct InviteArguments
{
	std::string Service;
	std::string Friend;
};
void Describe(StructBuilder<InviteArguments>& type)
{
	type.Name("InviteArguments");
	type.Field("Service", &InviteArguments::Service, {.Note = "Where the lobby is open", .IsRequired = true});
	type.Field("Friend", &InviteArguments::Friend, {.Note = "The Id that Network.ReadFriends has", .IsRequired = true});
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
	type.Field("Address", &InvitationArguments::Address, {.Note = "Where their session is", .IsRequired = true});
	type.Field("Name", &InvitationArguments::Name, {.Note = "Of its host"});
	type.Field("Texts", &InvitationArguments::Texts, {.Note = "Those of the lobby: {\"map\": \"Harbour\"}"});
}

Result<LobbyData> ReadTexts(const Json& texts)
{
	const Error wrong{"Texts has to be an object of texts, as {\"code\": \"K7QX2M\"}"};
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
			return Result<Json>(Error{"a session belongs to a game, and none is being played. Play.Start starts one"});
		return EmptyOr(session.Game()->Network().BeginFromOutside(isHost, address, options));
	};
	commands.AddAction<HostArguments>(
		{"Network.Host", "Host a session",
			"Lets others join the game that is played. Its scripts hear of it in the next step, as if one of them had "
			"called Network.Host. The session goes on only while the game takes steps: one that is paused is given up "
			"by the others after 15 seconds."},
		[begin](const HostArguments& arguments)
		{ return begin(true, arguments.Address, {.Name = arguments.Name, .Most = arguments.Most}); });
	commands.AddAction<JoinArguments>(
		{"Network.Join", "Join a session",
			"Lets the game that is played go into the session of another one. It takes some steps; Network.Read "
			"tells when State is Running. If it is Ended nothing came of it, and the Output Log says why. Both games "
			"need the same Network.Game and Network.Version in their projects."},
		[begin](const JoinArguments& arguments) { return begin(false, arguments.Address, {.Name = arguments.Name}); });
	commands.AddAction<NoArguments>(
		{"Network.Leave", "Leave the session", "Ends it for the game that is played, and for all if it is the host."},
		[&](const NoArguments&) -> Result<Json>
		{
			if (!session.Game())
				return Error{"no game is being played, so there is no session"};
			session.Game()->Network().LeaveFromOutside();
			return Json::MakeObject();
		});
	commands.AddAction<LobbyArguments>(
		{"Network.OpenLobby", "Open a lobby",
			"Lets others find the session that the game hosts, by its Texts. It tells them the address and how many "
			"are in it, and is gone with the session. Called again, it gets other Texts."},
		[&](const LobbyArguments& arguments) -> Result<Json>
		{
			if (!session.Game())
				return Error{"no game is being played, so there is no session to find"};
			const Result<LobbyData> texts = ReadTexts(arguments.Texts);
			if (!texts)
				return texts.GetError();
			return EmptyOr(session.Game()->Network().OpenLobbyFromOutside(arguments.Service, *texts));
		});
	commands.AddAction<NoArguments>(
		{"Network.CloseLobby", "Close the lobby", "Nobody finds the session any more. Who is in it stays."},
		[&](const NoArguments&) -> Result<Json>
		{
			if (!session.Game())
				return Error{"no game is being played, so there is no lobby"};
			session.Game()->Network().CloseLobby();
			return Json::MakeObject();
		});
	commands.AddAction<LobbyArguments>(
		{"Network.FindLobbies", "Look for lobbies",
			"Asks for sessions of the same game that have all of these Texts, or for all there are. It takes the game "
			"about a second, in steps that it takes: when Network.Read says that IsLooking is false, Found has "
			"them with the Address for Network.Join. Its scripts hear of them in OnLobbies."},
		[&](const LobbyArguments& arguments) -> Result<Json>
		{
			if (!session.Game())
				return Error{"it is a game that looks for others, and none is being played. Play.Start starts one"};
			const Result<LobbyData> texts = ReadTexts(arguments.Texts);
			if (!texts)
				return texts.GetError();
			return EmptyOr(session.Game()->Network().FindLobbiesFromOutside(arguments.Service, *texts));
		});
	commands.AddAction<ServiceArguments>({"Network.ConnectLobbies", "Connect to a lobby service",
											 "Lets a service begin that knows people, as a script does with "
											 "Lobbies.Connect. Friends of whoever is signed "
											 "in to Steam see them play from then on."},
		[&](const ServiceArguments& arguments) -> Result<Json>
		{
			if (!session.Game())
				return Error{"it is a game that is connected, and none is being played. Play.Start starts one"};
			return EmptyOr(session.Game()->Network().ConnectLobbiesFromOutside(arguments.Service));
		});
	commands.AddQuery<ServiceArguments>(
		{"Network.ReadFriends", "Friends of the user",
			"What the user is called in a lobby service, and their Friends there, once it is connected: "
			"Network.ConnectLobbies. Name is null before that, and in one that knows nobody."},
		[&](const ServiceArguments& arguments) -> Result<Json>
		{
			if (!session.Game())
				return Error{"it is a game that is connected, and none is being played. Play.Start starts one"};
			const GameNetwork& network = session.Game()->Network();
			Json friends = Json::MakeArray();
			for (const LobbyFriend& known : network.FriendsIn(arguments.Service))
				friends.Append(Json::MakeObject({{"Id", known.Id}, {"Name", known.Name}, {"IsOnline", known.IsOnline},
					{"IsPlaying", known.IsPlaying}}));
			return Json::MakeObject(
				{{"Name", TextOrNull(network.NameIn(arguments.Service))}, {"Friends", std::move(friends)}});
		});
	commands.AddAction<InviteArguments>(
		{"Network.Invite", "Invite a friend",
			"Asks a friend of the user into the lobby that is open. They are a person, and get a message from the user "
			"at once: only do it if the user wants this one to be asked."},
		[&](const InviteArguments& arguments) -> Result<Json>
		{
			if (!session.Game())
				return Error{"no game is being played, so there is no lobby"};
			return EmptyOr(session.Game()->Network().InviteFriendFromOutside(arguments.Service, arguments.Friend));
		});
	commands.AddAction<InvitationArguments>(
		{"Network.BeInvited", "Try an invitation",
			"Lets the game believe that the user has said yes to a friend who asked them into a lobby. Its scripts "
			"hear "
			"of it in OnInvited, in the next step. For trying that without Steam and without a friend."},
		[&](const InvitationArguments& arguments) -> Result<Json>
		{
			if (!session.Game())
				return Error{"it is a game that hears of invitations, and none is being played. Play.Start starts one"};
			Result<LobbyData> texts = ReadTexts(arguments.Texts);
			if (!texts)
				return texts.GetError();
			return EmptyOr(session.Game()->Network().InviteFromOutside(
				{.Address = arguments.Address, .Name = arguments.Name, .Data = texts.Take()}));
		});
	commands.AddAction<NetworkConditions>(
		{"Network.SetConditions", "Make the network bad",
			"Makes the way of all that games in this editor send as bad as this says, to see how they bear it: at "
			"once, and in every game until it is changed again. What is left out is 0, so without anything the "
			"network is good again. It is kept for the user, not in the project. Only what is sent from here is held "
			"up: for a bad way in both directions the other editor needs it as well."},
		[&](const NetworkConditions& conditions) -> Result<Json>
		{
			session.SetNetworkConditions(conditions);
			return EmptyOr(session.SavePreferences());
		});
	commands.AddQuery<NoArguments>(
		{"Network.Read", "State of the network",
			"The session of the game that is played: State is Idle, Joining, Running or Ended. Ping is in seconds, "
			"there and back; a guest knows the numbers of the host only. Ways are what an address can begin with; "
			"plugins bring some. Lobby is what others can find it by, and Found what the last search has found. "
			"Conditions is what Network.SetConditions has set."},
		[&](const NoArguments&) { return ReadNetwork(session); });
}

} // namespace Engine::Editor
