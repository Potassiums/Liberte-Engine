#pragma once
// Steam in this program: there is one, however many transports use it.
#include "Engine/Network/LobbyService.h"
#include "SteamPort.h"

#include <functional>
#include <memory>
#include <optional>
#include <string_view>

namespace Steam
{

class SteamTransport;
class SteamLobbies;

class SteamClient
{
public:
	// `tell` gets what the user may want to know.
	SteamClient(std::unique_ptr<SteamPort> port, std::function<void(const std::string& message)> tell)
		: m_Port(std::move(port)),
		  m_Tell(std::move(tell))
	{
	}
	~SteamClient() { Stop(); }
	SteamClient(const SteamClient&) = delete;
	SteamClient& operator=(const SteamClient&) = delete;

	// A transport for addresses like "steam:7656119...". Starts Steam if it is not running in this program yet: from
	// then on it shows the user as playing. The transport may outlive Stop, and is of no use then.
	static Engine::Result<std::unique_ptr<Engine::Transport>> Open(
		const std::shared_ptr<SteamClient>& client, uint32_t app);
	// Lobbies on Steam, with the user's friends. It starts Steam when it is first used. It may outlive Stop as well.
	static std::unique_ptr<Engine::LobbyService> OpenLobbies(const std::shared_ptr<SteamClient>& client, uint32_t app);
	void Update();
	void Stop(); // Closes what is open. Open starts it anew.
	bool IsStarted() const { return m_IsStarted; }

private:
	friend SteamTransport;
	friend SteamLobbies;
	Engine::Result<void> Start(uint32_t app);
	void Hand(const SteamNews& news);
	void HandLobbies(const SteamNews& news);
	void End(const std::string& reason);

	std::unique_ptr<SteamPort> m_Port;
	std::function<void(const std::string& message)> m_Tell;
	bool m_IsStarted = false;
	uint32_t m_App = 0;
	std::vector<SteamTransport*> m_Transports;
	SteamTransport* m_Listener = nullptr; // Steam connects to an account, so only one can wait for others.
	std::vector<SteamLobbies*> m_Lobbies;
	bool m_IsMaking = false; // A lobby, for the maker, who may be gone by the time that it is there.
	SteamLobbies* m_Maker = nullptr;
	SteamLobbies* m_Seeker = nullptr; // Who has searched last.
	uint64_t m_Invited = 0;           // The lobby that the user wants to go into. Until a game asks for it.
};

// In words, for whoever plays. `other` is an address.
std::string DescribeEnd(int why, bool wasOpen, const std::string& other);
std::string DescribeNoLobby(int why); // One of LobbyCause.

// "steam:" and the number of an account. Steam has others as well: for groups, for servers, for lobbies.
inline constexpr std::string_view s_AddressStart = "steam:";
std::string AddressOf(uint64_t account);
std::optional<uint64_t> ReadAccount(std::string_view digits);
Engine::Result<uint64_t> ReadAddress(const std::string& address);

} // namespace Steam
