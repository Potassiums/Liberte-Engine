// The part of the Steam plugin above Valve's functions, against a stand-in for them. What only Steam itself can show is
// tried with SteamTalk (docs/NETWORKING.md).
#include "Engine/Network/BadNetwork.h"
#include "Engine/Network/NetworkSession.h"
#include "SteamLobbies.h"
#include "Unit/FakeSteam.h"
#include "Unit/TransportContract.h"

#include <doctest/doctest.h>

using namespace Tests;
using namespace Steam;

namespace
{

bool Contains(const std::string& text, std::string_view part)
{
	return text.find(part) != std::string::npos;
}

struct SteamFixture
{
	// Those who play, each with a Steam of their own.
	struct Person
	{
		uint64_t Id = 0;
		std::string Address;
		std::vector<std::string> Told;
		std::shared_ptr<SteamClient> Client;

		Result<std::unique_ptr<Transport>> TryOpen(uint32_t app = 480) { return SteamClient::Open(Client, app); }
		std::unique_ptr<Transport> Open()
		{
			Result<std::unique_ptr<Transport>> transport = TryOpen();
			REQUIRE(transport.IsOk());
			return transport.Take();
		}
		std::unique_ptr<LobbyService> Lobbies(uint32_t app = 480) { return SteamClient::OpenLobbies(Client, app); }
	};

	~SteamFixture()
	{
		People.clear();
		CHECK(Net.Mistakes == std::vector<std::string>());
		CHECK(Net.Ends.empty());
		CHECK(Net.Lobbies.empty());
	}
	Person& Add()
	{
		Person& person = *People.emplace_back(std::make_unique<Person>());
		person.Id = FakeSteam::FirstUser + People.size() - 1;
		person.Address = std::format("steam:{}", person.Id);
		person.Client = std::make_shared<SteamClient>(
			Net.MakePort(person.Id), [&person](const std::string& message) { person.Told.push_back(message); });
		return person;
	}

	FakeSteam Net;
	std::vector<std::unique_ptr<Person>> People;
};

// Until there is something, or for this many steps.
std::vector<TransportEvent> Update(Transport& transport, int steps = 100)
{
	std::vector<TransportEvent> events;
	for (int i = 0; i < steps && events.empty(); i++)
		transport.Update(s_Step, events);
	return events;
}

} // namespace

TEST_SUITE_BEGIN("Steam");

TEST_CASE_FIXTURE(SteamFixture, "A transport through Steam keeps to what all transports promise")
{
	CheckContract([&] { return Add().Open(); }, {.First = std::format("steam:{}", FakeSteam::FirstUser),
													.Second = std::format("steam:{}", FakeSteam::FirstUser + 1),
													.Nobody = std::format("steam:{}", FakeSteam::FirstUser + 1000),
													.Broken = "steam:me",
													.Foreign = "memory:a"});
}

TEST_CASE_FIXTURE(SteamFixture, "Players meet through Steam, talk on a bad way and go")
{
	const NetworkConditions bad{.Delay = 80, .Jitter = 20, .Loss = 0.1f, .Swapped = 0.1f};
	uint64_t seed = 0;
	const auto join = [&](const std::string& name)
	{
		return std::make_unique<NetworkSession>(std::make_unique<BadNetwork>(Add().Open(), bad, ++seed),
			SessionSettings{.Game = "example.punch", .Name = name});
	};
	std::vector<std::unique_ptr<NetworkSession>> all;
	for (const char* name : {"Host", "Anna", "Ben"})
		all.push_back(join(name));
	REQUIRE(all[0]->StartHosting("steam:").IsOk());
	CHECK(all[0]->Address() == People[0]->Address);
	REQUIRE(all[1]->Join(all[0]->Address()).IsOk());
	REQUIRE(all[2]->Join(all[0]->Address()).IsOk());
	std::map<std::pair<size_t, PeerId>, int> heard; // By listener and speaker: the number of the last message.
	std::vector<SessionEvent> last(all.size());
	const auto run = [&](double seconds, bool talks)
	{
		for (double at = 0; at < seconds; at += s_Step)
			for (size_t i = 0; i < all.size(); i++)
			{
				for (SessionEvent& event : all[i]->Receive(s_Step))
				{
					if (event.What == SessionEvent::Kind::Message)
						CHECK(std::stoi(ToText(event.Bytes)) == ++heard[{i, event.Peer}]);
					else
						last[i] = std::move(event);
				}
				if (talks)
				{
					const int number = static_cast<int>(at / s_Step + 0.5) + 1;
					REQUIRE(all[i]->SendToAll(SendWay::Reliable, ToBytes(std::to_string(number))).IsOk());
				}
				all[i]->Flush();
			}
	};
	run(2, false);
	for (const auto& session : all)
		REQUIRE(session->Members().size() == 3);
	run(10, true);
	run(3, false);
	REQUIRE(heard.size() == 6);
	for (const auto& [who, count] : heard)
		CHECK(count >= 600);
	all[2]->Leave();
	run(1, false);
	CHECK(last[1].What == SessionEvent::Kind::Left);
	CHECK(last[1].Cause == EndCause::Left);
	all[0]->Leave();
	run(1, false);
	CHECK(last[1].What == SessionEvent::Kind::Ended);
	CHECK(last[1].Cause == EndCause::HostLeft);
}

