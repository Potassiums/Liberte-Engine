// The only file that knows Valve's functions. No test runs it: whoever changes it tries it with SteamTalk (Talk.cpp).
#include "SteamSdk.h"

#include "Engine/Network/OnlyThisComputer.h"

#include <steam/steam_api.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <format>
#include <thread>
#include <utility>

namespace Steam
{

using namespace Engine;

static_assert(Cause::Closed == k_ESteamNetConnectionEnd_App_Generic);
static_assert(Cause::NobodyHosts <= k_ESteamNetConnectionEnd_App_Max);
static_assert(Cause::LastOfPrograms <= k_ESteamNetConnectionEnd_AppException_Max);
static_assert(Cause::Offline == k_ESteamNetConnectionEnd_Local_OfflineMode);
static_assert(Cause::NoRelay == k_ESteamNetConnectionEnd_Local_ManyRelayConnectivity);
static_assert(Cause::NoRights == k_ESteamNetConnectionEnd_Local_Rights);
static_assert(Cause::LastOfOurSide == k_ESteamNetConnectionEnd_Local_Max);
static_assert(Cause::OtherIsSilent == k_ESteamNetConnectionEnd_Remote_Timeout);
static_assert(Cause::NoAnswer == k_ESteamNetConnectionEnd_Misc_Timeout);
static_assert(Cause::NoSteam == k_ESteamNetConnectionEnd_Misc_SteamConnectivity);
static_assert(LobbyCause::Failed == k_EResultFail);
static_assert(LobbyCause::Offline == k_EResultNoConnection);
static_assert(LobbyCause::NoRights == k_EResultAccessDenied);
static_assert(LobbyCause::NoAnswer == k_EResultTimeout);
static_assert(LobbyCause::TooMany == k_EResultLimitExceeded);
static_assert(LobbyCause::TooOften == k_EResultRateLimitExceeded);
static_assert(Transport::MostBytes <= k_cbMaxSteamNetworkingSocketsMessageSizeSend);

namespace
{

constexpr const char* s_AppVariable = "SteamAppId";
constexpr int s_MostWaiting =
	4 * 1024 * 1024; // Bytes. As it comes, Steam holds no more than one of the largest messages.
// Of a lobby, in which there is nobody but the host. As many as Steam allows: a full one is never found, and a stranger
// with a program of their own can go into it.
constexpr int s_MostInLobby = 250;
constexpr int s_MostFound = 50;
using Clock = std::chrono::steady_clock;

void SetVariable(const char* name, const std::string& value) // Empty: takes it away.
{
#ifdef _WIN32
	_putenv_s(name, value.c_str());
#else
	if (value.empty())
		unsetenv(name);
	else
		setenv(name, value.c_str(), 1);
#endif
}

class SteamSdk final : public SteamPort
{
public:
	Result<void> Start(uint32_t app) override
	{
		// All friends of who is signed in would see a test play.
		if (IsOnlyThisComputer())
			return Error{
				std::format("the environment variable {} is set, so Steam is not started", s_OnlyHereVariable)};
		// Steam looks here for what is running. When it started the program itself, it has written that already.
		if (!std::getenv(s_AppVariable))
		{
			SetVariable(s_AppVariable, std::to_string(app));
			m_HasSetApp = true;
		}
		SteamErrMsg message{};
		const ESteamAPIInitResult result = SteamAPI_InitEx(&message);
		if (result != k_ESteamAPIInitResult_OK)
		{
			ForgetApp();
			if (result == k_ESteamAPIInitResult_NoSteamClient)
				return Error{"Steam is not running on this computer. Start it, sign in and try again"};
			return Error{std::format("Steam does not start for the App ID {}. It reports: {}", app, message)};
		}
		if (const uint32_t is = SteamUtils()->GetAppID(); is != app)
		{
			SteamAPI_Shutdown();
			ForgetApp();
			return Error{std::format("the project's App ID is {}, but Steam runs this program as {}. Set the right "
									 "one, or remove steam_appid.txt next to the program",
				app, is)};
		}
		m_Changed.Register(this, &SteamSdk::OnChanged);
		m_Shutdown.Register(this, &SteamSdk::OnShutdown);
		m_DataChanged.Register(this, &SteamSdk::OnDataChanged);
		m_Kicked.Register(this, &SteamSdk::OnKicked);
		m_WantsToJoin.Register(this, &SteamSdk::OnWantsToJoin);
		SteamNetworkingUtils()->SetGlobalConfigValueInt32(k_ESteamNetworkingConfig_SendBufferSize, s_MostWaiting);
		// Finding the way to Valve's relays takes some seconds, so it begins now.
		SteamNetworkingUtils()->InitRelayNetworkAccess();
		return {};
	}

