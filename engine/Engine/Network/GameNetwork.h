#pragma once
// The network of one game. It belongs to the simulation, so it goes on when another scene begins, and ends with the
// game.
//
// What comes from the others is input, like the keys of a player: it is taken in once at the beginning of a step and
// can be noted. A game that gets such a recording instead of a network does the same again.
#include "Engine/Network/BadNetwork.h"
#include "Engine/Network/LobbyKinds.h"
#include "Engine/Network/NetworkSession.h"
#include "Engine/Network/TransportKinds.h"
#include "Engine/Network/UdpTransport.h"
#include "Engine/PluginApi/NetworkAccess.h"

#include <map>
#include <memory>
#include <optional>
#include <utility>

namespace Engine
{

struct NetworkSettings // Of a project.
{
	std::string Game;
	uint32_t Version = 1;
	uint32_t MostMembers = 8;
	uint16_t Port = UdpTransport::DefaultPort;
};
void Describe(StructBuilder<NetworkSettings>& type);

// What a game knows of its session. It changes between two steps, and when the game itself begins or leaves one.
struct NetworkView
{
	SessionState State = SessionState::Idle;
	bool IsHost = false;
	PeerId Me = 0;
	std::string Address;
	std::vector<SessionMember> Members;
	std::vector<std::pair<PeerId, double>> Pings;

	bool operator==(const NetworkView&) const = default;
};

struct NetworkRecording
{
	enum class Cause : uint8_t
	{
		None,  // It came by itself. All others are answers to the game, which wanted to
		Begin, // host or join,
		OpenLobby,
		FindLobbies,
		MakeCode,
		ConnectLobbies,
		MyName,
		Friends,
		InviteFriend,
	};
	struct Entry
	{
		uint64_t Step = 0; // As Simulation::StepCount.
		Cause Why = Cause::None;
		std::string Answer;              // Why that was not possible, or the code or the name.
		std::optional<NetworkView> View; // If it is another one than before.
		std::vector<SessionEvent> Events;
		std::optional<LobbyAnswer> Found;
		std::optional<Lobby> Invited;
		std::vector<LobbyFriend> Friends;
	};
	std::vector<Entry> Entries; // Steps in which nothing happened have none.
};

struct NetworkOptions
{
	std::vector<TransportKind> Kinds;
	std::vector<LobbyKind> Lobbies;
	// Makes the way of all that is sent as bad as this says. Without it that cannot be changed later either.
	std::optional<NetworkConditions> Conditions;
	uint64_t Seed = 1; // Of what is lost on it.
	// Everything that comes is noted in there.
	std::shared_ptr<NetworkRecording> Record;
	// Everything comes from there, and nothing is sent.
	std::shared_ptr<const NetworkRecording> Replay;
};

class GameNetwork final : public NetworkAccess
{
public:
	// `game` is what the project is called, for one whose settings do not say how others know it.
	GameNetwork(const NetworkSettings& settings, const std::string& game, NetworkOptions options);
	~GameNetwork() override; // Tells the others.
	GameNetwork(const GameNetwork&) = delete;
	GameNetwork& operator=(const GameNetwork&) = delete;

	// --- for the game ---
	Result<void> StartHosting(const std::string& address, const SessionOptions& options = {}) override;
	Result<void> Join(const std::string& address, const SessionOptions& options = {}) override;
	void Leave() override;
	SessionState State() const override { return m_View.State; }
	bool IsHost() const override { return m_View.IsHost; }
	PeerId Me() const override { return m_View.Me; }
	const std::string& Address() const override { return m_View.Address; }
	const std::vector<SessionMember>& Members() const override { return m_View.Members; }
	std::optional<double> Ping(PeerId peer) const override;
	const std::vector<SessionEvent>& Arrived() const override { return m_Arrived; }
	Result<void> Send(
		PeerId to, SendWay way, std::span<const std::byte> bytes, uint8_t channel = FirstChannel) override;
	Result<void> Remove(PeerId peer, const std::string& text) override;
	Result<void> OpenLobby(const std::string& service, const LobbyData& data) override;
	void CloseLobby() override;
	Result<void> FindLobbies(const std::string& service, const LobbyData& where) override;
	const LobbyAnswer* FoundLobbies() const override { return m_IsFoundNow ? &m_Found : nullptr; }
	std::string MakeCode() override;
	Result<void> ConnectLobbies(const std::string& service) override;
	std::string MyName(const std::string& service) override;
	std::vector<LobbyFriend> Friends(const std::string& service) override;
	Result<void> InviteFriend(const std::string& service, const std::string& id) override;
	const Lobby* InvitedTo() const override { return m_Invited ? &*m_Invited : nullptr; }
	// The same on the channel that only scripts have.
	Result<void> SendScript(PeerId to, SendWay way, std::span<const std::byte> bytes);
	bool HasMember(PeerId peer) const;
	const NetworkView& View() const { return m_View; }

