#include "Engine/Network/GameNetwork.h"

#include "Engine/Core/Log.h"

#include <algorithm>
#include <cassert>
#include <format>

namespace Engine
{

// How long a session is still served after its end, so that the others hear of it.
static constexpr double s_SecondsToClose = 3;
static constexpr size_t s_MostClosing = 8;

void Describe(StructBuilder<NetworkSettings>& type)
{
	type.Name("NetworkSettings").Note("Who can play together over the network");
	type.Field("Game", &NetworkSettings::Game,
		{.Note = "How the games of others know that it is the same one: \"com.example.duel\". It should stay as it "
				 "is once players have the game. Empty: the project's Name"});
	type.Field("Version", &NetworkSettings::Version,
		{.Note = "Only those with the same number get together. Raise it whenever the messages, or what follows from "
				 "them, are not the same any more",
			.Min = 1,
			.Max = 1'000'000'000});
	type.Field("MostMembers", &NetworkSettings::MostMembers,
		{.Note = "How many can be in a session, with the host. A script can ask for another number",
			.Min = 1,
			.Max = 1000});
	type.Field("Port", &NetworkSettings::Port,
		{.Note = "Where a game listens for others at \"udp:\", and where it looks for them when an address names no "
				 "port. 0: any that is free, which is enough when they find it by a lobby"});
}

GameNetwork::GameNetwork(const NetworkSettings& settings, const std::string& game, NetworkOptions options)
	: m_Settings(settings),
	  m_Options(std::move(options))
{
	assert(!(m_Options.Record && m_Options.Replay));
	if (m_Settings.Game.empty())
		m_Settings.Game = game;
}

GameNetwork::~GameNetwork()
{
	if (!m_Session)
		return;
	m_Session->Leave();
	m_Session->Flush();
}

// --- begin and end ---------------------------------------------------------------------------------------------------

Result<void> GameNetwork::Begin(bool isHost, const std::string& address, const SessionOptions& options)
{
	Result<std::unique_ptr<Transport>> way = OpenTransport(m_Options.Kinds, address, m_Settings.Port);
	if (!way)
		return way.GetError();
	std::unique_ptr<Transport> transport = way.Take();
	BadNetwork* bad = nullptr;
	if (m_Options.Conditions)
	{
		auto around =
			std::make_unique<BadNetwork>(std::move(transport), *m_Options.Conditions, m_Options.Seed + m_Sessions);
		bad = around.get();
		transport = std::move(around);
	}
	auto session = std::make_unique<NetworkSession>(
		std::move(transport), SessionSettings{.Game = m_Settings.Game,
								  .Version = m_Settings.Version,
								  .Name = options.Name,
								  .MostMembers = options.Most ? options.Most : m_Settings.MostMembers,
								  .MostBytes = MostBytes});
	if (const Result<void> good = isHost ? session->StartHosting(address) : session->Join(address); !good)
		return good;
	if (m_Session)
	{
		// The game may still have to hear of its end, too.
		if (m_Closing.size() >= s_MostClosing)
			m_Closing.erase(m_Closing.begin());
		m_Closing.push_back({std::move(m_Session), s_SecondsToClose});
	}
	m_Session = std::move(session);
	m_Way = bad;
	m_Sessions++;
	return {};
}

static Result<void> CheckNone(SessionState state)
{
	if (state == SessionState::Joining || state == SessionState::Running)
		return Error{"the game is in a session already, or about to be. It has to leave that first"};
	return {};
}

template <class Do>
Result<void> GameNetwork::Answer(Cause why, Do&& run)
{
	if (m_Options.Replay)
	{
		const NetworkRecording::Entry* entry = NextEntry(why);
		if (!entry)
		{
			GiveUpReplay("the game wants something of the network that it did not want when it was recorded");
			return Error{"what is played again has no such session"};
		}
		if (entry->View)
			m_View = *entry->View;
		return entry->Answer.empty() ? Result<void>() : Error{entry->Answer};
	}
	const NetworkView before = m_View;
	const Result<void> good = run();
	const std::string problem = good ? "" : good.GetError().Describe();
	Note({.Why = why, .Answer = problem}, before);
	return good ? Result<void>() : Error{problem};
}

Result<void> GameNetwork::BeginFromGame(bool isHost, const std::string& address, const SessionOptions& options)
{
	if (const Result<void> good = CheckNone(m_View.State); !good)
		return good;
	return Answer(Cause::Begin,
		[&]
		{
			Result<void> good = Begin(isHost, address, options);
			if (good)
				m_View = Look();
			return good;
		});
}

Result<void> GameNetwork::StartHosting(const std::string& address, const SessionOptions& options)
{
	return BeginFromGame(true, address, options);
}

Result<void> GameNetwork::Join(const std::string& address, const SessionOptions& options)
{
	return BeginFromGame(false, address, options);
}

void GameNetwork::Leave()
{
	if (m_View.State != SessionState::Joining && m_View.State != SessionState::Running)
		return;
	m_View = {.State = SessionState::Ended};
	m_Arrived.clear(); // Whoever has left hears nothing more.
	CloseLobby();
	if (m_Session)
		m_Session->Leave();
}

Result<void> GameNetwork::BeginFromOutside(bool isHost, const std::string& address, const SessionOptions& options)
{
	if (m_Options.Replay)
		return Error{"this game is played again from a recording, and has no network"};
	if (const Result<void> good = CheckNone(m_Session ? m_Session->State() : SessionState::Idle); !good)
		return good;
	return Begin(isHost, address, options);
}

void GameNetwork::LeaveFromOutside()
{
	if (m_Session)
		m_Session->Leave();
}

bool GameNetwork::SetConditions(const NetworkConditions& conditions)
{
	if (!m_Options.Conditions)
		return false;
	m_Options.Conditions = conditions;
	if (m_Way)
		m_Way->SetConditions(conditions);
	return true;
}

// --- lobbies ---------------------------------------------------------------------------------------------------------

Result<LobbyService*> GameNetwork::ServiceOf(const std::string& name)
{
	if (LobbyService* known = KnownService(name))
		return known;
	Result<std::unique_ptr<LobbyService>> made = OpenLobbies(m_Options.Lobbies, name);
	if (!made)
		return made.GetError();
	return (m_Services[name] = made.Take()).get();
}

static Lobby LobbyOf(const NetworkView& view, uint32_t most, const LobbyData& data)
{
	return {.Address = view.Address,
		.Name = view.Members.empty() ? "" : view.Members.front().Name,
		.Members = static_cast<uint32_t>(view.Members.size()),
		.Most = most,
		.Data = data};
}

Result<void> GameNetwork::ShowLobby(const std::string& service, const LobbyData& data)
{
	const Result<LobbyService*> found = ServiceOf(service);
	if (!found)
		return found.GetError();
	const Lobby lobby = LobbyOf(Look(), m_Session->MostMembers(), data);
	if (const Result<void> good = (*found)->Open({m_Settings.Game, m_Settings.Version}, lobby); !good)
		return good;
	if (m_OpenIn != service)
		CloseLobby();
	m_OpenIn = service;
	m_LobbyData = data;
	m_Shown = lobby;
	return {};
}

static Result<void> CheckHosting(SessionState state, bool isHost)
{
	if (state != SessionState::Running || !isHost)
		return Error{"a lobby shows a session to others, and only its host can have one. Network.Host begins one"};
	return {};
}

Result<void> GameNetwork::OpenLobby(const std::string& service, const LobbyData& data)
{
	if (const Result<void> good = CheckHosting(m_View.State, m_View.IsHost); !good)
		return good;
	return Answer(Cause::OpenLobby,
		[&]() -> Result<void>
		{
			// The session may be over since the step began.
			if (const Result<void> good = CheckHosting(m_Session->State(), m_Session->IsHost()); !good)
				return good;
			return ShowLobby(service, data);
		});
}

Result<void> GameNetwork::OpenLobbyFromOutside(const std::string& service, const LobbyData& data)
{
	if (const Result<void> good =
			m_Session ? CheckHosting(m_Session->State(), m_Session->IsHost()) : CheckHosting(SessionState::Idle, false);
		!good)
		return good;
	return ShowLobby(service, data);
}

void GameNetwork::CloseLobby()
{
	if (const auto service = m_Services.find(std::exchange(m_OpenIn, {})); service != m_Services.end())
		service->second->Close();
	m_LobbyData.clear();
}

Result<void> GameNetwork::StartLooking(const std::string& service, const LobbyData& where)
{
	const Result<LobbyService*> found = ServiceOf(service);
	if (!found)
		return found.GetError();
	if (const Result<void> good = (*found)->Find({m_Settings.Game, m_Settings.Version}, where); !good)
		return good;
	m_LookingIn = service;
	return {};
}

Result<void> GameNetwork::FindLobbies(const std::string& service, const LobbyData& where)
{
	return Answer(Cause::FindLobbies, [&] { return StartLooking(service, where); });
}

Result<void> GameNetwork::FindLobbiesFromOutside(const std::string& service, const LobbyData& where)
{
	if (m_Options.Replay)
		return Error{"this game is played again from a recording, and has no network"};
	return StartLooking(service, where);
}

template <class Ask>
NetworkRecording::Entry GameNetwork::Learn(Cause why, Ask&& ask)
{
	if (m_Options.Replay)
	{
		const NetworkRecording::Entry* entry = NextEntry(why);
		if (!entry)
			GiveUpReplay("the game wants to know something that it did not want to know when it was recorded");
		return entry ? *entry : NetworkRecording::Entry();
	}
	NetworkRecording::Entry entry{.Why = why};
	ask(entry);
	Note(entry, m_View);
	return entry;
}

std::string GameNetwork::MakeCode()
{
	return Learn(Cause::MakeCode, [](NetworkRecording::Entry& entry) { entry.Answer = MakeLobbyCode(); }).Answer;
}

// --- friends ---------------------------------------------------------------------------------------------------------

LobbyService* GameNetwork::KnownService(const std::string& name) const
{
	const auto known = m_Services.find(name);
	return known == m_Services.end() ? nullptr : known->second.get();
}

Result<void> GameNetwork::ConnectService(const std::string& service)
{
	const Result<LobbyService*> found = ServiceOf(service);
	return found ? (*found)->Connect() : found.GetError();
}

Result<void> GameNetwork::ConnectLobbies(const std::string& service)
{
	return Answer(Cause::ConnectLobbies, [&] { return ConnectService(service); });
}

Result<void> GameNetwork::ConnectLobbiesFromOutside(const std::string& service)
{
	if (m_Options.Replay)
		return Error{"this game is played again from a recording, and has no network"};
	return ConnectService(service);
}

void GameNetwork::ConnectAtStart(const std::vector<std::string>& arguments)
{
	for (const LobbyKind& kind : m_Options.Lobbies)
	{
		if (!kind.ConnectsAtStart)
			continue;
		if (const Result<void> good = ConnectLobbiesFromOutside(kind.Name); good)
			m_Services.at(kind.Name)->TakeArguments(arguments);
		else
		{
			// The game can be played without it, and says so itself once the player wants to go there.
			Log::Info("Network", "'{}' is not there: {}", kind.Name, good.GetError().Message);
			m_Services.erase(kind.Name);
		}
	}
}

bool GameNetwork::IsUsed() const
{
	const bool hasSession = m_View.State != SessionState::Idle && m_View.State != SessionState::Ended;
	return hasSession || !m_Services.empty();
}

std::string GameNetwork::NameIn(const std::string& service) const
{
	LobbyService* known = KnownService(service);
	return known ? known->MyName() : "";
}

std::string GameNetwork::MyName(const std::string& service)
{
	return Learn(Cause::MyName, [&](NetworkRecording::Entry& entry) { entry.Answer = NameIn(service); }).Answer;
}

std::vector<LobbyFriend> GameNetwork::FriendsIn(const std::string& service) const
{
	LobbyService* known = KnownService(service);
	return known ? known->Friends() : std::vector<LobbyFriend>();
}

std::vector<LobbyFriend> GameNetwork::Friends(const std::string& service)
{
	return Learn(Cause::Friends, [&](NetworkRecording::Entry& entry) { entry.Friends = FriendsIn(service); }).Friends;
}

Result<void> GameNetwork::SendInvitation(const std::string& service, const std::string& id)
{
	if (m_OpenIn.empty() || m_OpenIn != service)
		return Error{std::format("there is no lobby open in '{}' that anybody could be asked into", service)};
	return m_Services.at(service)->Invite(id);
}

Result<void> GameNetwork::InviteFriend(const std::string& service, const std::string& id)
{
	return Answer(Cause::InviteFriend, [&] { return SendInvitation(service, id); });
}

Result<void> GameNetwork::InviteFriendFromOutside(const std::string& service, const std::string& id)
{
	return SendInvitation(service, id);
}

Result<void> GameNetwork::InviteFromOutside(const Lobby& lobby)
{
	if (m_Options.Replay)
		return Error{"this game is played again from a recording, and has no network"};
	if (const Result<void> good = CheckLobbyData(lobby.Data); !good)
		return good;
	m_NextInvited = lobby;
	return {};
}

void GameNetwork::UpdateLobbies(double seconds)
{
	const bool isHosting = m_Session && CheckHosting(m_Session->State(), m_Session->IsHost()).IsOk();
	if (!m_OpenIn.empty() && !isHosting)
		CloseLobby();
	if (!m_OpenIn.empty() && LobbyOf(Look(), m_Shown.Most, m_LobbyData) != m_Shown)
		if (const Result<void> good = ShowLobby(m_OpenIn, m_LobbyData); !good)
		{
			Log::Warning("Network", "The session cannot be found any more: {}", good.GetError().Message);
			CloseLobby();
		}
	m_Invited = std::exchange(m_NextInvited, {});
	for (const auto& [name, service] : m_Services)
	{
		if (std::optional<LobbyAnswer> answer = service->Update(seconds); answer && name == m_LookingIn)
		{
			m_Found = std::move(*answer);
			m_IsFoundNow = true;
			m_LookingIn.clear();
		}
		if (!m_Invited)
			m_Invited = service->TakeInvitation({m_Settings.Game, m_Settings.Version});
	}
}

// --- what the game sees ----------------------------------------------------------------------------------------------

NetworkView GameNetwork::Look() const
{
	if (!m_Session)
		return {};
	NetworkView view{.State = m_Session->State(), .IsHost = m_Session->IsHost(), .Me = m_Session->Me()};
	if (view.State == SessionState::Ended)
		return view;
	view.Address = m_Session->Address();
	view.Members = m_Session->Members();
	for (const SessionMember& member : view.Members)
		if (const std::optional<PeerNumbers> numbers = m_Session->Numbers(member.Id); numbers && numbers->Ping)
			view.Pings.emplace_back(member.Id, *numbers->Ping);
	return view;
}

std::optional<double> GameNetwork::Ping(PeerId peer) const
{
	const auto found = std::ranges::find(m_View.Pings, peer, &std::pair<PeerId, double>::first);
	return found == m_View.Pings.end() ? std::nullopt : std::optional(found->second);
}

bool GameNetwork::HasMember(PeerId peer) const
{
	return std::ranges::find(m_View.Members, peer, &SessionMember::Id) != m_View.Members.end();
}

// Whether it is right is decided by what the game sees and not by how the session is by now, so that it is the same
// when it is played again.
Result<void> GameNetwork::SendOn(uint8_t channel, PeerId to, SendWay way, std::span<const std::byte> bytes)
{
	if (m_View.State != SessionState::Running)
		return Error{"there is no session to send anything in"};
	if (bytes.size() > MostBytes)
		return Error{std::format("a message of {} bytes is too large. {} are allowed", bytes.size(), MostBytes)};
	if (to != All && to == m_View.Me)
		return Error{std::format("the peer {} is oneself", to)};
	if (to != All && !HasMember(to))
		return Error{std::format("nobody in the session has the number {}", to)};
	// It may be over since the step began. The next one hears of that.
	if (m_Session)
		static_cast<void>(
			to == All ? m_Session->SendToAll(way, bytes, channel) : m_Session->Send(to, way, bytes, channel));
	return {};
}

Result<void> GameNetwork::Send(PeerId to, SendWay way, std::span<const std::byte> bytes, uint8_t channel)
{
	if (channel < FirstChannel || channel > LastChannel)
		return Error{std::format("there is no channel {} to send on. They are {} to {}, and {} is that of scripts",
			channel, FirstChannel, LastChannel, ScriptChannel)};
	return SendOn(channel, to, way, bytes);
}

Result<void> GameNetwork::SendScript(PeerId to, SendWay way, std::span<const std::byte> bytes)
{
	return SendOn(ScriptChannel, to, way, bytes);
}

Result<void> GameNetwork::Remove(PeerId peer, const std::string& text)
{
	if (m_View.State != SessionState::Running || !m_View.IsHost)
		return Error{"only the host of a session can remove somebody"};
	if (peer == m_View.Me || !HasMember(peer))
		return Error{std::format("no guest in the session has the number {}", peer)};
	if (m_Session)
		static_cast<void>(m_Session->Remove(peer, text));
	return {};
}

// --- in each step ----------------------------------------------------------------------------------------------------

void GameNetwork::Receive(double seconds, uint64_t step)
{
	m_Step = step;
	m_Arrived.clear();
	m_IsFoundNow = false;
	m_Invited.reset();
	if (m_Options.Replay)
	{
		if (const NetworkRecording::Entry* entry = NextEntry(Cause::None))
		{
			m_Invited = entry->Invited;
			if (entry->Found)
				m_Found = *entry->Found;
			m_IsFoundNow = entry->Found.has_value();
			if (entry->View)
				m_View = *entry->View;
			m_Arrived = entry->Events;
		}
		return;
	}
	const auto take = [&](NetworkSession& session)
	{
		for (SessionEvent& event : session.Receive(seconds))
			m_Arrived.push_back(std::move(event));
	};
	for (Closing& closing : m_Closing)
	{
		take(*closing.Session);
		closing.SecondsLeft -= seconds;
	}
	std::erase_if(m_Closing, [](const Closing& closing) { return closing.SecondsLeft <= 0; });
	if (m_Session)
		take(*m_Session);
	UpdateLobbies(seconds);
	const NetworkView before = std::exchange(m_View, Look());
	Note({}, before);
}

void GameNetwork::Flush()
{
	for (const Closing& closing : m_Closing)
		closing.Session->Flush();
	if (m_Session)
		m_Session->Flush();
}

// --- once more -------------------------------------------------------------------------------------------------------

void GameNetwork::Note(NetworkRecording::Entry entry, const NetworkView& before)
{
	if (!m_Options.Record)
		return;
	entry.Step = m_Step;
	if (!(m_View == before))
		entry.View = m_View;
	if (entry.Why == Cause::None)
	{
		entry.Events = m_Arrived;
		if (m_IsFoundNow)
			entry.Found = m_Found;
		entry.Invited = m_Invited;
	}
	if (entry.Why != Cause::None || entry.View || !entry.Events.empty() || entry.Found || entry.Invited)
		m_Options.Record->Entries.push_back(std::move(entry));
}

const NetworkRecording::Entry* GameNetwork::NextEntry(Cause why)
{
	const std::vector<NetworkRecording::Entry>& all = m_Options.Replay->Entries;
	if (m_NextEntry >= all.size())
		return nullptr;
	const NetworkRecording::Entry& next = all[m_NextEntry];
	if (next.Step == m_Step && next.Why == why)
	{
		m_NextEntry++;
		return &next;
	}
	if (next.Step < m_Step)
		GiveUpReplay("the game did not ask for something that it wanted when it was recorded");
	return nullptr;
}

void GameNetwork::GiveUpReplay(const std::string& what)
{
	const std::vector<NetworkRecording::Entry>& all = m_Options.Replay->Entries;
	if (m_NextEntry < all.size())
		Log::Warning("Network", "In step {} the recording does not fit any more: {}", m_Step, what);
	m_NextEntry = all.size();
	m_View = {.State = SessionState::Ended};
}

} // namespace Engine