	void Stop() override
	{
		// What is sent last leaves from within this program. Without a moment for it, the others would only notice that
		// nobody is there any more.
		if (Clock::now() - m_LastClosed < std::chrono::seconds(1))
			std::this_thread::sleep_for(std::chrono::milliseconds(200));
		m_Changed.Unregister();
		m_Shutdown.Unregister();
		m_DataChanged.Unregister();
		m_Kicked.Unregister();
		m_WantsToJoin.Unregister();
		m_Made.Cancel();
		m_Found.Cancel();
		m_Socket = k_HSteamListenSocket_Invalid; // Goes with Steam.
		m_News.clear();
		m_HasEnded = false;
		SteamAPI_Shutdown();
		ForgetApp();
	}

	uint64_t Me() const override { return SteamUser()->GetSteamID().ConvertToUint64(); }

	bool Update(std::vector<SteamNews>& news) override
	{
		SteamAPI_RunCallbacks(); // Not by hand, so that other code in this program can have its share.
		news.insert(news.end(), m_News.begin(), m_News.end());
		m_News.clear();
		return !m_HasEnded;
	}

	bool Listen() override
	{
		if (m_Socket == k_HSteamListenSocket_Invalid)
			m_Socket = SteamNetworkingSockets()->CreateListenSocketP2P(0, 0, nullptr);
		return m_Socket != k_HSteamListenSocket_Invalid;
	}

	SteamConnection Connect(uint64_t other) override
	{
		SteamNetworkingIdentity identity;
		identity.SetSteamID64(other);
		const HSteamNetConnection connection = SteamNetworkingSockets()->ConnectP2P(identity, 0, 0, nullptr);
		if (connection != k_HSteamNetConnection_Invalid)
			MakeLanes(connection);
		return connection;
	}

	bool Accept(SteamConnection connection) override
	{
		if (SteamNetworkingSockets()->AcceptConnection(connection) != k_EResultOK)
			return false;
		MakeLanes(connection);
		return true;
	}

	void Close(SteamConnection connection, int why) override
	{
		SteamNetworkingSockets()->CloseConnection(connection, why, nullptr, true);
		m_LastClosed = Clock::now();
	}

	SendResult Send(
		SteamConnection connection, uint16_t lane, bool isReliable, std::span<const std::byte> bytes) override
	{
		SteamNetworkingMessage_t* message = SteamNetworkingUtils()->AllocateMessage(static_cast<int>(bytes.size()));
		if (!bytes.empty())
			std::memcpy(message->m_pData, bytes.data(), bytes.size());
		message->m_conn = connection;
		message->m_idxLane = lane;
		message->m_nFlags = isReliable ? k_nSteamNetworkingSend_Reliable : k_nSteamNetworkingSend_Unreliable;
		int64 result = 0;
		SteamNetworkingSockets()->SendMessages(1, &message, &result, true);
		if (result > 0)
			return SendResult::Sent;
		return result == -k_EResultLimitExceeded ? SendResult::Full : SendResult::Gone;
	}

	void Flush(SteamConnection connection) override { SteamNetworkingSockets()->FlushMessagesOnConnection(connection); }

	void Receive(SteamConnection connection, std::vector<SteamMessage>& messages) override
	{
		std::array<SteamNetworkingMessage_t*, 64> some{};
		for (int count = 1; count > 0;)
		{
			count = SteamNetworkingSockets()->ReceiveMessagesOnConnection(
				connection, some.data(), static_cast<int>(some.size()));
			for (int i = 0; i < count; i++)
			{
				const auto* bytes = static_cast<const std::byte*>(some[i]->m_pData);
				messages.push_back({.Lane = some[i]->m_idxLane,
					.IsReliable = (some[i]->m_nFlags & k_nSteamNetworkingSend_Reliable) != 0,
					.Bytes = {bytes, bytes + some[i]->m_cbSize}});
				some[i]->Release();
			}
		}
	}

