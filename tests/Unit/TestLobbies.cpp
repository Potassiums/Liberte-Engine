// Lobbies of the local network, on this computer only.
#include "Engine/Core/Id.h"
#include "Engine/Network/LobbyKinds.h"
#include "Engine/Network/LocalLobbies.h"
#include "Engine/Network/Packet.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <random>
#include <set>
#include <thread>

using namespace Engine;

namespace
{

const LobbyGame s_Game{"example.punch", 3};

Lobby MakeLobby(LobbyData data, std::string address = "udp:127.0.0.1:7777")
{
	return {.Address = std::move(address), .Name = "Ann", .Members = 1, .Most = 2, .Data = std::move(data)};
}

// Tests of other builds may look for lobbies at the same time, so each needs a text of its own.
std::string Own()
{
	return IdToText(RandomBits());
}

std::vector<Lobby> Ask(
	LocalLobbies& guest, const LobbyGame& game, const LobbyData& where, const std::vector<LocalLobbies*>& hosts)
{
	const Result<void> good = guest.Find(game, where);
	REQUIRE_MESSAGE(good.IsOk(), good.GetError().Message);
	for (int i = 0; i < 1000; i++)
	{
		for (LocalLobbies* host : hosts)
			static_cast<void>(host->Update(1.0 / 60));
		if (const std::optional<LobbyAnswer> answer = guest.Update(1.0 / 60))
		{
			CHECK(answer->Problem == "");
			return answer->Lobbies;
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}
	FAIL("there was no answer");
	return {};
}

std::string ProblemOf(const Result<void>& result)
{
	return result ? "" : result.GetError().Message;
}

} // namespace

TEST_SUITE_BEGIN("Lobbies");

TEST_CASE("A lobby is found by its texts, by those who play the same")
{
	LocalLobbies one, two, guest;
	const std::string test = Own();
	const Lobby first = MakeLobby({{"test", test}, {"code", "K7QX2M"}}),
				second = MakeLobby({{"test", test}, {"code", "ABCDEF"}});
	REQUIRE(one.Open(s_Game, first).IsOk());
	REQUIRE(two.Open(s_Game, second).IsOk());
	const std::vector<LocalLobbies*> hosts = {&one, &two};
	CHECK(Ask(guest, s_Game, {{"test", test}, {"code", "K7QX2M"}}, hosts) == std::vector{first});
	CHECK(Ask(guest, s_Game, {{"test", test}}, hosts).size() == 2);
	CHECK(Ask(guest, s_Game, {{"test", test}, {"code", "K7QX2N"}}, hosts).empty());
	CHECK(Ask(guest, s_Game, {{"test", test}, {"map", ""}}, hosts).empty());
	CHECK(Ask(guest, {"example.punch", 4}, {{"test", test}}, hosts).empty());
	CHECK(Ask(guest, {"example.kick", 3}, {{"test", test}}, hosts).empty());

	// It changes, and goes.
	Lobby full = second;
	full.Members = 2;
	full.Data["map"] = "Straße";
	REQUIRE(two.Open(s_Game, full).IsOk());
	CHECK(Ask(guest, s_Game, {{"test", test}, {"code", "ABCDEF"}}, hosts) == std::vector{full});
	CHECK(Ask(two, s_Game, {{"test", test}, {"code", "ABCDEF"}}, hosts) == std::vector{full}); // One's own.
	two.Close();
	CHECK(Ask(guest, s_Game, {{"test", test}}, {&one}) == std::vector{first});

	// Only the last search is answered.
	REQUIRE(guest.Find(s_Game, {{"test", "nothing"}}).IsOk());
	CHECK(Ask(guest, s_Game, {{"test", test}}, {&one}) == std::vector{first});
	for (int i = 0; i < 100; i++)
		CHECK(!guest.Update(0.1));
}

TEST_CASE("What a lobby cannot carry is refused with a reason")
{
	LocalLobbies lobbies;
	const auto open = [&](LobbyData data) { return ProblemOf(lobbies.Open(s_Game, MakeLobby(std::move(data)))); };
	CHECK(open({{"", "a"}}) ==
		  "'' is not a valid name for a text of a lobby. It has to be 1 to 32 bytes long, without line breaks");
	CHECK(open({{"a\nb", "a"}}).find("without line breaks") != std::string::npos);
	CHECK(
		open({{"a", std::string(129, 'x')}}) == "the text 'a' of a lobby has to be a single line of at most 128 bytes");
	CHECK(open({{"a", "\xFF"}}).find("the text 'a' of a lobby has to be a single line") != std::string::npos);
	LobbyData many;
	for (int i = 0; i < 17; i++)
		many[std::to_string(i)] = "x";
	CHECK(open(many) == "a lobby can have at most 16 texts, not 17");
	many.clear();
	for (int i = 0; i < 6; i++)
		many[std::to_string(i)] = std::string(128, 'x');
	CHECK(open(many) == "the texts of a lobby have 774 bytes together, but at most 700 are allowed");
	CHECK(ProblemOf(lobbies.Find(s_Game, many)) != "");
	CHECK(ProblemOf(lobbies.Open(s_Game, MakeLobby({}, ""))) != "");
	const Result<std::unique_ptr<LobbyService>> none = OpenLobbies(MakeEngineLobbies(), "steam");
	REQUIRE(!none.IsOk());
	CHECK(none.GetError().Message == "there is no lobby service 'steam'. The services are 'local'");
	CHECK(OpenLobbies(MakeEngineLobbies(), "local").IsOk());

	// The largest that is allowed gets through.
	many.clear();
	many["test"] = Own();
	for (int i = 0; i < 6; i++)
		many[std::to_string(i)] = std::string(i < 5 ? 128 : 34, 'x'); // 700 bytes with the names.
	Lobby largest = MakeLobby(many, "udp:" + std::string(96, '1'));
	largest.Name = std::string(64, 'n');
	REQUIRE(open(many) == "");
	REQUIRE(lobbies.Open({std::string(200, 'g'), 1}, largest).IsOk());
	LocalLobbies guest;
	CHECK(Ask(guest, {std::string(200, 'g'), 1}, many, {&lobbies}) == std::vector{largest});
}

TEST_CASE("Codes are easy to read and always others")
{
	std::set<std::string> codes;
	for (int i = 0; i < 1000; i++)
	{
		const std::string code = MakeLobbyCode();
		CHECK(code.size() == 6);
		CHECK(code.find_first_not_of("23456789ABCDEFGHJKMNPQRSTUVWXYZ") == std::string::npos);
		codes.insert(code);
	}
	CHECK(codes.size() > 990);
}

TEST_CASE("What strangers send to those who look for lobbies, and to those who have one, does no harm")
{
	// Somebody who answers whatever is asked, a little wrong each time.
	const UdpUse use;
	std::optional<UdpSocket> liar;
	for (uint16_t i = 0; i < LocalLobbies::PortCount && !liar; i++)
		if (Result<UdpSocket> open =
				UdpSocket::Open(UdpAddress::ThisComputer(static_cast<uint16_t>(LocalLobbies::FirstPort + i))))
			liar = open.Take();
	REQUIRE(liar);
	const std::string test = Own();
	const Lobby lobby = MakeLobby({{"test", test}});
	LocalLobbies host, guest;
	REQUIRE(host.Open(s_Game, lobby).IsOk());
	REQUIRE(guest.Find(s_Game, {{"test", test}}).IsOk());

	std::mt19937 random(5);
	const auto damage = [&](std::vector<std::byte> bytes)
	{
		for (uint32_t count = random() % 4; count > 0 && !bytes.empty(); count--)
			bytes[random() % bytes.size()] = static_cast<std::byte>(random());
		if (random() % 4 == 0)
			bytes.resize(random() % (bytes.size() + 20));
		return bytes;
	};
	std::vector<std::byte> question;
	uint64_t number = 0;
	UdpAddress from;
	for (int i = 0; i < 1000 && number == 0; i++)
	{
		if (std::optional<std::vector<std::byte>> bytes = liar->Receive(from))
		{
			PacketReader packet(*bytes);
			packet.Bits(32 + 8 + 1); // What it is.
			const uint64_t its = packet.Bits(32);
			if (packet.Text() == s_Game.Id && packet.Unsigned() == s_Game.Version && packet.Unsigned() == 1 &&
				packet.Text() == "test" && packet.Text() == test)
			{
				number = its;
				question = std::move(*bytes);
			}
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}
	REQUIRE(number != 0);
	size_t count = 0;
	for (int i = 0; i < 20'000; i++)
	{
		PacketWriter answer;
		answer.Bits(0x4C4E4C42, 32);
		answer.Bits(1, 8);
		answer.Bits(1, 1);
		answer.Bits(number, 32);
		answer.Bits(random(), 64);
		answer.Text("udp:127.0.0.1:1");
		answer.Text("Mallory");
		answer.Unsigned(1);
		answer.Unsigned(2);
		answer.Unsigned(1);
		answer.Text("test");
		answer.Text(test);
		liar->Send(from, damage(answer.Take()));
		liar->Send(
			UdpAddress::ThisComputer(static_cast<uint16_t>(LocalLobbies::FirstPort + random() % 8)), damage(question));
		if (i % 50 == 0)
		{
			static_cast<void>(host.Update(0.001));
			if (const std::optional<LobbyAnswer> answered = guest.Update(0.001))
				count = answered->Lobbies.size();
		}
	}
	for (int i = 0; i < 200 && count == 0; i++)
	{
		static_cast<void>(host.Update(0.01));
		if (const std::optional<LobbyAnswer> answered = guest.Update(0.01))
			count = answered->Lobbies.size();
	}
	CHECK(count > 0);
	CHECK(count <= 200); // However many somebody makes up.
	const std::vector<Lobby> found = Ask(guest, s_Game, {{"test", test}}, {&host});
	CHECK(found == std::vector{lobby});
}

TEST_SUITE_END();
