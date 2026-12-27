#pragma once
// Sessions on Steam: shown to everybody who plays the same, found by them, and friends asked in.
//
// Only the host is in a lobby. Who is in the session says the session (docs/DECISIONS.md, 234), so the others read the
// texts of the lobby and need not go into it: where to join, how many are there.
#include "SteamClient.h"

namespace Steam
{

class SteamLobbies final : public Engine::LobbyService
{
public:
	static constexpr double SecondsToAnswer = 15;  // Then nobody waits for Steam any more.
	static constexpr double SecondsToNextTry = 10; // To make a lobby, after it was not possible.
	static constexpr size_t LongestName = 64, LongestGame = 200;

	SteamLobbies(std::shared_ptr<SteamClient> client, uint32_t app);
	~SteamLobbies() override;

	Engine::Result<void> Open(const Engine::LobbyGame& game, const Engine::Lobby& lobby) override;
	void Close() override;
	Engine::Result<void> Find(const Engine::LobbyGame& game, const Engine::LobbyData& where) override;
	std::optional<Engine::LobbyAnswer> Update(double seconds) override;
	Engine::Result<void> Connect() override { return m_Client->Start(m_App); }
	std::string MyName() override;
	std::vector<Engine::LobbyFriend> Friends() override; // Who plays this game first, then who is online.
	Engine::Result<void> Invite(const std::string& id) override;
	std::optional<Engine::Lobby> TakeInvitation(const Engine::LobbyGame& game) override;
	void TakeArguments(const std::vector<std::string>& arguments) override;

	// --- news, from the client ---
	void TakeMade(uint64_t lobby, int why);
	void TakeFound(const std::vector<uint64_t>& lobbies, int why);
	void TakeRead(uint64_t lobby, int why);
	void TakeLost(uint64_t lobby);
	void End(const std::string& reason); // Of Steam.

private:
	struct Notice // What the texts of a lobby say.
	{
		Engine::LobbyGame Game;
		Engine::Lobby Is;
	};
	struct Search
	{
		Engine::LobbyGame Game;
		Engine::LobbyData Where;
		double SecondsLeft = SecondsToAnswer;
	};

	SteamPort& Port() const { return *m_Client->m_Port; }
	void Show();                                      // Brings what others see up to date, as soon as there is a lobby.
	void Lose(const std::string& problem);            // The lobby. Another one is made after a while.
	std::optional<Notice> Read(uint64_t lobby) const; // Nothing: it is of no game of this engine, or somebody lies.

	std::shared_ptr<SteamClient> m_Client;
	uint32_t m_App;

	LobbyTexts m_Wanted;  // What others are to see. Empty: there is to be no lobby.
	LobbyTexts m_Shown;   // What they do see.
	uint64_t m_Lobby = 0; // 0: there is none yet.
	double m_SecondsToWait = 0;
	std::string m_Problem; // Why there is none, once that is known.

	std::optional<Search> m_Search;
	std::optional<Engine::LobbyAnswer> m_Answer;
	uint64_t m_Reading = 0; // The lobby that the user was asked into.
	double m_ReadingLeft = 0;
	std::optional<Notice> m_Invitation;
};

} // namespace Steam