TEST_CASE_FIXTURE(SteamFixture, "Steam starts when somebody wants it, once, and anew after it has ended")
{
	Person& person = Add();
	FakeSteam::User& steam = Net.Users[person.Id];
	person.Client->Update();
	CHECK(!person.Client->IsStarted());
	CHECK(steam.Starts == 0);

	steam.Problem = "Steam is not running";
	CHECK(person.TryOpen().GetError().Message == "Steam is not running");
	CHECK(person.Told.empty());
	steam.Problem.clear();
	const std::unique_ptr<Transport> one = person.Open();
	const std::unique_ptr<Transport> two = person.Open();
	CHECK(steam.Starts == 1);
	CHECK(steam.App == 480);
	REQUIRE(person.Told.size() == 1);
	CHECK(Contains(person.Told[0], person.Address));
	CHECK(Contains(person.TryOpen(7).GetError().Message, "App ID 480 in this program, but the project now has 7"));

	// The user closes Steam.
	Person& other = Add();
	const std::unique_ptr<Transport> host = other.Open();
	REQUIRE(host->Listen("steam:").IsOk());
	REQUIRE(one->Listen("steam:").IsOk());
	const ConnectionId connection = *two->Connect(other.Address);
	CHECK(Update(*host).size() == 1);
	CHECK(Update(*two)[0].What == TransportEvent::Kind::Connected);
	steam.WantsToEnd = true;
	person.Client->Update();
	person.Client->Update();
	CHECK(!person.Client->IsStarted());
	CHECK(person.Told.size() == 2);
	const std::vector<TransportEvent> events = Update(*two);
	REQUIRE(events.size() == 1);
	CHECK(events[0].What == TransportEvent::Kind::Closed);
	CHECK(events[0].Connection == connection);
	CHECK(events[0].Reason == "Steam was closed on this computer");
	CHECK(one->Address() == "");
	CHECK(Contains(one->Listen("steam:").GetError().Message, "was closed"));
	CHECK(Contains(two->Connect(other.Address).GetError().Message, "was closed"));
	CHECK(two->Send(connection, 0, Delivery::Reliable, ToBytes("to nobody")).IsOk());
	CHECK(Update(*host)[0].What == TransportEvent::Kind::Closed);

	// It is there again. Also those who were opened before are of use then, and no number is given again.
	const std::unique_ptr<Transport> three = person.Open();
	CHECK(steam.Starts == 2);
	CHECK(three->Listen(person.Address).IsOk());
	CHECK(*two->Connect(other.Address) != connection);
}

TEST_CASE_FIXTURE(SteamFixture, "A plugin that goes closes what others still hold")
{
	Person& person = Add();
	Person& other = Add();
	const std::unique_ptr<Transport> mine = person.Open();
	const std::unique_ptr<Transport> theirs = other.Open();
	REQUIRE(theirs->Listen("steam:").IsOk());
	REQUIRE(mine->Connect(other.Address).IsOk());
	CHECK(Update(*theirs).size() == 1);
	CHECK(Update(*mine).size() == 1);
	person.Client->Stop();
	person.Client->Stop();
	person.Client.reset();
	const std::vector<TransportEvent> events = Update(*mine);
	REQUIRE(events.size() == 1);
	CHECK(events[0].Reason == "Steam was shut down in this program");
	CHECK(Update(*theirs)[0].Reason == "the other side closed the connection");
}

