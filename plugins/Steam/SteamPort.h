#pragma once
// What the plugin asks of Steam, without a word of Valve's: SteamSdk.cpp does it with their functions, and the tests
// stand in for it. As little as can be happens behind it, because no test sees that.
#include "Engine/Network/Transport.h"

#include <map>

namespace Steam
{

using SteamConnection = uint32_t; // Steam's own name for one. 0: none.

// Why a connection ended, as Steam counts it. Those up to 1999 are said by the program that closed it.
namespace Cause
{
constexpr int Closed = 1000;
constexpr int NobodyHosts = 1001; // Ours: Steam does not know it.
constexpr int LastOfPrograms = 1999;
constexpr int Offline = 3001;
constexpr int NoRelay = 3002;
constexpr int NoRights = 3005;
constexpr int LastOfOurSide = 3999;
constexpr int OtherIsSilent = 4001;
constexpr int NoAnswer = 5003;
constexpr int NoSteam = 5005;
} // namespace Cause

// Why there is no lobby, as Steam counts it.
namespace LobbyCause
{
constexpr int Failed = 2;
constexpr int Offline = 3;
constexpr int NoRights = 15;
constexpr int NoAnswer = 16;
constexpr int TooMany = 25;
constexpr int TooOften = 84;
} // namespace LobbyCause

using LobbyTexts = std::map<std::string, std::string>;

struct SteamFriend
{
	uint64_t Id = 0;
	std::string Name;
	bool IsOnline = false;
	bool IsPlaying = false; // What this program is to Steam.
};

struct SteamNews
{
	enum class Kind : uint8_t
	{
		Asked, // Somebody wants to connect to this program. They are accepted or closed at once.
		Opened,
		Closed,    // By the others or by Steam. What has arrived can still be read, and it has to be closed here too.
		LobbyMade, // To CreateLobby. Lobby is 0 if there is none, and Why one of LobbyCause.
		LobbiesFound, // To FindLobbies: their texts can be read now. Why is 0 if Steam could be asked.
		LobbyRead, // To ReadLobby, and whenever somebody changes one that this account is in. Why is 0 if it is there.
		LobbyLost, // This account was in it and is not any more.
		Invited,   // The user wants to go into it: they said yes to a friend, or chose "Join Game" at one.
	};
	Kind What = Kind::Asked;
	SteamConnection Connection = 0;
	int Why = 0; // One of Cause, or another of Steam's numbers.
	uint64_t Lobby = 0;
	std::vector<uint64_t> Lobbies;
};

struct SteamMessage
{
	uint16_t Lane = 0; // Is written by the other side, which may be anybody.
	bool IsReliable = false;
	std::vector<std::byte> Bytes;
};

enum class SendResult : uint8_t
{
	Sent,
	Full, // More waits than Steam holds.
	Gone,
};

class SteamPort
{
public:
	virtual ~SteamPort() = default;

	// Between Start and Stop only: all that follows.
	virtual Engine::Result<void> Start(uint32_t app) = 0;
	virtual void Stop() = 0;

	virtual uint64_t Me() const = 0;                             // The Steam ID of who is signed in.
	virtual bool Update(std::vector<SteamNews>& news) = 0;       // False: Steam itself has ended.
	virtual bool Listen() = 0;                                   // Until Stop. May be asked for again.
	virtual SteamConnection Connect(uint64_t other) = 0;         // 0: Steam does not even try.
	virtual bool Accept(SteamConnection connection) = 0;         // False: they have given up already.
	virtual void Close(SteamConnection connection, int why) = 0; // What was sent reliably still leaves.
	virtual SendResult Send(
		SteamConnection connection, uint16_t lane, bool isReliable, std::span<const std::byte> bytes) = 0;
	virtual void Flush(SteamConnection connection) = 0;
	virtual void Receive(SteamConnection connection, std::vector<SteamMessage>& messages) = 0;
	virtual Engine::ConnectionNumbers Numbers(SteamConnection connection) const = 0;

	virtual std::string MyName() const = 0;
	virtual std::vector<SteamFriend> Friends() const = 0;

	// Whoever makes a lobby is in it, and it is there until nobody is. What is asked for comes as news.
	virtual void CreateLobby() = 0; // One after the other: not before the news of the last.
	virtual void LeaveLobby(uint64_t lobby) = 0;
	virtual void FindLobbies(const LobbyTexts& where) = 0; // Another search takes the place of the last.
	virtual void ReadLobby(uint64_t lobby) = 0;
	// Of one that was made, found or read. Empty if there is none. Do not rely on the case of a key: Steam says nothing
	// about it.
	virtual std::string LobbyText(uint64_t lobby, const std::string& key) const = 0;
	virtual bool SetLobbyText(uint64_t lobby, const std::string& key, const std::string& text) = 0; // Of one's own.
	virtual bool InviteToLobby(uint64_t lobby, uint64_t user) = 0;
};

} // namespace Steam
