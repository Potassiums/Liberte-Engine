#pragma once
// Lobbies in the local network. Nobody keeps a list: who looks for one asks everybody, and those who have one answer.
#include "Engine/Network/LobbyService.h"
#include "Engine/Network/UdpSocket.h"

#include <span>

namespace Engine
{

class LocalLobbies final : public LobbyService
{
public:
	// Who has a lobby listens at the first of these that is free: so many games on one computer can have one.
	static constexpr uint16_t FirstPort = 47623, PortCount = 8;
	static constexpr double SecondsToFind = 1;

	Result<void> Open(const LobbyGame& game, const Lobby& lobby) override;
	void Close() override;
	Result<void> Find(const LobbyGame& game, const LobbyData& where) override;
	std::optional<LobbyAnswer> Update(double seconds) override;

private:
	struct Search
	{
		LobbyGame Game;
		LobbyData Where;
		uint32_t Number = 0; // Comes back with the answers.
		double Seconds = 0;
		int Asked = 0;
		std::vector<UdpSocket> Sockets; // The first one is for this computer, the others for its networks.
		std::vector<uint64_t> Known;
		LobbyAnswer Answer;
	};

	void AnswerQuestions(double seconds);
	void Ask();
	void TakeAnswer(std::span<const std::byte> bytes, const UdpAddress& from);

	UdpUse m_Use;
	LobbyGame m_Game;
	Lobby m_Lobby;
	uint64_t m_Id = 0; // So that it is not found twice in two networks.
	std::optional<UdpSocket> m_Door;
	bool m_IsForThisComputer = false; // The door is.
	double m_AnswersLeft = 0;
	std::optional<Search> m_Search;
};

} // namespace Engine