TEST_CASE_FIXTURE(SteamFixture, "Addresses on Steam")
{
	Person& person = Add();
	const std::unique_ptr<Transport> transport = person.Open();
	// The last three: a group, a lobby, and a number that is too long.
	for (const char* wrong : {"", "steam", "steam:", "steam:me", "steam:123", "76561197960265801",
			 "Steam:76561197960265801", "steam:76561197960265801x", "steam: 76561197960265801",
			 "steam:-6561197960265801", "steam:76561197960265728", "steam:103582791429521408",
			 "steam:109775240917155840", "steam:765611979602658010000"})
	{
		const Result<ConnectionId> connection = transport->Connect(wrong);
		CHECK_MESSAGE(!connection.IsOk(), wrong);
		CHECK_MESSAGE(Contains(connection.GetError().Message, "17 digits"), wrong);
	}
	// Whoever is signed in is who can be reached.
	const Result<void> asOther = transport->Listen("steam:76561197960266801");
	REQUIRE(!asOther.IsOk());
	CHECK(Contains(asOther.GetError().Message, person.Address));
	REQUIRE(transport->Listen(person.Address).IsOk());
	CHECK(Contains(transport->Listen("steam:").GetError().Message, "it is already listening"));
	const std::unique_ptr<Transport> second = person.Open();
	CHECK(Contains(second->Listen("steam:").GetError().Message, "another one is already listening"));
	transport->StopListening();
	CHECK(second->Listen("steam:").IsOk());
	CHECK(transport->Address() == "");
	CHECK(second->Address() == person.Address);
}

TEST_CASE_FIXTURE(SteamFixture, "Whoever comes when nobody hosts any more is told so")
{
	Person& person = Add();
	const std::unique_ptr<Transport> host = person.Open();
	REQUIRE(host->Listen("steam:").IsOk());
	const std::unique_ptr<Transport> guest = Add().Open();
	REQUIRE(guest->Connect(person.Address).IsOk());
	CHECK(Update(*host).size() == 1);
	CHECK(Update(*guest).size() == 1);
	host->StopListening();
	const std::unique_ptr<Transport> late = Add().Open();
	REQUIRE(late->Connect(person.Address).IsOk());
	CHECK(Update(*host, 20).empty());
	const std::vector<TransportEvent> events = Update(*late);
	REQUIRE(events.size() == 1);
	CHECK(events[0].Reason == "no game is hosted at " + person.Address);
	CHECK(Update(*guest, 20).empty()); // Who is there stays.
}

TEST_CASE_FIXTURE(SteamFixture, "Those who give up, vanish or send what they must not")
{
	Person& person = Add();
	const std::unique_ptr<Transport> host = person.Open();
	REQUIRE(host->Listen("steam:").IsOk());
	Person& other = Add();
	std::unique_ptr<Transport> guest = other.Open();
	SUBCASE("Who gives up before the host has looked is never heard of")
	{
		guest->Close(*guest->Connect(person.Address));
		CHECK(Update(*host, 50).empty());
	}
	SUBCASE("Nor who gives up while the host lets them in")
	{
		const ConnectionId connection = *guest->Connect(person.Address);
		while (Net.Users[person.Id].News.size() != 1 ||
			   Net.Users[person.Id].News[0].second.What != SteamNews::Kind::Opened)
			CHECK(Update(*host, 1).empty());
		Net.Users[person.Id].News.clear(); // Steam never gets as far as that.
		guest->Close(connection);
		CHECK(Update(*host, 50).empty());
	}
	SUBCASE("Who vanishes is noticed in the end")
	{
		REQUIRE(guest->Connect(person.Address).IsOk());
		CHECK(Update(*host).size() == 1);
		Net.Vanish(other.Id);
		const std::vector<TransportEvent> events = Update(*host);
		REQUIRE(events.size() == 1);
		CHECK(events[0].Reason == "the other side no longer answers");
		// What is left of them knows nothing of it.
		Net.Users[other.Id].IsStarted = true;
		Net.Mistakes.clear();
		guest.reset();
		Net.Mistakes.clear();
	}
	SUBCASE("A lane that no game of this engine has")
	{
		REQUIRE(guest->Connect(person.Address).IsOk());
		CHECK(Update(*host).size() == 1);
		CHECK(Update(*guest).size() == 1);
		for (auto& [id, end] : Net.Ends)
			if (end.Owner == person.Id)
				for (const uint16_t lane : {uint16_t{0}, uint16_t{Transport::Channels}})
					end.Inbox.push_back({Net.Now, {.Lane = lane, .IsReliable = true}});
		const std::vector<TransportEvent> events = Update(*host);
		REQUIRE(events.size() == 1); // The highest lane comes first.
		CHECK(events[0].What == TransportEvent::Kind::Closed);
		CHECK(Update(*host, 20).empty());
		CHECK(Update(*guest)[0].What == TransportEvent::Kind::Closed);
	}
	SUBCASE("More than the connection carries")
	{
		const ConnectionId connection = *guest->Connect(person.Address);
		CHECK(Update(*host).size() == 1);
		CHECK(Update(*guest).size() == 1);
		Net.Users[other.Id].Room = 1000;
		const std::vector<std::byte> half(500);
		CHECK(guest->Send(connection, 0, Delivery::Reliable, half).IsOk());
		CHECK(guest->Numbers(connection).BytesWaiting == 500);
		CHECK(guest->Send(connection, 0, Delivery::Reliable, half).IsOk());
		CHECK(Contains(guest->Send(connection, 0, Delivery::Reliable, half).GetError().Message, "too slow for"));
		CHECK(Update(*host).size() == 2);
		CHECK(guest->Send(connection, 0, Delivery::Reliable, half).IsOk());
	}
}

