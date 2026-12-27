// The Steam plugin without Steam, for programs on this computer: everything of it but the file with Valve's functions,
// for which this stands in. So two editors can be tried with it where there is no second account, and where nobody's
// friends may see them play.
//
// The environment variable LOCAL_STEAM says which eight ports are theirs and who this one is: "47700:Ann". Whoever is
// at one of these ports is a friend of all others, and says yes to every invitation at once.
#include "Engine/Network/Packet.h"
#include "Engine/Network/UdpSocket.h"
#include "SteamSdk.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <format>
#include <optional>
#include <utility>

namespace Steam
{

using namespace Engine;

namespace
{

constexpr uint64_t s_FirstAccount = 76561197960265801, s_FirstLobby = 109775240917155840;
constexpr size_t s_Accounts = 8;
constexpr size_t s_MostInPacket = 1000; // Bytes of a message. The rest goes with the next.
using Clock = std::chrono::steady_clock;

enum class What : uint8_t
{
	Here, // Again and again. The answer to the first one is all that is known of lobbies.
	Bye,
	Ask, // To connect.
	Accept,
	Close,
	Part, // Of a message.
	LobbyText,
	LobbyGone,
	Invite,
	Count,
};

class LocalSteam final : public SteamPort
{
public:
	Result<void> Start(uint32_t app) override
	{
		std::string own;
#ifdef _MSC_VER
		char* value = nullptr;
		size_t size = 0;
		if (_dupenv_s(&value, &size, "LOCAL_STEAM") == 0 && value)
			own = value;
		std::free(value);
#else
		if (const char* value = std::getenv("LOCAL_STEAM"))
			own = value;
#endif
		const size_t colon = own.find(':');
		if (colon == std::string::npos)
			return Error{"Steam is not running on this computer. Start it, sign in, and try again"};
		m_FirstPort = static_cast<uint16_t>(std::atoi(own.c_str()));
		m_Name = own.substr(colon + 1);
		m_App = app;
		for (m_Me = 0; m_Me < s_Accounts; m_Me++)
			if (Result<UdpSocket> open = UdpSocket::Open(AddressAt(m_Me)))
			{
				m_Socket = open.Take();
				SayHere();
				return {};
			}
		return Error{"all accounts of the local Steam are taken"};
	}
	void Stop() override
	{
		TellAll(Begin(What::Bye));
		m_Socket.Close();
		m_Others = {};
		m_Lines.clear();
		m_Lobbies.clear();
		m_Search.reset();
		m_News.clear();
	}
	uint64_t Me() const override { return s_FirstAccount + m_Me; }

	bool Update(std::vector<SteamNews>& news) override
	{
		if (Clock::now() - m_SaidHere > std::chrono::milliseconds(200))
			SayHere();
		UdpAddress from;
		while (const std::optional<std::vector<std::byte>> bytes = m_Socket.Receive(from))
			if (from.Port >= m_FirstPort && from.Port < m_FirstPort + s_Accounts)
				Take(from.Port - m_FirstPort, *bytes);
		for (auto& [id, line] : m_Lines)
			if (!line.IsOver && !m_Others[line.Who].IsHere() && Clock::now() - line.Began > std::chrono::seconds(2))
				End(id, line, line.IsOpen ? Cause::OtherIsSilent : Cause::NoAnswer);
		// Steam takes a moment as well. In this one whoever has just come hears of the lobbies of all others.
		if (m_Search && Clock::now() - m_Search->second > std::chrono::milliseconds(300))
			AnswerSearch(std::exchange(m_Search, {})->first);
		news.insert(news.end(), m_News.begin(), m_News.end());
		m_News.clear();
		return true;
	}