	ConnectionNumbers Numbers(SteamConnection connection) const override
	{
		SteamNetConnectionRealTimeStatus_t status{};
		if (SteamNetworkingSockets()->GetConnectionRealTimeStatus(connection, &status, 0, nullptr) != k_EResultOK)
			return {};
		// What arrives there, as they have told. Below zero: nobody knows yet.
		const float arrives = status.m_flConnectionQualityRemote;
		return {.Loss = arrives < 0 ? 0 : std::clamp(1 - arrives, 0.0f, 1.0f),
			.BytesWaiting =
				static_cast<size_t>(status.m_cbPendingReliable) + static_cast<size_t>(status.m_cbPendingUnreliable)};
	}

	std::string MyName() const override { return SteamFriends()->GetPersonaName(); }
	std::vector<SteamFriend> Friends() const override
	{
		std::vector<SteamFriend> all;
		const int count = SteamFriends()->GetFriendCount(k_EFriendFlagImmediate); // Below zero: not signed in.
		for (int i = 0; i < count; i++)
		{
			const CSteamID id = SteamFriends()->GetFriendByIndex(i, k_EFriendFlagImmediate);
			FriendGameInfo_t game;
			all.push_back({.Id = id.ConvertToUint64(),
				.Name = SteamFriends()->GetFriendPersonaName(id),
				.IsOnline = SteamFriends()->GetFriendPersonaState(id) != k_EPersonaStateOffline,
				.IsPlaying = SteamFriends()->GetFriendGamePlayed(id, &game) &&
							 game.m_gameID.AppID() == SteamUtils()->GetAppID()});
		}
		return all;
	}