TEST_CASE("Why a connection ended is said in words")
{
	const auto describe = [](int why, bool wasOpen) { return DescribeEnd(why, wasOpen, "steam:1"); };
	CHECK(describe(Cause::Closed, true) == "the other side closed the connection");
	CHECK(describe(Cause::Closed, false) == "steam:1 refused the connection");
	CHECK(describe(Cause::NobodyHosts, false) == "no game is hosted at steam:1");
	CHECK(describe(Cause::NoAnswer, false) == "there is no answer from steam:1");
	CHECK(describe(Cause::Offline, false) == "Steam is in offline mode on this computer");
	CHECK(Contains(describe(3004, false), "cannot reach Steam's network"));
	CHECK(Contains(describe(3004, false), "3004"));
	CHECK(Contains(describe(5008, false), "5008"));
}

// --- lobbies ---------------------------------------------------------------------------------------------------------

namespace
{

const LobbyGame s_Game{"example.punch", 3};

struct LobbyFixture : SteamFixture
{
	Lobby LobbyOf(const Person& host, LobbyData data)
	{
		return {.Address = host.Address, .Name = "Ann", .Members = 1, .Most = 4, .Data = std::move(data)};
	}
	// The answer of the last search, for which all of them are updated.
	LobbyAnswer Ask(LobbyService& seeker, const LobbyGame& game, const LobbyData& where,
		const std::vector<LobbyService*>& others = {})
	{
		const Result<void> good = seeker.Find(game, where);
		REQUIRE_MESSAGE(good.IsOk(), good.GetError().Message);
		for (int i = 0; i < 100; i++)
		{
			for (LobbyService* other : others)
				CHECK(!other->Update(s_Step));
			if (std::optional<LobbyAnswer> answer = seeker.Update(s_Step))
				return *answer;
		}
		FAIL("there was no answer");
		return {};
	}
	static void Run(const std::vector<LobbyService*>& all, double seconds)
	{
		for (double at = 0; at < seconds; at += s_Step)
			for (LobbyService* one : all)
				CHECK(!one->Update(s_Step));
	}
	static std::string ProblemOf(const Result<void>& result) { return result ? "" : result.GetError().Message; }
};

} // namespace

