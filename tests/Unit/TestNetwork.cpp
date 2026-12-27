#include "Engine/Core/Log.h"
#include "Engine/Network/BadNetwork.h"
#include "Engine/Network/MemoryTransport.h"
#include "Engine/Network/NetworkSession.h"
#include "Engine/Network/Packet.h"

#include "Unit/TransportContract.h"

#include <doctest/doctest.h>

#include <functional>
#include <random>

using namespace Engine;
using namespace Tests;

namespace
{

const NetworkConditions s_Terrible{.Delay = 200, .Jitter = 50, .Loss = 0.2f, .Doubled = 0.1f, .Swapped = 0.2f};

SessionSettings Settings(std::string name)
{
	return {.Game = "example.punch", .Version = 3, .Content = 42, .Name = std::move(name)};
}

// One who plays, and all they were told.
struct Player
{
	std::unique_ptr<NetworkSession> Session;
	BadNetwork* Way = nullptr;
	std::vector<SessionEvent> Heard;
	std::string Story; // The same in short: "+1 +2 2:hello -2(Left)".

	void Receive(double seconds)
	{
		for (SessionEvent& event : Session->Receive(seconds))
		{
			if (!Story.empty())
				Story += ' ';
			switch (event.What)
			{
			case SessionEvent::Kind::Joined:
				Story += std::format("+{}", event.Peer);
				break;
			case SessionEvent::Kind::Left:
				Story += std::format("-{}({})", event.Peer, static_cast<int>(event.Cause));
				break;
			case SessionEvent::Kind::Message:
				Story += std::format("{}:{}", event.Peer, ToText(event.Bytes));
				break;
			case SessionEvent::Kind::Ended:
				Story += "end";
				break;
			}
			Heard.push_back(std::move(event));
		}
	}
	std::vector<std::string> MessagesFrom(PeerId peer, uint8_t channel = 0) const
	{
		std::vector<std::string> texts;
		for (const SessionEvent& event : Heard)
			if (event.What == SessionEvent::Kind::Message && event.Peer == peer && event.Channel == channel)
				texts.push_back(ToText(event.Bytes));
		return texts;
	}
	const SessionEvent& Last() const
	{
		REQUIRE(!Heard.empty());
		return Heard.back();
	}
};

struct Party
{
	explicit Party(const NetworkConditions& conditions = {}, uint64_t seed = 1)
		: Conditions(conditions),
		  Seed(seed)
	{
	}

	Player& Add(SessionSettings settings)
	{
		auto way = std::make_unique<BadNetwork>(
			std::make_unique<MemoryTransport>(Network), Conditions, Seed * 100 + Players.size());
		Player& player = *Players.emplace_back(std::make_unique<Player>());
		player.Way = way.get();
		player.Session = std::make_unique<NetworkSession>(std::move(way), std::move(settings));
		return player;
	}
	Player& Host(SessionSettings settings = Settings("Host"))
	{
		Player& host = Add(std::move(settings));
		REQUIRE(host.Session->StartHosting("memory:host").IsOk());
		return host;
	}
	Player& Guest(SessionSettings settings = Settings("Guest"))
	{
		Player& guest = Add(std::move(settings));
		REQUIRE(guest.Session->Join("memory:host").IsOk());
		return guest;
	}
	void Run(double seconds)
	{
		for (double at = 0; at < seconds; at += s_Step)
			for (const std::unique_ptr<Player>& player : Players)
				if (player->Session)
				{
					player->Receive(s_Step);
					player->Session->Flush();
				}
	}

	NetworkConditions Conditions;
	uint64_t Seed;
	std::shared_ptr<MemoryNetwork> Network = std::make_shared<MemoryNetwork>();
	std::vector<std::unique_ptr<Player>> Players;
};

void Say(Player& player, PeerId to, std::string_view text, SendWay way = SendWay::Reliable, uint8_t channel = 0)
{
	const Result<void> good = player.Session->Send(to, way, ToBytes(text), channel);
	REQUIRE_MESSAGE(good.IsOk(), good.GetError().Message);
}

} // namespace