	// --- connections ---
	bool Listen() override { return true; }
	SteamConnection Connect(uint64_t other) override
	{
		const size_t who = other - s_FirstAccount;
		m_Lines[++m_LastLine] = {.Who = who < s_Accounts ? who : m_Me, .Began = Clock::now()};
		PacketWriter packet = Begin(What::Ask);
		packet.Unsigned(m_LastLine);
		if (who < s_Accounts)
			Send(who, packet);
		return m_LastLine;
	}
	bool Accept(SteamConnection connection) override
	{
		Line& line = m_Lines.at(connection);
		if (line.IsOver)
			return false;
		line.IsOpen = true;
		PacketWriter packet = Begin(What::Accept);
		packet.Unsigned(line.Theirs);
		packet.Unsigned(connection);
		Send(line.Who, packet);
		m_News.push_back({.What = SteamNews::Kind::Opened, .Connection = connection});
		return true;
	}
	void Close(SteamConnection connection, int why) override
	{
		const Line& line = m_Lines.at(connection);
		if (line.Theirs != 0 && !line.IsOver)
		{
			PacketWriter packet = Begin(What::Close);
			packet.Unsigned(line.Theirs);
			packet.Signed(why);
			Send(line.Who, packet);
		}
		m_Lines.erase(connection);
	}
	SendResult Send(
		SteamConnection connection, uint16_t lane, bool isReliable, std::span<const std::byte> bytes) override
	{
		const Line& line = m_Lines.at(connection);
		if (line.IsOver)
			return SendResult::Gone;
		do
		{
			const size_t count = std::min(bytes.size(), s_MostInPacket);
			PacketWriter packet = Begin(What::Part);
			packet.Unsigned(line.Theirs);
			packet.Unsigned(lane);
			packet.Bool(isReliable);
			packet.Bool(count == bytes.size()); // The last part.
			packet.Bytes(bytes.first(count));
			Send(line.Who, packet);
			bytes = bytes.subspan(count);
		} while (!bytes.empty());
		return SendResult::Sent;
	}
	void Flush(SteamConnection) override {}
	void Receive(SteamConnection connection, std::vector<SteamMessage>& messages) override
	{
		for (SteamMessage& message : std::exchange(m_Lines.at(connection).Inbox, {}))
			messages.push_back(std::move(message));
	}
	ConnectionNumbers Numbers(SteamConnection) const override { return {}; }

	// --- people ---
	std::string MyName() const override { return m_Name; }
	std::vector<SteamFriend> Friends() const override
	{
		std::vector<SteamFriend> all{{.Id = s_FirstAccount + 99, .Name = "Zoe"}}; // Who never plays.
		for (size_t i = 0; i < s_Accounts; i++)
			if (m_Others[i].IsHere())
				all.push_back({.Id = s_FirstAccount + i,
					.Name = m_Others[i].Name,
					.IsOnline = true,
					.IsPlaying = m_Others[i].App == m_App});
		return all;
	}

	// --- lobbies: everybody knows all of them ---
	void CreateLobby() override
	{
		const uint64_t lobby = s_FirstLobby + m_Me * 1000 + ++m_LastLobby;
		m_Lobbies[lobby];
		m_News.push_back({.What = SteamNews::Kind::LobbyMade, .Lobby = lobby});
	}
	void LeaveLobby(uint64_t lobby) override
	{
		m_Lobbies.erase(lobby);
		PacketWriter packet = Begin(What::LobbyGone);
		packet.Unsigned(lobby);
		TellAll(packet);
	}
	void FindLobbies(const LobbyTexts& where) override { m_Search = {where, Clock::now()}; }
	void ReadLobby(uint64_t lobby) override
	{
		m_News.push_back({.What = SteamNews::Kind::LobbyRead,
			.Why = m_Lobbies.contains(lobby) ? 0 : LobbyCause::Failed,
			.Lobby = lobby});
	}
	std::string LobbyText(uint64_t lobby, const std::string& key) const override
	{
		const auto found = m_Lobbies.find(lobby);
		if (found == m_Lobbies.end())
			return "";
		const auto text = found->second.find(key);
		return text == found->second.end() ? "" : text->second;
	}
	bool SetLobbyText(uint64_t lobby, const std::string& key, const std::string& text) override
	{
		m_Lobbies.at(lobby)[key] = text;
		TellAll(LobbyPacket(lobby, key, text));
		return true;
	}
	bool InviteToLobby(uint64_t lobby, uint64_t user) override
	{
		PacketWriter packet = Begin(What::Invite);
		packet.Unsigned(lobby);
		if (const size_t who = user - s_FirstAccount; who < s_Accounts)
			Send(who, packet);
		return true;
	}

private:
	struct Other
	{
		std::string Name;
		uint32_t App = 0;
		std::optional<Clock::time_point> Heard;

		bool IsHere() const { return Heard && Clock::now() - *Heard < std::chrono::seconds(3); }
	};
	struct Line // A connection.
	{
		size_t Who = 0;
		uint64_t Theirs = 0; // What they call it. 0: they have not answered yet.
		Clock::time_point Began;
		bool IsOpen = false;
		bool IsOver = false;
		std::map<uint16_t, std::vector<std::byte>> Parts; // Of what is on its way, by lane.
		std::vector<SteamMessage> Inbox;
	};