TEST_CASE_FIXTURE(LobbyFixture, "A lobby on Steam is found by those who play the same")
{
	Person &ann = Add(), &ben = Add(), &cat = Add();
	const auto host = ann.Lobbies(), other = ben.Lobbies(), guest = cat.Lobbies();
	CHECK(Net.Users[ann.Id].Starts == 0); // To have the service is not to use it.
	const Lobby first = LobbyOf(ann, {{"code", "K7QX2M"}, {"Map", "Straße \"7\""}}),
				second = LobbyOf(ben, {{"code", "ABCDEF"}, {"map", "Straße \"7\""}});
	REQUIRE(ProblemOf(host->Open(s_Game, first)) == "");
	REQUIRE(ProblemOf(other->Open(s_Game, second)) == "");
	Run({host.get(), other.get()}, 1);
	const std::vector<LobbyService*> hosts = {host.get(), other.get()};
	CHECK(Ask(*guest, s_Game, {{"code", "K7QX2M"}}, hosts).Lobbies == std::vector{first});
	CHECK(Ask(*guest, s_Game, {}, hosts).Lobbies.size() == 2);
	// Steam may take these for the same name, and nobody else does.
	CHECK(Ask(*guest, s_Game, {{"Map", "Straße \"7\""}}, hosts).Lobbies == std::vector{first});
	CHECK(Ask(*guest, s_Game, {{"map", "Straße \"7\""}}, hosts).Lobbies == std::vector{second});
	CHECK(Ask(*guest, s_Game, {{"map", ""}}, hosts).Lobbies.empty());
	CHECK(Ask(*guest, {"example.punch", 4}, {}, hosts).Lobbies.empty());
	CHECK(Ask(*guest, {"example.kick", 3}, {}, hosts).Lobbies.empty());

	// It changes, loses a text, and goes. The other one stays.
	Lobby full = first;
	full.Members = 4;
	full.Data = {{"code", "K7QX2M"}, {"round", "2"}};
	REQUIRE(host->Open(s_Game, full).IsOk());
	CHECK(Ask(*guest, s_Game, {{"round", "2"}}, hosts).Lobbies == std::vector{full});
	CHECK(Ask(*guest, s_Game, {{"Map", "Straße \"7\""}}, hosts).Lobbies.empty());
	CHECK(Net.Users[ann.Id].Made == 1);
	CHECK(Ask(*host, s_Game, {{"code", "K7QX2M"}}, {}).Lobbies == std::vector{full}); // One's own.
	host->Close();
	CHECK(Net.Lobbies.size() == 1);
	CHECK(Ask(*guest, s_Game, {}, {other.get()}).Lobbies == std::vector{second});

	// Only the last search is answered.
	REQUIRE(guest->Find(s_Game, {{"code", "nothing"}}).IsOk());
	CHECK(Ask(*guest, s_Game, {}).Lobbies == std::vector{second});
	Run({guest.get()}, 30);

	// What cannot be shown.
	CHECK(Contains(ProblemOf(host->Open(s_Game, LobbyOf(ann, {{"", "a"}}))), "is not a valid name for a text"));
	CHECK(Contains(ProblemOf(guest->Find(s_Game, {{"a", std::string(200, 'x')}})), "at most 128 bytes"));
	Lobby elsewhere = first;
	elsewhere.Address = "udp:192.168.0.5:7777";
	CHECK(Contains(ProblemOf(host->Open(s_Game, elsewhere)), "hosted at 'steam:'"));
	Net.Users[cat.Id].LobbyProblem = LobbyCause::Offline;
	CHECK(Ask(*guest, s_Game, {}).Problem == "this computer is not connected to Steam");
}