TEST_SUITE_BEGIN("Network");

TEST_CASE("A transport within a process keeps to what all transports promise")
{
	const auto network = std::make_shared<MemoryNetwork>();
	CheckContract([&] { return std::make_unique<MemoryTransport>(network); });
}

TEST_CASE("A bad network keeps to what all transports promise")
{
	const auto network = std::make_shared<MemoryNetwork>();
	CheckContract([&, seed = uint64_t{0}]() mutable
		{ return std::make_unique<BadNetwork>(std::make_unique<MemoryTransport>(network), s_Terrible, ++seed); });
}

TEST_CASE("A bad network is as bad as was asked for")
{
	const auto network = std::make_shared<MemoryNetwork>();
	const auto count = [&](const NetworkConditions& conditions, Delivery way)
	{
		Pair pair([&] { return std::make_unique<BadNetwork>(std::make_unique<MemoryTransport>(network), conditions); });
		for (int i = 0; i < 10000; i++)
			REQUIRE(pair.B->Send(pair.OfB, 0, way, ToBytes(std::to_string(i))).IsOk());
		pair.Run(60);
		return pair.AtA;
	};
	CHECK(count({}, Delivery::Unreliable).size() == 10000);
	const size_t left = count({.Loss = 0.2f}, Delivery::Unreliable).size();
	CHECK(left > 7800);
	CHECK(left < 8200);
	CHECK(count({.Loss = 0.2f}, Delivery::Reliable).size() == 10000);
	const size_t doubled = count({.Doubled = 0.1f}, Delivery::Unreliable).size();
	CHECK(doubled > 10800);
	CHECK(doubled < 11200);
	int overtaken = 0, highest = -1;
	for (const TransportEvent& event : count({.Swapped = 0.2f}, Delivery::Unreliable))
	{
		const int number = std::stoi(ToText(event.Bytes));
		overtaken += number < highest;
		highest = std::max(highest, number);
	}
	CHECK(overtaken > 1800);
	CHECK(overtaken < 2200);

	Pair slow(
		[&]
		{
			return std::make_unique<BadNetwork>(
				std::make_unique<MemoryTransport>(network), NetworkConditions{.Delay = 200});
		});
	REQUIRE(slow.B->Send(slow.OfB, 0, Delivery::Reliable, ToBytes("hello")).IsOk());
	CHECK(slow.B->Numbers(slow.OfB).BytesWaiting == 5);
	slow.Run(0.18);
	CHECK(slow.AtA.empty());
	slow.Run(0.05);
	CHECK(slow.AtA.size() == 1);
	CHECK(slow.B->Numbers(slow.OfB).BytesWaiting == 0);
}