	UdpAddress AddressAt(size_t who) const
	{
		return UdpAddress::ThisComputer(static_cast<uint16_t>(m_FirstPort + who));
	}
	static PacketWriter Begin(What what)
	{
		PacketWriter packet;
		packet.Bits(static_cast<uint64_t>(what), 8);
		return packet;
	}
	void Send(size_t who, const PacketWriter& packet) { m_Socket.Send(AddressAt(who), packet.Written()); }
	void TellAll(const PacketWriter& packet)
	{
		for (size_t i = 0; i < s_Accounts; i++)
			if (i != m_Me)
				Send(i, packet);
	}
	static PacketWriter LobbyPacket(uint64_t lobby, const std::string& key, const std::string& text)
	{
		PacketWriter packet = Begin(What::LobbyText);
		packet.Unsigned(lobby);
		packet.Text(key);
		packet.Text(text);
		return packet;
	}
	void SayHere()
	{
		m_SaidHere = Clock::now();
		PacketWriter packet = Begin(What::Here);
		packet.Text(m_Name);
		packet.Unsigned(m_App);
		TellAll(packet);
	}
	void AnswerSearch(const LobbyTexts& where)
	{
		SteamNews news{.What = SteamNews::Kind::LobbiesFound};
		for (const auto& [id, texts] : m_Lobbies)
			if (std::ranges::all_of(where, [&](const auto& text) { return LobbyText(id, text.first) == text.second; }))
				news.Lobbies.push_back(id);
		m_News.push_back(std::move(news));
	}
	void End(SteamConnection id, Line& line, int why)
	{
		line.IsOver = true;
		m_News.push_back({.What = SteamNews::Kind::Closed, .Connection = id, .Why = why});
	}
	Line* FindLine(size_t who, uint64_t id)
	{
		const auto found = m_Lines.find(static_cast<SteamConnection>(id));
		return found != m_Lines.end() && found->second.Who == who ? &found->second : nullptr;
	}

	void Take(size_t who, std::span<const std::byte> bytes)
	{
		PacketReader packet(bytes);
		const auto what = static_cast<What>(packet.Bits(8));
		if (what == What::Here)
		{
			const bool isNew = !m_Others[who].IsHere();
			m_Others[who].Name = packet.Text();
			m_Others[who].App = static_cast<uint32_t>(packet.Unsigned());
			m_Others[who].Heard = Clock::now();
			for (const auto& [lobby, texts] : m_Lobbies)
				if (isNew && (lobby - s_FirstLobby) / 1000 == m_Me)
					for (const auto& [key, text] : texts)
						Send(who, LobbyPacket(lobby, key, text));
			return;
		}
		if (what == What::Bye)
		{
			m_Others[who] = {};
			for (auto& [id, line] : m_Lines)
				if (line.Who == who && !line.IsOver)
					End(id, line, Cause::OtherIsSilent);
			return;
		}
		const uint64_t about = packet.Unsigned(); // A connection as it is called here, or a lobby.
		Line* line = FindLine(who, about);
		switch (what)
		{
		case What::Ask:
			m_Lines[++m_LastLine] = {.Who = who, .Theirs = about, .Began = Clock::now()};
			m_News.push_back({.What = SteamNews::Kind::Asked, .Connection = m_LastLine});
			break;
		case What::Accept:
			if (!line)
				break; // Given up meanwhile.
			line->Theirs = packet.Unsigned();
			line->IsOpen = true;
			m_News.push_back({.What = SteamNews::Kind::Opened, .Connection = static_cast<SteamConnection>(about)});
			break;
		case What::Close:
			if (line && !line->IsOver)
				End(static_cast<SteamConnection>(about), *line, static_cast<int>(packet.Signed()));
			break;
		case What::Part:
		{
			if (!line)
				break;
			const auto lane = static_cast<uint16_t>(packet.Unsigned());
			const bool isReliable = packet.Bool(), isLast = packet.Bool();
			const std::vector<std::byte> part = packet.Bytes();
			std::vector<std::byte>& all = line->Parts[lane];
			all.insert(all.end(), part.begin(), part.end());
			if (isLast)
				line->Inbox.push_back({.Lane = lane, .IsReliable = isReliable, .Bytes = std::exchange(all, {})});
			break;
		}
		case What::LobbyText:
		{
			const std::string key = packet.Text();
			m_Lobbies[about][key] = packet.Text();
			break;
		}
		case What::LobbyGone:
			m_Lobbies.erase(about);
			break;
		case What::Invite:
			m_News.push_back({.What = SteamNews::Kind::Invited, .Lobby = about});
			break;
		default:
			break;
		}
	}

	UdpUse m_Use;
	UdpSocket m_Socket;
	uint16_t m_FirstPort = 0;
	size_t m_Me = 0;
	std::string m_Name;
	uint32_t m_App = 0;
	Clock::time_point m_SaidHere;
	std::array<Other, s_Accounts> m_Others;
	std::map<SteamConnection, Line> m_Lines;
	SteamConnection m_LastLine = 0;
	std::map<uint64_t, LobbyTexts> m_Lobbies;
	uint64_t m_LastLobby = 0;
	std::optional<std::pair<LobbyTexts, Clock::time_point>> m_Search;
	std::vector<SteamNews> m_News;
};

} // namespace

std::unique_ptr<SteamPort> MakeSteamSdk()
{
	return std::make_unique<LocalSteam>();
}

} // namespace Steam