TEST_CASE_FIXTURE(LobbyFixture, "A lobby that Steam does not make, or takes away, is asked for again")
{
	Person& ann = Add();
	Add();
	FakeSteam::User& steam = Net.Users[ann.Id];
	const auto host = ann.Lobbies();
	steam.Problem = "Steam is not running";
	CHECK(ProblemOf(host->Open(s_Game, LobbyOf(ann, {}))) == "Steam is not running");
	steam.Problem.clear();
	steam.LobbyProblem = LobbyCause::NoAnswer;
	REQUIRE(host->Open(s_Game, LobbyOf(ann, {})).IsOk());
	const std::string friendId = std::to_string(FakeSteam::FirstUser + 1);
	CHECK(Contains(ProblemOf(host->Invite(friendId)), "has not created the lobby yet"));
	Run({host.get()}, 25);
	CHECK(ProblemOf(host->Invite(friendId)) == "Steam does not answer");
	REQUIRE(ann.Told.size() == 2); // That it was started, and this once.
	CHECK(Contains(ann.Told[1], "Players cannot find this session on Steam: Steam does not answer"));
	steam.LobbyProblem = 0;
	Run({host.get()}, 11);
	CHECK(Net.Lobbies.size() == 1);
	CHECK(ProblemOf(host->Invite(friendId)) == "");

	// Steam loses sight of this computer.
	const uint64_t lobby = Net.Lobbies.begin()->first;
	Net.Remove(ann.Id, lobby);
	Net.Tell(ann.Id, {.What = SteamNews::Kind::LobbyLost, .Lobby = lobby + 7});
	Net.Tell(ann.Id, {.What = SteamNews::Kind::LobbyLost, .Lobby = lobby});
	Run({host.get()}, 5);
	CHECK(Net.Lobbies.empty());
	Run({host.get()}, 6);
	CHECK(Net.Lobbies.size() == 1);
	CHECK(steam.Made == 2);

	// It takes no texts for a while.
	steam.IsOffline = true;
	REQUIRE(host->Open(s_Game, LobbyOf(ann, {{"round", "2"}})).IsOk());
	CHECK(Net.Lobbies.empty());
	steam.IsOffline = false;
	Run({host.get()}, 11);
	REQUIRE(Net.Lobbies.size() == 1);
	CHECK(Net.Lobbies.begin()->second.Texts.at("text_round") == "2");

	// A stranger is in it when it is closed: it leads nowhere then.
	Net.Lobbies.begin()->second.Members.insert(1);
	host->Close();
	REQUIRE(Net.Lobbies.size() == 1);
	CHECK(Net.Lobbies.begin()->second.Texts.at("game") == "");
	Net.Lobbies.clear();
}

TEST_CASE_FIXTURE(LobbyFixture, "Nobody stays in a lobby that is made too late")
{
	Person& ann = Add();
	auto host = ann.Lobbies();
	SUBCASE("The session is over by then")
	{
		REQUIRE(host->Open(s_Game, LobbyOf(ann, {})).IsOk());
		host->Close();
		Run({host.get()}, 1);
		CHECK(Net.Users[ann.Id].Made == 1);
		CHECK(Net.Lobbies.empty());
	}
	SUBCASE("The game is over by then, and the next one has a lobby of its own")
	{
		REQUIRE(host->Open(s_Game, LobbyOf(ann, {{"game", "first"}})).IsOk());
		host = ann.Lobbies();
		REQUIRE(host->Open(s_Game, LobbyOf(ann, {{"game", "second"}})).IsOk());
		Run({host.get()}, 1);
		REQUIRE(Net.Lobbies.size() == 1);
		CHECK(Net.Lobbies.begin()->second.Texts.at("text_game") == "second");
		CHECK(Net.Lobbies.begin()->second.Texts.at("game") == s_Game.Id);
		CHECK(Net.Users[ann.Id].Made == 2);
	}
	SUBCASE("It was closed and opened again meanwhile, and is of use")
	{
		REQUIRE(host->Open(s_Game, LobbyOf(ann, {{"round", "1"}})).IsOk());
		host->Close();
		REQUIRE(host->Open(s_Game, LobbyOf(ann, {{"round", "2"}})).IsOk());
		Run({host.get()}, 1);
		REQUIRE(Net.Lobbies.size() == 1);
		CHECK(Net.Lobbies.begin()->second.Texts.at("text_round") == "2");
		CHECK(Net.Users[ann.Id].Made == 1);
	}
	SUBCASE("The plugin has gone")
	{
		REQUIRE(host->Open(s_Game, LobbyOf(ann, {})).IsOk());
		REQUIRE(host->Find(s_Game, {}).IsOk());
		ann.Client->Stop();
		const std::optional<LobbyAnswer> answer = host->Update(s_Step);
		REQUIRE(answer);
		CHECK(answer->Problem == "Steam was shut down in this program");
		CHECK(host->MyName() == "");
		CHECK(host->Friends().empty());
		CHECK(Contains(ProblemOf(host->Invite(std::to_string(ann.Id))), "has not created the lobby yet"));
		Run({host.get()}, 20);
		CHECK(Net.Lobbies.empty());
	}
}