TEST_CASE("Players come together, talk and go")
{
	Party party;
	Player& host = party.Host();
	CHECK(host.Session->Address() == "memory:host");
	Player& anna = party.Guest(Settings("Anna"));
	CHECK(anna.Session->State() == SessionState::Joining);
	CHECK(!anna.Session->Send(1, SendWay::Reliable, {}).IsOk());
	party.Run(0.1);
	Player& ben = party.Guest(Settings("Ben\n"));
	party.Run(0.1);
	CHECK(anna.Session->State() == SessionState::Running);
	CHECK(anna.Session->Me() == 2);
	CHECK(!anna.Session->IsHost());
	CHECK(ben.Session->Me() == 3);
	for (const Player* player : {&host, &anna, &ben})
	{
		REQUIRE(player->Session->Members().size() == 3);
		CHECK(player->Session->Members()[0].Name == "Host");
		CHECK(player->Session->Members()[1].Name == "Anna");
		CHECK(player->Session->Members()[2].Name == "Ben "); // It is shown in one line.
	}
	CHECK(anna.Story == "+2 +1 +3");
	CHECK(ben.Story == "+3 +1 +2");

	Say(host, 2, "to-Anna");
	Say(anna, 3, "to-Ben");
	REQUIRE(ben.Session->SendToAll(SendWay::Reliable, ToBytes("to-all")).IsOk());
	REQUIRE(host.Session->SendToAll(SendWay::Newest, ToBytes("new"), 7).IsOk());
	party.Run(0.1);
	CHECK(host.Story == "+1 +2 +3 3:to-all");
	CHECK(anna.MessagesFrom(1) == std::vector<std::string>{"to-Anna"});
	CHECK(anna.MessagesFrom(1, 7) == std::vector<std::string>{"new"});
	CHECK(anna.MessagesFrom(3) == std::vector<std::string>{"to-all"});
	CHECK(ben.MessagesFrom(2) == std::vector<std::string>{"to-Ben"});
	CHECK(ben.MessagesFrom(1, 7) == std::vector<std::string>{"new"});

	CHECK(!anna.Session->Send(2, SendWay::Reliable, {}).IsOk());
	CHECK(!anna.Session->Send(9, SendWay::Reliable, {}).IsOk());
	CHECK(!anna.Session->Send(1, SendWay::Reliable, {}, NetworkSession::Channels).IsOk());
	CHECK(!anna.Session->Send(1, SendWay::Reliable, std::vector<std::byte>(64 * 1024 + 1)).IsOk());
	CHECK(anna.Session->Send(1, SendWay::Reliable, std::vector<std::byte>(64 * 1024)).IsOk());
	CHECK(!anna.Session->Remove(3, "").IsOk());
	CHECK(!anna.Session->Join("memory:host").IsOk());

	Say(anna, 1, "bye");
	anna.Session->Leave();
	CHECK(anna.Session->State() == SessionState::Ended);
	party.Run(0.1);
	CHECK(anna.Last().What == SessionEvent::Kind::Ended);
	CHECK(anna.Last().Cause == EndCause::Left);
	CHECK(host.MessagesFrom(2).back() == "bye");
	for (const Player* player : {&host, &ben})
	{
		CHECK(player->Last().What == SessionEvent::Kind::Left);
		CHECK(player->Last().Peer == 2);
		CHECK(player->Last().Cause == EndCause::Left);
	}

	// A number is never given again.
	Player& carl = party.Guest(Settings("Carl"));
	party.Run(0.1);
	CHECK(carl.Session->Me() == 4);
	CHECK(carl.Story == "+4 +1 +3");

	REQUIRE(host.Session->Remove(3, "it was his turn to cook").IsOk());
	CHECK(!host.Session->Remove(3, "").IsOk());
	CHECK(!host.Session->Remove(1, "").IsOk());
	party.Run(0.1);
	CHECK(ben.Last().What == SessionEvent::Kind::Ended);
	CHECK(ben.Last().Cause == EndCause::Removed);
	CHECK(ben.Last().Text == "it was his turn to cook");
	CHECK(carl.Last().Cause == EndCause::Removed);
	CHECK(host.Last().Cause == EndCause::Removed);

	host.Session->Leave();
	party.Run(0.1);
	CHECK(carl.Last().What == SessionEvent::Kind::Ended);
	CHECK(carl.Last().Cause == EndCause::HostLeft);
	CHECK(carl.Session->State() == SessionState::Ended);
	CHECK(carl.Session->Members().empty());
}

TEST_CASE("Who does not fit is told why, and nobody else hears of them")
{
	Party party;
	SessionSettings small = Settings("Host");
	small.MostMembers = 2;
	Player& host = party.Host(small);
	const auto refused = [&](const std::function<void(SessionSettings&)>& change)
	{
		SessionSettings settings = Settings("Guest");
		change(settings);
		const Player& guest = party.Guest(settings);
		party.Run(0.1);
		CHECK(guest.Story == "end");
		return std::pair(guest.Last().Cause, guest.Last().Text);
	};
	const auto [game, gameText] = refused([](SessionSettings& settings) { settings.Game = "example.chess"; });
	CHECK(game == EndCause::OtherGame);
	CHECK(gameText == "the host plays another game");
	const auto [version, versionText] = refused([](SessionSettings& settings) { settings.Version = 2; });
	CHECK(version == EndCause::OtherVersion);
	CHECK(versionText == "the host has version 3 of the game, and this is version 2");
	const auto [content, contentText] = refused([](SessionSettings& settings) { settings.Content = 0; });
	CHECK(content == EndCause::OtherContent);
	CHECK(host.Story == "+1");

	const Player& first = party.Guest();
	party.Run(0.1);
	CHECK(first.Session->State() == SessionState::Running);
	const auto [full, fullText] = refused([](SessionSettings&) {});
	CHECK(full == EndCause::Full);
	CHECK(fullText == "all 2 places are taken");
	CHECK(host.Story == "+1 +2");
	CHECK(first.Story == "+2 +1");
}

