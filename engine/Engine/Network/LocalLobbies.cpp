#include "Engine/Network/LocalLobbies.h"

#include "Engine/Core/Id.h"
#include "Engine/Core/Text.h"
#include "Engine/Network/Packet.h"

#include <algorithm>
#include <format>
#include <utility>

namespace Engine
{

namespace
{

constexpr uint64_t s_Magic = 0x4C4E4C42;
constexpr uint64_t s_Protocol = 1; // Goes up whenever one of the packets is written in another way.
enum class PacketKind : uint8_t
{
	Question,
	Answer,
};

constexpr size_t s_LongestGame = 200;
constexpr size_t s_LongestAddress = 100;
constexpr size_t s_LongestName = 64;
constexpr double s_SecondsBetweenQuestions = 0.3; // One can get lost.
constexpr int s_MostQuestions = 3;
// Nobody asks that often. It keeps a lobby from being used to flood somebody with answers.
constexpr double s_AnswersASecond = 50;
constexpr size_t s_MostFound = 200;
constexpr int s_MostPacketsAtOnce = 500;

void Begin(PacketWriter& packet, PacketKind kind)
{
	packet.Bits(s_Magic, 32);
	packet.Bits(s_Protocol, 8);
	packet.Bits(static_cast<uint64_t>(kind), 1);
}

// False: it is something else, and nobody's mistake.
bool Begin(PacketReader& packet, PacketKind kind)
{
	return packet.Bits(32) == s_Magic && packet.Bits(8) == s_Protocol && packet.Bits(1) == static_cast<uint64_t>(kind);
}

void Write(PacketWriter& packet, const LobbyData& data)
{
	packet.Unsigned(data.size());
	for (const auto& [key, text] : data)
	{
		packet.Text(key);
		packet.Text(text);
	}
}

LobbyData ReadData(PacketReader& packet)
{
	LobbyData data;
	const uint64_t count = packet.Unsigned();
	if (count > LobbyService::MostTexts)
		packet.Fail("it contains too many texts");
	for (uint64_t i = 0; i < count && packet.IsGood(); i++)
	{
		const std::string key = packet.Text(LobbyService::LongestKey);
		data[key] = packet.Text(LobbyService::LongestText);
	}
	if (const Result<void> good = CheckLobbyData(data); !good && packet.IsGood())
		packet.Fail(good.GetError().Message);
	return data;
}

} // namespace

// --- to be found -----------------------------------------------------------------------------------------------------

Result<void> LocalLobbies::Open(const LobbyGame& game, const Lobby& lobby)
{
	if (const Result<void> good = CheckLobbyData(lobby.Data); !good)
		return good;
	if (lobby.Address.empty() || lobby.Address.size() > s_LongestAddress)
		return Error{std::format("'{}' is not an address that a lobby can use", lobby.Address)};
	// Others could do nothing with it, so they are not even heard.
	const bool isForThisComputer =
		IsOnlyThisComputer() || lobby.Address.starts_with("memory:") || lobby.Address.starts_with("udp:127.");
	if (!m_Door || m_IsForThisComputer != isForThisComputer)
	{
		m_Door.reset();
		for (uint16_t i = 0; i < PortCount && !m_Door; i++)
		{
			const auto port = static_cast<uint16_t>(FirstPort + i);
			if (Result<UdpSocket> open =
					UdpSocket::Open(isForThisComputer ? UdpAddress::ThisComputer(port) : UdpAddress{0, port}))
				m_Door = open.Take();
		}
		if (!m_Door)
			return Error{
				std::format("the ports {} to {} are all in use on this computer, so the lobby could not be found",
					FirstPort, FirstPort + PortCount - 1)};
		m_IsForThisComputer = isForThisComputer;
		m_Id = RandomBits();
	}
	m_Game = {CleanLine(game.Id, s_LongestGame), game.Version};
	m_Lobby = lobby;
	m_Lobby.Name = CleanLine(lobby.Name, s_LongestName);
	return {};
}

void LocalLobbies::Close()
{
	m_Door.reset();
}

void LocalLobbies::AnswerQuestions(double seconds)
{
	m_AnswersLeft = std::min(m_AnswersLeft + s_AnswersASecond * seconds, s_AnswersASecond);
	UdpAddress from;
	for (int i = 0; i < s_MostPacketsAtOnce; i++)
	{
		const std::optional<std::vector<std::byte>> bytes = m_Door->Receive(from);
		if (!bytes)
			return;
		PacketReader packet(*bytes);
		if (!Begin(packet, PacketKind::Question))
			continue;
		const uint64_t number = packet.Bits(32);
		const std::string game = packet.Text(s_LongestGame);
		const uint64_t version = packet.Unsigned();
		const LobbyData where = ReadData(packet);
		if (!packet.Finish() || game != m_Game.Id || version != m_Game.Version || !HasAll(m_Lobby.Data, where) ||
			m_AnswersLeft < 1)
			continue;
		m_AnswersLeft -= 1;
		PacketWriter answer;
		Begin(answer, PacketKind::Answer);
		answer.Bits(number, 32);
		answer.Bits(m_Id, 64);
		answer.Text(m_Lobby.Address);
		answer.Text(m_Lobby.Name);
		answer.Unsigned(m_Lobby.Members);
		answer.Unsigned(m_Lobby.Most);
		Write(answer, m_Lobby.Data);
		m_Door->Send(from, answer.Written());
	}
}

// --- to find ---------------------------------------------------------------------------------------------------------

Result<void> LocalLobbies::Find(const LobbyGame& game, const LobbyData& where)
{
	if (const Result<void> good = CheckLobbyData(where); !good)
		return good;
	Search search{.Game = {CleanLine(game.Id, s_LongestGame), game.Version},
		.Where = where,
		.Number = static_cast<uint32_t>(RandomBits())};
	Result<UdpSocket> here = UdpSocket::Open(UdpAddress::ThisComputer(0));
	if (!here)
		return here.GetError();
	search.Sockets.push_back(here.Take());
	// One for each network: what goes to everybody leaves through one of them only, and that may be the wrong one where
	// there is a VPN.
	if (!IsOnlyThisComputer())
		for (const UdpAddress& own : OwnAddresses())
			if (Result<UdpSocket> open = UdpSocket::Open(own))
				search.Sockets.push_back(open.Take());
	m_Search = std::move(search);
	Ask();
	return {};
}

void LocalLobbies::Ask()
{
	m_Search->Asked++;
	PacketWriter question;
	Begin(question, PacketKind::Question);
	question.Bits(m_Search->Number, 32);
	question.Text(m_Search->Game.Id);
	question.Unsigned(m_Search->Game.Version);
	Write(question, m_Search->Where);
	for (size_t i = 0; i < m_Search->Sockets.size(); i++)
		for (uint16_t at = 0; at < PortCount; at++)
		{
			const auto port = static_cast<uint16_t>(FirstPort + at);
			m_Search->Sockets[i].Send(
				i == 0 ? UdpAddress::ThisComputer(port) : UdpAddress::Everybody(port), question.Written());
		}
}

void LocalLobbies::TakeAnswer(std::span<const std::byte> bytes, const UdpAddress& from)
{
	PacketReader packet(bytes);
	if (!Begin(packet, PacketKind::Answer) || packet.Bits(32) != m_Search->Number)
		return;
	const uint64_t id = packet.Bits(64);
	Lobby lobby;
	lobby.Address = CleanLine(packet.Text(s_LongestAddress), s_LongestAddress);
	lobby.Name = CleanLine(packet.Text(s_LongestName), s_LongestName);
	const uint64_t members = packet.Unsigned();
	const uint64_t most = packet.Unsigned();
	lobby.Data = ReadData(packet);
	if (!packet.Finish() || members > UINT32_MAX || most > UINT32_MAX || !HasAll(lobby.Data, m_Search->Where) ||
		std::ranges::find(m_Search->Known, id) != m_Search->Known.end() || m_Search->Known.size() >= s_MostFound)
		return;
	lobby.Members = static_cast<uint32_t>(members);
	lobby.Most = static_cast<uint32_t>(most);
	// A computer in several networks cannot know by which of its addresses it is reached from here. The answer has come
	// from the right one.
	constexpr std::string_view udp = "udp:";
	const size_t port = lobby.Address.rfind(':');
	if (!from.IsThisComputer() && lobby.Address.starts_with(udp) && port >= udp.size())
		lobby.Address = std::string(udp) + from.HostText() + lobby.Address.substr(port);
	m_Search->Known.push_back(id);
	m_Search->Answer.Lobbies.push_back(std::move(lobby));
}

std::optional<LobbyAnswer> LocalLobbies::Update(double seconds)
{
	if (m_Door)
		AnswerQuestions(seconds);
	if (!m_Search)
		return {};
	UdpAddress from;
	for (UdpSocket& socket : m_Search->Sockets)
	{
		for (int i = 0; i < s_MostPacketsAtOnce; i++)
			if (const std::optional<std::vector<std::byte>> bytes = socket.Receive(from))
				TakeAnswer(*bytes, from);
			else
				break;
	}
	m_Search->Seconds += seconds;
	if (m_Search->Seconds >= SecondsToFind)
	{
		LobbyAnswer answer = std::move(m_Search->Answer);
		m_Search.reset();
		return answer;
	}
	if (m_Search->Asked < s_MostQuestions && m_Search->Seconds >= m_Search->Asked * s_SecondsBetweenQuestions)
		Ask();
	return {};
}

} // namespace Engine