TEST_CASE_FIXTURE(LobbyFixture, "Friends have names, and are asked in")
{
	Person &ann = Add(), &ben = Add();
	const auto host = ann.Lobbies(), guest = ben.Lobbies();
	Net.Users[ann.Id].Name = "Ann\n\xFF";
	const uint64_t none = FakeSteam::FirstUser + 50;
	Net.Users[ann.Id].Friends = {{none, "Zoe", false, false}, {none + 1, "Dan", true, false},
		{ben.Id, "Ben", true, true}, {none + 2, "Cleo", true, false}};
	CHECK(host->MyName() == ""); // Before it is connected nobody asks Steam for anything.
	CHECK(host->Friends().empty());
	CHECK(!host->TakeInvitation(s_Game));
	CHECK(Net.Users[ann.Id].Starts == 0);
	REQUIRE(host->Connect().IsOk());
	REQUIRE(guest->Connect().IsOk());
	CHECK(Contains(host->MyName(), "Ann"));
	CHECK(!Contains(host->MyName(), "\n"));
	const std::vector<LobbyFriend> friends = host->Friends();
	REQUIRE(friends.size() == 4);
	CHECK(friends[0] == LobbyFriend{std::to_string(ben.Id), "Ben", true, true});
	CHECK(friends[1].Name == "Cleo");
	CHECK(friends[2].Name == "Dan");
	CHECK(friends[3].Name == "Zoe");

	const auto invited = [&](const LobbyGame& game) -> std::optional<Lobby>
	{
		for (int i = 0; i < 100; i++)
		{
			CHECK(!host->Update(s_Step));
			CHECK(!guest->Update(s_Step));
			if (std::optional<Lobby> lobby = guest->TakeInvitation(game))
				return lobby;
		}
		return {};
	};
	const Lobby lobby = LobbyOf(ann, {{"map", "Harbour"}});
	REQUIRE(host->Open(s_Game, lobby).IsOk());
	Run({host.get()}, 1);
	CHECK(Contains(ProblemOf(host->Invite("Ben")), "is not a valid Steam ID"));
	REQUIRE(ProblemOf(host->Invite(friends[0].Id)) == "");
	CHECK(invited(s_Game) == lobby);
	CHECK(!invited(s_Game)); // Once.
	// Somebody with an older version is let through, and hears of it when they join. Another game is not.
	REQUIRE(host->Invite(friends[0].Id).IsOk());
	CHECK(invited({s_Game.Id, 2}) == lobby);
	REQUIRE(host->Invite(friends[0].Id).IsOk());
	CHECK(!invited({"example.kick", 3}));
	CHECK(Contains(ben.Told.back(), "for another game, 'example.punch'"));

	// The lobby is gone by the time that they say yes, or is none of this engine, or leads somewhere else.
	Net.Accept(ben.Id, Net.Lobbies.begin()->first + 1000);
	CHECK(!invited(s_Game));
	CHECK(Contains(ben.Told.back(), "no longer exists"));
	for (const LobbyTexts& texts : {LobbyTexts(), LobbyTexts{{"game", s_Game.Id}},
			 LobbyTexts{{"game", s_Game.Id}, {"version", "3"}, {"members", "1"}, {"most", "2"}, {"texts", "{}"},
				 {"address", "udp:1.2.3.4:5"}}})
	{
		const uint64_t foreign = Net.MakeLobby(1, texts);
		Net.Accept(ben.Id, foreign);
		CHECK(!invited(s_Game));
		CHECK(Contains(ben.Told.back(), "lobby of another game"));
		Net.Remove(1, foreign);
	}
	Net.Users[ann.Id].IsOffline = true;
	CHECK(Contains(ProblemOf(host->Invite(friends[0].Id)), "not connected"));

	// Steam is there and no game is: the next one hears of it.
	Net.Users[ann.Id].IsOffline = false;
	REQUIRE(host->Invite(friends[0].Id).IsOk());
	for (int i = 0; i < 20; i++)
		ben.Client->Update();
	const auto later = ben.Lobbies();
	std::optional<Lobby> found;
	for (int i = 0; i < 100 && !found; i++)
	{
		CHECK(!later->Update(s_Step));
		found = later->TakeInvitation(s_Game);
	}
	CHECK(found == lobby);
}