TEST_CASE("Who cannot be reached, is lost or falls silent is noticed")
{
	Party party;
	Player& early = party.Guest();
	party.Run(0.1);
	CHECK(early.Last().Cause == EndCause::Unreachable);
	CHECK(early.Last().Text == "there is no answer from memory:host");

	Player& host = party.Host();
	Player& anna = party.Guest();
	Player& ben = party.Guest();
	party.Run(0.1);
	anna.Session.reset(); // As when the program ends without a word.
	party.Run(0.1);
	CHECK(host.Last().Peer == 2);
	CHECK(host.Last().Cause == EndCause::Lost);
	CHECK(ben.Last().Cause == EndCause::Lost);

	// It stands still, and the connection knows nothing of that.
	const std::unique_ptr<NetworkSession> still = std::move(ben.Session);
	party.Run(14);
	CHECK(host.Session->Members().size() == 2);
	party.Run(2);
	CHECK(host.Last().Peer == 3);
	CHECK(host.Last().Cause == EndCause::Lost);
	CHECK(host.Last().Text == "there was no message for 15 seconds");

	// One that is there and never answers.
	MemoryTransport silent(party.Network);
	REQUIRE(silent.Listen("memory:silent").IsOk());
	Player& waiting = party.Add(Settings("Guest"));
	REQUIRE(waiting.Session->Join("memory:silent").IsOk());
	party.Run(9);
	CHECK(waiting.Heard.empty());
	party.Run(1.1);
	CHECK(waiting.Last().Cause == EndCause::Unreachable);
	CHECK(waiting.Last().Text == "the host did not answer within 10 seconds");
}

TEST_CASE("Four players hear every reliable message in order on a terrible network, and each time the same")
{
	const auto play = [](uint64_t seed)
	{
		Party party(s_Terrible, seed);
		party.Host();
		for (int i = 0; i < 3; i++)
			party.Guest();
		// They talk as soon as they are in, while others are still coming.
		constexpr int rounds = 200;
		std::vector<int> said(4);
		for (int step = 0; step < 1200; step++)
		{
			for (size_t i = 0; i < 4; i++)
			{
				Player& player = *party.Players[i];
				if (player.Session->Members().size() < 4 || said[i] >= rounds)
					continue;
				for (uint8_t channel = 0; channel < 3; channel++)
					REQUIRE(
						player.Session->SendToAll(SendWay::Reliable, ToBytes(std::to_string(said[i])), channel).IsOk());
				REQUIRE(player.Session->SendToAll(SendWay::Newest, ToBytes(std::to_string(said[i])), 3).IsOk());
				REQUIRE(player.Session->SendToAll(SendWay::Unreliable, ToBytes(std::to_string(said[i])), 4).IsOk());
				said[i]++;
			}
			party.Run(s_Step / 2);
		}
		std::string all;
		for (PeerId me = 1; me <= 4; me++)
		{
			const Player& player = *party.Players[me - 1];
			REQUIRE(player.Session->State() == SessionState::Running);
			all += player.Story + "\n";
			for (PeerId other = 1; other <= 4; other++)
			{
				// Guests get their numbers as they arrive, which need not be the order in which they set out.
				if (other == player.Session->Me())
					continue;
				CAPTURE(me);
				CAPTURE(other);
				for (uint8_t channel = 0; channel < 3; channel++)
				{
					const std::vector<std::string> texts = player.MessagesFrom(other, channel);
					REQUIRE(texts.size() == rounds);
					for (int i = 0; i < rounds; i++)
						REQUIRE(texts[i] == std::to_string(i));
				}
				const std::vector<std::string> newest = player.MessagesFrom(other, 3);
				CHECK(newest.size() > rounds / 4);
				CHECK(newest.size() < rounds);
				for (size_t i = 1; i < newest.size(); i++)
					REQUIRE(std::stoi(newest[i]) > std::stoi(newest[i - 1]));
				CHECK(player.MessagesFrom(other, 4).size() > newest.size());
			}
		}
		return all;
	};
	const std::string first = play(1);
	CHECK(first == play(1));
	CHECK(first != play(2));
	for (uint64_t seed = 3; seed < 10; seed++)
		play(seed);
}