	void CreateLobby() override
	{
		// Public: found by everybody, and friends see "Join Game".
		const SteamAPICall_t call = SteamMatchmaking()->CreateLobby(k_ELobbyTypePublic, s_MostInLobby);
		if (call == k_uAPICallInvalid)
			m_News.push_back({.What = SteamNews::Kind::LobbyMade, .Why = LobbyCause::Failed});
		else
			m_Made.Set(call, this, &SteamSdk::OnMade);
	}
	void LeaveLobby(uint64_t lobby) override { SteamMatchmaking()->LeaveLobby(CSteamID(uint64{lobby})); }
	void FindLobbies(const LobbyTexts& where) override
	{
		for (const auto& [key, text] : where)
			SteamMatchmaking()->AddRequestLobbyListStringFilter(key.c_str(), text.c_str(), k_ELobbyComparisonEqual);
		// Friends may live anywhere, and whoever has a code expects to find what it is for. The nearest come first.
		SteamMatchmaking()->AddRequestLobbyListDistanceFilter(k_ELobbyDistanceFilterWorldwide);
		SteamMatchmaking()->AddRequestLobbyListResultCountFilter(s_MostFound);
		const SteamAPICall_t call = SteamMatchmaking()->RequestLobbyList();
		if (call == k_uAPICallInvalid)
			m_News.push_back({.What = SteamNews::Kind::LobbiesFound, .Why = LobbyCause::Failed});
		else
			m_Found.Set(call, this, &SteamSdk::OnFound); // The last call is not waited for any more.
	}
	void ReadLobby(uint64_t lobby) override
	{
		if (!SteamMatchmaking()->RequestLobbyData(CSteamID(uint64{lobby})))
			m_News.push_back({.What = SteamNews::Kind::LobbyRead, .Why = LobbyCause::Offline, .Lobby = lobby});
	}
	std::string LobbyText(uint64_t lobby, const std::string& key) const override
	{
		return SteamMatchmaking()->GetLobbyData(CSteamID(uint64{lobby}), key.c_str());
	}
	bool SetLobbyText(uint64_t lobby, const std::string& key, const std::string& text) override
	{
		return SteamMatchmaking()->SetLobbyData(CSteamID(uint64{lobby}), key.c_str(), text.c_str());
	}
	bool InviteToLobby(uint64_t lobby, uint64_t user) override
	{
		return SteamMatchmaking()->InviteUserToLobby(CSteamID(uint64{lobby}), CSteamID(uint64{user}));
	}

private:
	static void MakeLanes(HSteamNetConnection connection)
	{
		SteamNetworkingSockets()->ConfigureConnectionLanes(connection, Transport::Channels, nullptr, nullptr);
	}
	void ForgetApp()
	{
		if (std::exchange(m_HasSetApp, false))
			SetVariable(s_AppVariable, "");
	}
	void OnChanged(SteamNetConnectionStatusChangedCallback_t* change)
	{
		const SteamNetConnectionInfo_t& info = change->m_info;
		switch (info.m_eState)
		{
		case k_ESteamNetworkingConnectionState_Connecting:
			if (info.m_hListenSocket != k_HSteamListenSocket_Invalid)
				m_News.push_back({.What = SteamNews::Kind::Asked, .Connection = change->m_hConn});
			break;
		case k_ESteamNetworkingConnectionState_Connected:
			m_News.push_back({.What = SteamNews::Kind::Opened, .Connection = change->m_hConn});
			break;
		case k_ESteamNetworkingConnectionState_ClosedByPeer:
		case k_ESteamNetworkingConnectionState_ProblemDetectedLocally:
			m_News.push_back(
				{.What = SteamNews::Kind::Closed, .Connection = change->m_hConn, .Why = info.m_eEndReason});
			break;
		default:
			break;
		}
	}
	void OnShutdown(SteamShutdown_t*) { m_HasEnded = true; }
	void OnMade(LobbyCreated_t* made, bool hasFailed)
	{
		const bool isThere = !hasFailed && made->m_eResult == k_EResultOK;
		m_News.push_back({.What = SteamNews::Kind::LobbyMade,
			.Why = isThere     ? 0
				   : hasFailed ? LobbyCause::Failed
							   : static_cast<int>(made->m_eResult),
			.Lobby = isThere ? made->m_ulSteamIDLobby : 0});
	}
	void OnFound(LobbyMatchList_t* found, bool hasFailed)
	{
		SteamNews news{.What = SteamNews::Kind::LobbiesFound, .Why = hasFailed ? LobbyCause::Failed : 0};
		for (uint32 i = 0; !hasFailed && i < found->m_nLobbiesMatching; i++)
			news.Lobbies.push_back(SteamMatchmaking()->GetLobbyByIndex(static_cast<int>(i)).ConvertToUint64());
		m_News.push_back(std::move(news));
	}
	void OnDataChanged(LobbyDataUpdate_t* change)
	{
		// The same comes when somebody in it says something about themselves.
		if (!change->m_bSuccess || change->m_ulSteamIDMember == change->m_ulSteamIDLobby)
			m_News.push_back({.What = SteamNews::Kind::LobbyRead,
				.Why = change->m_bSuccess ? 0 : LobbyCause::Failed,
				.Lobby = change->m_ulSteamIDLobby});
	}
	void OnKicked(LobbyKicked_t* kicked)
	{
		m_News.push_back({.What = SteamNews::Kind::LobbyLost, .Lobby = kicked->m_ulSteamIDLobby});
	}
	void OnWantsToJoin(GameLobbyJoinRequested_t* wish)
	{
		m_News.push_back({.What = SteamNews::Kind::Invited, .Lobby = wish->m_steamIDLobby.ConvertToUint64()});
	}

	CCallbackManual<SteamSdk, SteamNetConnectionStatusChangedCallback_t> m_Changed;
	CCallbackManual<SteamSdk, SteamShutdown_t> m_Shutdown;
	CCallbackManual<SteamSdk, LobbyDataUpdate_t> m_DataChanged;
	CCallbackManual<SteamSdk, LobbyKicked_t> m_Kicked;
	CCallbackManual<SteamSdk, GameLobbyJoinRequested_t> m_WantsToJoin;
	CCallResult<SteamSdk, LobbyCreated_t> m_Made;
	CCallResult<SteamSdk, LobbyMatchList_t> m_Found;
	HSteamListenSocket m_Socket = k_HSteamListenSocket_Invalid;
	std::vector<SteamNews> m_News;
	Clock::time_point m_LastClosed; // The beginning of time: nothing was closed yet.
	bool m_HasSetApp = false;
	bool m_HasEnded = false;
};

} // namespace

std::unique_ptr<SteamPort> MakeSteamSdk()
{
	return std::make_unique<SteamSdk>();
}

} // namespace Steam