TEST_CASE_FIXTURE(LobbyFixture, "A game that Steam starts for an invitation goes to that lobby")
{
	Person &ann = Add(), &ben = Add();
	const auto host = ann.Lobbies();
	const Lobby lobby = LobbyOf(ann, {{"map", "Harbour"}});
	REQUIRE(host->Open(s_Game, lobby).IsOk());
	Run({host.get()}, 1);
	const std::string number = std::to_string(Net.Lobbies.begin()->first);
	const auto started = [&](const std::vector<std::string>& arguments) -> std::optional<Lobby>
	{
		const auto guest = ben.Lobbies();
		REQUIRE(guest->Connect().IsOk());
		guest->TakeArguments(arguments);
		for (int i = 0; i < 100; i++)
		{
			CHECK(!host->Update(s_Step));
			CHECK(!guest->Update(s_Step));
			if (std::optional<Lobby> found = guest->TakeInvitation(s_Game))
				return found;
		}
		return {};
	};
	CHECK(started({"-windowed", "+connect_lobby", number}) == lobby);
	const size_t told = ben.Told.size();
	for (const std::vector<std::string>& arguments :
		std::vector<std::vector<std::string>>{{}, {"+connect_lobby"}, {number}, {"+connect_lobby", "x" + number},
			{"+connect_lobby", number + "x"}, {"+connect_lobby", ""}, {"+connect_lobby", number + number}})
		CHECK(!started(arguments));
	CHECK(ben.Told.size() == told);
}

TEST_CASE_FIXTURE(LobbyFixture, "What strangers write on their lobbies does no harm")
{
	// Everybody can make lobbies for Valve's example, with any texts.
	Person& ben = Add();
	const auto guest = ben.Lobbies();
	const LobbyTexts good{{"game", s_Game.Id}, {"version", "3"}, {"members", "1"}, {"most", "2"}, {"name", "Mallory"},
		{"address", "steam:76561197960265999"}, {"texts", R"({"a":"b"})"}};
	std::vector<LobbyTexts> all(1, good);
	const auto add = [&](const char* key, const std::string& text)
	{
		all.push_back(good);
		all.back()[key] = text;
	};
	for (const char* key : {"members", "most"})
		for (const char* text : {"", "-1", "4294967296", "1x", " 1"})
			add(key, text);
	for (const char* text : {"", "memory:a", "udp:1.2.3.4:5", "steam:", "steam:7", "steam:76561197960265999 "})
		add("address", text);
	for (const std::string& text : {std::string(), std::string("[]"), std::string("{"), std::string(R"({"a":1})"),
			 std::string(R"({"a":{"b":"c"}})"), std::string(8000, '['), R"({"a":")" + std::string(200, 'x') + "\"}",
			 std::string(R"({"a":"\n"})")})
		add("texts", text);
	add("name", std::string(5000, 'x') + "\n");
	std::vector<uint64_t> ids;
	for (const LobbyTexts& texts : all)
		ids.push_back(Net.MakeLobby(1, texts));
	const LobbyAnswer answer = Ask(*guest, s_Game, {});
	CHECK(answer.Problem == "");
	REQUIRE(answer.Lobbies.size() == 2); // The good one, and that with the long name.
	CHECK(answer.Lobbies[0].Name == "Mallory");
	CHECK(answer.Lobbies[1].Name == std::string(64, 'x'));
	// What Steam lets through although it was not asked for is looked at once more.
	CHECK(Ask(*guest, s_Game, {{"a", "c"}}).Lobbies.empty());
	Net.Lobbies.clear();
}

TEST_CASE_FIXTURE(LobbyFixture, "A search that Steam never answers comes to an end, and one of two games gives way")
{
	Person& ben = Add();
	const auto one = ben.Lobbies(), two = ben.Lobbies();
	REQUIRE(one->Find(s_Game, {}).IsOk());
	Net.Users[ben.Id].News.clear();
	std::optional<LobbyAnswer> answer;
	int steps = 0;
	for (; !answer && steps < 2000; steps++)
		answer = one->Update(s_Step);
	REQUIRE(answer);
	CHECK(answer->Problem == "Steam does not answer");
	CHECK(steps * s_Step == doctest::Approx(SteamLobbies::SecondsToAnswer).epsilon(0.01));

	REQUIRE(one->Find(s_Game, {}).IsOk());
	REQUIRE(two->Find(s_Game, {}).IsOk());
	answer = one->Update(s_Step);
	REQUIRE(answer);
	CHECK(answer->Lobbies.empty());
	for (steps = 0; steps < 100; steps++)
		if (two->Update(s_Step))
			break;
	CHECK(steps < 100);
}

TEST_SUITE_END();