TEST_CASE("Nothing is lost of who talks before the others know them")
{
	// What a guest says right away can be faster than the host's word that they are there.
	int fast = 0;
	for (uint64_t seed = 1; seed <= 40; seed++)
	{
		Party party(s_Terrible, seed);
		party.Host();
		Player& anna = party.Guest();
		party.Run(5);
		Player& ben = party.Guest();
		const auto start = static_cast<int>(anna.Heard.size());
		for (int i = 0; i < 600 && ben.Session->State() == SessionState::Joining; i++)
			party.Run(s_Step / 2);
		for (uint8_t channel = 0; channel < NetworkSession::Channels; channel++)
			REQUIRE(ben.Session->SendToAll(SendWay::Reliable, ToBytes("here"), channel).IsOk());
		party.Run(20);
		REQUIRE(anna.Session->Members().size() == 3);
		REQUIRE(static_cast<int>(anna.Heard.size()) == start + 1 + NetworkSession::Channels);
		CHECK(anna.Heard[start].What == SessionEvent::Kind::Joined);
		fast += anna.Session->Me() == 2;
	}
	CHECK(fast == 40);
}

TEST_CASE("The ping is the way there and back")
{
	Party party({.Delay = 50});
	Player& host = party.Host();
	Player& guest = party.Guest();
	party.Run(0.01);
	CHECK(!host.Session->Numbers(2));
	party.Run(5);
	for (const auto& [player, peer] : {std::pair(&host, PeerId{2}), std::pair(&guest, PeerId{1})})
	{
		const std::optional<PeerNumbers> numbers = player->Session->Numbers(peer);
		REQUIRE(numbers);
		REQUIRE(numbers->Ping);
		CHECK(*numbers->Ping >= 0.1);
		CHECK(*numbers->Ping < 0.1 + 3 * s_Step);
		CHECK(numbers->BytesSent > 0);
		CHECK(numbers->BytesReceived > 0);
	}
	CHECK(!guest.Session->Numbers(2));
	CHECK(!guest.Session->Numbers(0));
}

TEST_CASE("Who sends too much has to go, but not because the host stood still")
{
	Party party;
	SessionSettings settings = Settings("Host");
	settings.MostMessagesASecond = 100;
	Player& host = party.Host(settings);
	Player& anna = party.Guest();
	Player& ben = party.Guest();
	party.Run(0.1);
	// The host was busy for 20 seconds, in which Anna sent what is allowed.
	for (int i = 0; i < 1900; i++)
		Say(anna, 1, "x");
	anna.Session->Flush();
	host.Receive(20);
	CHECK(host.MessagesFrom(2).size() == 1900);
	// Ben's connection held up what he said in nine seconds.
	for (int i = 0; i < 900; i++)
		Say(ben, 1, "x");
	party.Run(0.1);
	CHECK(host.MessagesFrom(3).size() == 900);
	CHECK(host.Session->Members().size() == 3);

	for (int i = 0; i < 1100; i++)
		Say(ben, 1, "x");
	party.Run(0.1);
	CHECK(host.Last().What == SessionEvent::Kind::Left);
	CHECK(host.Last().Peer == 3);
	CHECK(host.Last().Cause == EndCause::Broken);
	CHECK(ben.Last().Cause == EndCause::Broken);
	CHECK(ben.Last().Text == "too many messages");
	CHECK(anna.Last().Cause == EndCause::Broken);
	CHECK(anna.Session->Members().size() == 2);
}