	// --- for whoever steps it ---
	void Receive(double seconds, uint64_t step); // First of all in a step.
	void Flush();                                // And last of all.

	// --- for whoever plays the game, between two steps ---
	// The game hears of it in its next step, as of anything else that comes from outside.
	Result<void> BeginFromOutside(bool isHost, const std::string& address, const SessionOptions& options);
	void LeaveFromOutside();
	Result<void> OpenLobbyFromOutside(const std::string& service, const LobbyData& data);
	Result<void> FindLobbiesFromOutside(const std::string& service, const LobbyData& where);
	Result<void> ConnectLobbiesFromOutside(const std::string& service);
	Result<void> InviteFriendFromOutside(const std::string& service, const std::string& id);
	Result<void> InviteFromOutside(const Lobby& lobby); // As if the user had said yes to a friend.
	// For a program that plays nothing but this game, before it has a window: connects the services that want that, and
	// gives them what the program was started with.
	void ConnectAtStart(const std::vector<std::string>& arguments);
	// Whether others may be waiting for this game, or it for them. Then it has to go on, also while nobody looks at it.
	bool IsUsed() const;
	std::string NameIn(const std::string& service) const;
	std::vector<LobbyFriend> FriendsIn(const std::string& service) const;
	const std::string& LobbyIn() const { return m_OpenIn; } // The service where it has one, or nothing.
	const LobbyData& LobbyTexts() const { return m_LobbyData; }
	bool IsLooking() const { return !m_LookingIn.empty(); }
	const LobbyAnswer& LastFound() const { return m_Found; }
	const NetworkSession* Session() const { return m_Session.get(); } // As it is now. Null: there was none yet.
	// False: this game was made without a way that can be bad.
	bool SetConditions(const NetworkConditions& conditions);

	static constexpr size_t MostBytes = 64 * 1024; // Of one message.

private:
	struct Closing // Says goodbye, which may take a moment.
	{
		std::unique_ptr<NetworkSession> Session;
		double SecondsLeft = 0;
	};

	Result<void> Begin(bool isHost, const std::string& address, const SessionOptions& options);
	Result<void> BeginFromGame(bool isHost, const std::string& address, const SessionOptions& options);
	Result<void> SendOn(uint8_t channel, PeerId to, SendWay way, std::span<const std::byte> bytes);
	Result<LobbyService*> ServiceOf(const std::string& name);
	LobbyService* KnownService(const std::string& name) const; // Null: nobody has asked for it yet.
	Result<void> ConnectService(const std::string& service);
	Result<void> SendInvitation(const std::string& service, const std::string& id);
	Result<void> ShowLobby(const std::string& service, const LobbyData& data);
	Result<void> StartLooking(const std::string& service, const LobbyData& where);
	void UpdateLobbies(double seconds);
	NetworkView Look() const;
	void Note(NetworkRecording::Entry entry, const NetworkView& before);
	using Cause = NetworkRecording::Cause;
	// What the game asks for, or what it got when it did so the first time. A text is why it was not possible.
	template <class Do>
	Result<void> Answer(Cause why, Do&& run);
	// The same for what cannot go wrong: `ask` fills in what the game wants to know.
	template <class Ask>
	NetworkRecording::Entry Learn(Cause why, Ask&& ask);
	const NetworkRecording::Entry* NextEntry(Cause why); // Of what is played again, if it is due.
	void GiveUpReplay(const std::string& what);

	NetworkSettings m_Settings;
	NetworkOptions m_Options;
	std::unique_ptr<NetworkSession> m_Session;
	BadNetwork* m_Way = nullptr; // The session's, if it has one.
	std::vector<Closing> m_Closing;
	NetworkView m_View;
	std::vector<SessionEvent> m_Arrived;
	std::map<std::string, std::unique_ptr<LobbyService>> m_Services; // Those that were asked for.
	std::string m_OpenIn;
	LobbyData m_LobbyData;
	Lobby m_Shown;
	std::string m_LookingIn;
	LobbyAnswer m_Found;
	bool m_IsFoundNow = false;      // In this step.
	std::optional<Lobby> m_Invited; // In this step.
	std::optional<Lobby> m_NextInvited;
	uint64_t m_Step = 0;
	uint64_t m_Sessions = 0;
	size_t m_NextEntry = 0;
};

} // namespace Engine