TEST_CASE("Strangers who say nothing do not keep others out")
{
	Party party;
	Player& host = party.Host();
	std::vector<std::unique_ptr<MemoryTransport>> strangers;
	for (int i = 0; i < 100; i++)
	{
		strangers.push_back(std::make_unique<MemoryTransport>(party.Network));
		REQUIRE(strangers.back()->Connect("memory:host").IsOk());
	}
	party.Run(11);
	const Player& guest = party.Guest();
	party.Run(0.1);
	CHECK(guest.Session->State() == SessionState::Running);
	CHECK(host.Story == "+1 +2");
}

TEST_SUITE_END();

TEST_SUITE_BEGIN("NetworkDamage");

namespace
{

// Notes all that goes through, to have something to damage.
class Recorder final : public Transport
{
public:
	struct Packet
	{
		uint8_t Channel;
		Delivery Way;
		std::vector<std::byte> Bytes;
	};
	Recorder(std::unique_ptr<Transport> inner, std::vector<Packet>& packets)
		: m_Inner(std::move(inner)),
		  m_Packets(packets)
	{
	}
	Result<void> Listen(const std::string& address) override { return m_Inner->Listen(address); }
	std::string Address() const override { return m_Inner->Address(); }
	void StopListening() override { m_Inner->StopListening(); }
	Result<ConnectionId> Connect(const std::string& address) override { return m_Inner->Connect(address); }
	void Close(ConnectionId connection) override { m_Inner->Close(connection); }
	Result<void> Send(ConnectionId connection, uint8_t channel, Delivery way, std::span<const std::byte> bytes) override
	{
		m_Packets.push_back({channel, way, {bytes.begin(), bytes.end()}});
		return m_Inner->Send(connection, channel, way, bytes);
	}
	void Flush() override { m_Inner->Flush(); }
	void Update(double seconds, std::vector<TransportEvent>& events) override { m_Inner->Update(seconds, events); }
	ConnectionNumbers Numbers(ConnectionId connection) const override { return m_Inner->Numbers(connection); }

private:
	std::unique_ptr<Transport> m_Inner;
	std::vector<Packet>& m_Packets;
};

// What a host and a guest say to each other in a short session with everything in it.
void Record(std::vector<Recorder::Packet>& ofHost, std::vector<Recorder::Packet>& ofGuest)
{
	Party party;
	const auto add = [&](std::vector<Recorder::Packet>& packets, std::string name) -> Player&
	{
		Player& player = *party.Players.emplace_back(std::make_unique<Player>());
		player.Session = std::make_unique<NetworkSession>(
			std::make_unique<Recorder>(std::make_unique<MemoryTransport>(party.Network), packets),
			Settings(std::move(name)));
		return player;
	};
	Player& host = add(ofHost, "Host");
	REQUIRE(host.Session->StartHosting("memory:host").IsOk());
	Player& anna = add(ofGuest, "Anna");
	REQUIRE(anna.Session->Join("memory:host").IsOk());
	party.Run(0.1);
	Player& ben = party.Guest();
	party.Run(0.6);
	for (const SendWay way : {SendWay::Reliable, SendWay::Unreliable, SendWay::Newest})
	{
		Say(host, 2, "hello", way);
		REQUIRE(anna.Session->SendToAll(way, ToBytes("hello"), 1).IsOk());
		Say(ben, 2, "hello", way);
	}
	party.Run(0.1);
	ben.Session->Leave();
	party.Run(0.1);
	anna.Session->Leave();
	party.Run(0.1);
}

// Every damaged packet is worth a line in the log, but not a quarter of a million on the screen.
struct Quiet
{
	Quiet() { Log::SetEcho(false); }
	~Quiet() { Log::SetEcho(true); }
};

void Damage(Recorder::Packet& packet, std::mt19937_64& random)
{
	if (random() % 8 == 0)
		packet.Channel = static_cast<uint8_t>(random() % Transport::Channels);
	if (random() % 16 == 0)
		for (std::byte& byte : packet.Bytes)
			byte = static_cast<std::byte>(random());
	for (uint64_t turned = random() % 3; turned > 0; turned--)
		packet.Bytes[random() % packet.Bytes.size()] ^= static_cast<std::byte>(1 << random() % 8);
	if (random() % 8 == 0)
		packet.Bytes.resize(random() % packet.Bytes.size());
}

} // namespace

TEST_CASE("Damaged packets harm neither a host nor those who play with them")
{
	const Quiet quiet;
	std::vector<Recorder::Packet> ofHost, ofGuest;
	Record(ofHost, ofGuest);
	std::mt19937_64 random(1);
	Party party;
	SessionSettings settings = Settings("Host");
	settings.MostMessagesASecond = 100'000'000;
	settings.MostBytesASecond = 1'000'000'000;
	Player& host = party.Host(settings);
	Player& friendly = party.Guest();
	party.Run(0.1);

	MemoryTransport attacker(party.Network);
	std::vector<TransportEvent> answers;
	ConnectionId connection = 0;
	size_t cameIn = 0;
	for (int i = 0; i < 250'000; i++)
	{
		// Every second time as they should come at first, so that most is tried by one who is in.
		if (connection == 0)
		{
			connection = *attacker.Connect("memory:host");
			if (random() % 2 == 0)
				REQUIRE(attacker.Send(connection, 0, Delivery::Reliable, ofGuest.front().Bytes).IsOk());
		}
		Recorder::Packet packet = ofGuest[random() % ofGuest.size()];
		Damage(packet, random);
		REQUIRE(attacker.Send(connection, packet.Channel, packet.Way, packet.Bytes).IsOk());
		if (i % 4 != 0)
			continue;
		cameIn += host.Session->Receive(0.0001).size();
		friendly.Session->Receive(0.0001);
		answers.clear();
		attacker.Update(0, answers);
		if (std::ranges::any_of(
				answers, [](const TransportEvent& event) { return event.What == TransportEvent::Kind::Closed; }))
			connection = 0;
	}
	CHECK(cameIn > 1000);
	attacker.Close(connection);
	party.Run(0.1);
	friendly.Story.clear();
	host.Story.clear();
	Say(host, 2, "still-there?");
	Say(friendly, 1, "yes");
	party.Run(0.1);
	CHECK(friendly.Story == "1:still-there?");
	CHECK(host.Story == "2:yes");
	CHECK(host.Session->Members().size() == 2);
}

TEST_CASE("Damaged packets of a host do no harm to a guest")
{
	const Quiet quiet;
	std::vector<Recorder::Packet> ofHost, ofGuest;
	Record(ofHost, ofGuest);
	std::mt19937_64 random(1);
	const auto network = std::make_shared<MemoryNetwork>();
	MemoryTransport host(network);
	REQUIRE(host.Listen("memory:host").IsOk());
	size_t sent = 0, broken = 0;
	while (sent < 250'000)
	{
		NetworkSession guest(std::make_unique<MemoryTransport>(network), Settings("Guest"));
		REQUIRE(guest.Join("memory:host").IsOk());
		std::vector<TransportEvent> events;
		host.Update(0, events);
		const ConnectionId connection = events.back().Connection;
		if (random() % 8 != 0)
			REQUIRE(host.Send(connection, 0, Delivery::Reliable, ofHost.front().Bytes).IsOk());
		while (guest.State() != SessionState::Ended && sent < 250'000)
		{
			for (int i = 0; i < 4; i++, sent++)
			{
				Recorder::Packet packet = ofHost[random() % ofHost.size()];
				Damage(packet, random);
				REQUIRE(host.Send(connection, packet.Channel, packet.Way, packet.Bytes).IsOk());
			}
			for (const SessionEvent& event : guest.Receive(0.0001))
				broken += event.Cause == EndCause::Broken;
			host.Update(0, events);
			events.clear();
		}
	}
	CHECK(broken > 100);
}

TEST_SUITE_END();
