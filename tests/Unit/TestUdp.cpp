// Connections through the system's own network, on this computer only.
#include "Engine/Core/Log.h"
#include "Engine/Network/NetworkSession.h"
#include "Engine/Network/TransportKinds.h"
#include "Engine/Network/UdpSocket.h"
#include "Engine/Network/UdpTransport.h"

#include "Unit/TransportContract.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <random>

using namespace Engine;
using namespace Tests;

namespace
{

std::shared_ptr<UdpNetwork> Open()
{
	Result<std::shared_ptr<UdpNetwork>> network = OpenUdp();
	REQUIRE(network.IsOk());
	return network.Take();
}

// Where nobody listens. The system does not give the same one again soon.
std::string FreeAddress()
{
	UdpTransport transport(Open());
	REQUIRE(transport.Listen("udp:127.0.0.1:0").IsOk());
	return transport.Address();
}

uint16_t PortOf(const std::string& address)
{
	return static_cast<uint16_t>(std::stoi(address.substr(address.rfind(':') + 1)));
}

ContractAddresses Addresses()
{
	return {.First = FreeAddress(),
		.Second = FreeAddress(),
		.Nobody = FreeAddress(),
		.Broken = "udp:127.0.0.1:70000",
		.Foreign = "memory:a",
		.TakesTime = true};
}

// Until something is so, which takes real time here.
template <class Step>
bool WaitFor(Step&& isDone)
{
	for (int i = 0; i < 5000; i++)
	{
		if (isDone())
			return true;
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}
	return false;
}

SessionSettings Settings(std::string name)
{
	return {.Game = "example.punch", .Name = std::move(name)};
}

} // namespace

TEST_SUITE_BEGIN("Udp");

TEST_CASE("Two programs keep to what all transports promise over UDP")
{
	CheckContract([] { return std::make_unique<UdpTransport>(Open()); }, Addresses());
}

TEST_CASE("Two in one program keep to what all transports promise over UDP")
{
	const std::shared_ptr<UdpNetwork> network = Open();
	CheckContract([&] { return std::make_unique<UdpTransport>(network); }, Addresses());
}

TEST_CASE("An address says where to listen and where to connect, and what is wrong with it")
{
	const std::shared_ptr<UdpNetwork> network = Open();
	const uint16_t usual = PortOf(FreeAddress());
	UdpTransport host(network, usual), other(network, usual);
	const auto listen = [&](const char* address)
	{
		const Result<void> good = host.Listen(address);
		return good ? "" : good.GetError().Message;
	};
	const auto connect = [&](const char* address)
	{
		const Result<ConnectionId> good = host.Connect(address);
		return good ? "" : good.GetError().Message;
	};
	CHECK(listen("udp") == "'udp' is not the address of a computer. It has to look like 'udp:' or 'udp:7777'");
	CHECK(listen("udp:127.0.0.1:x") == "'udp:127.0.0.1:x' has no valid port. Ports are 1 to 65535");
	CHECK(listen("udp:300.0.0.1") == "there is no computer with the name '300.0.0.1'");
	CHECK(connect("udp:") == "'udp:' is not the address of a computer. It has to look like 'udp:192.168.0.5:7777'");
	CHECK(connect("udp:7777") ==
		  "'udp:7777' is not the address of a computer. It has to look like 'udp:192.168.0.5:7777'");
	CHECK(connect("udp:127.0.0.1:0") == "'udp:127.0.0.1:0' has no valid port. Ports are 1 to 65535");
	// The tests have to stay here.
	CHECK(connect("udp:192.0.2.1:7777").find(s_OnlyHereVariable) != std::string::npos);
	CHECK(listen("udp:192.0.2.1:7777").find(s_OnlyHereVariable) != std::string::npos);

	CHECK(listen("udp:") == "");
	CHECK(host.Address() == "udp:127.0.0.1:" + std::to_string(usual));
	const Result<void> taken = other.Listen("udp:");
	REQUIRE(!taken.IsOk());
	CHECK(taken.GetError().Message.find("another one is already listening at") == 0);
	UdpTransport stranger(Open(), usual); // As another program would.
	const Result<void> alsoTaken = stranger.Listen("udp:");
	REQUIRE(!alsoTaken.IsOk());
	CHECK(alsoTaken.GetError().Message.find("it cannot listen on port " + std::to_string(usual)) == 0);
	REQUIRE(other.Listen("udp:0").IsOk());
	CHECK(PortOf(other.Address()) != 0);
	CHECK(other.Address() != host.Address());

	std::vector<TransportEvent> atHost, atGuest;
	REQUIRE(stranger.Connect("udp:localhost").IsOk()); // At the usual port.
	CHECK(WaitFor(
		[&]
		{
			host.Update(s_Step, atHost);
			stranger.Update(s_Step, atGuest);
			return !atHost.empty() && !atGuest.empty();
		}));
	CHECK(atGuest[0].What == TransportEvent::Kind::Connected);
}

TEST_CASE("Large messages arrive whole over UDP, and one that is slower than what it is sent says so")
{
	const std::shared_ptr<UdpNetwork> network = Open();
	Pair pair([&] { return std::make_unique<UdpTransport>(network); }, FreeAddress(), true);
	std::vector<std::byte> large(Transport::MostBytes);
	std::mt19937 random(7);
	std::ranges::generate(large, [&] { return static_cast<std::byte>(random()); });
	REQUIRE(pair.B->Send(pair.OfB, 3, Delivery::Reliable, large).IsOk());
	REQUIRE(pair.B->Send(pair.OfB, 4, Delivery::Reliable, {}).IsOk());
	REQUIRE(pair.B->Send(pair.OfB, 5, Delivery::Unreliable, std::span(large).first(5000)).IsOk());
	CHECK(pair.B->Numbers(pair.OfB).BytesWaiting == large.size() + 5000);
	CHECK(WaitFor(
		[&]
		{
			pair.Run(s_Step);
			return pair.AtA.size() == 3;
		}));
	for (const TransportEvent& event : pair.AtA)
	{
		CHECK(event.Way == (event.Channel == 5 ? Delivery::Unreliable : Delivery::Reliable));
		CHECK(event.Bytes.size() == (event.Channel == 3 ? large.size() : event.Channel == 4 ? 0 : 5000));
		CHECK(std::ranges::equal(event.Bytes, std::span(large).first(event.Bytes.size())));
	}
	CHECK(WaitFor(
		[&]
		{
			pair.Run(s_Step);
			return pair.B->Numbers(pair.OfB).BytesWaiting == 0;
		}));

	pair.AtA.clear();
	size_t sent = 0;
	Result<void> good;
	while (sent < 100 && (good = pair.B->Send(pair.OfB, 0, Delivery::Reliable, large)).IsOk())
		sent++;
	CHECK(sent == 8);
	REQUIRE(!good.IsOk());
	CHECK(good.GetError().Message == "4194304 bytes are already waiting to be sent");
	CHECK(WaitFor(
		[&]
		{
			pair.Run(s_Step);
			return pair.AtA.size() == sent;
		}));
}

TEST_CASE("A host begins the next session at the same port while the last one still says goodbye")
{
	const std::vector<TransportKind> kinds = MakeEngineTransports();
	const std::string address = FreeAddress();
	const auto make = [&](const char* name)
	{ return std::make_unique<NetworkSession>(OpenTransport(kinds, address, 0).Take(), Settings(name)); };
	std::vector<std::unique_ptr<NetworkSession>> all;
	const auto run = [&](auto isDone)
	{
		return WaitFor(
			[&]
			{
				for (const auto& session : all)
				{
					static_cast<void>(session->Receive(s_Step));
					session->Flush();
				}
				return isDone();
			});
	};
	for (int i = 0; i < 3; i++)
	{
		all.push_back(make("Ann"));
		all.push_back(make("Ben"));
		NetworkSession &host = *all[all.size() - 2], &guest = *all.back();
		const Result<void> good = host.StartHosting(address);
		REQUIRE_MESSAGE(good.IsOk(), good.GetError().Message);
		REQUIRE(guest.Join(address).IsOk());
		CHECK(run([&] { return host.Members().size() == 2 && guest.State() == SessionState::Running; }));
		// Not a step goes by between this and the next session.
		REQUIRE(host.SendToAll(SendWay::Reliable, ToBytes("the last word")).IsOk());
		host.Leave();
	}
	CHECK(run(
		[&] { return std::ranges::all_of(all, [](const auto& one) { return one->State() == SessionState::Ended; }); }));

	// A program that ends says goodbye in time, also when the last word is not even sent.
	all.clear();
	auto host = make("Ann"), guest = make("Ben");
	REQUIRE(host->StartHosting(address).IsOk());
	REQUIRE(guest->Join(address).IsOk());
	std::vector<SessionEvent> heard;
	const auto listen = [&]
	{
		if (host)
			static_cast<void>(host->Receive(s_Step));
		for (SessionEvent& event : guest->Receive(s_Step))
			heard.push_back(std::move(event));
		return heard.size();
	};
	CHECK(WaitFor([&] { return listen() == 2; }));
	std::thread other(
		[&, mine = std::move(host)]() mutable
		{
			static_cast<void>(mine->SendToAll(SendWay::Reliable, ToBytes("the last word")));
			mine->Leave();
			mine.reset();
		});
	other.join();
	CHECK(WaitFor([&] { return listen() == 4; }));
	CHECK(ToText(heard[2].Bytes) == "the last word");
	CHECK(heard[3].Cause == EndCause::HostLeft);
}

TEST_CASE("Time that one transport is told does not go by for another one of the same program")
{
	// As in a rematch: the last session is updated beside the new one, each with the whole length of the step.
	const std::shared_ptr<UdpNetwork> network = Open();
	UdpTransport last(network), next(network);
	const std::string nobody = FreeAddress();
	REQUIRE(next.Connect(nobody).IsOk());
	std::vector<TransportEvent> events, others;
	for (int i = 0; i < 16; i++) // 4 seconds of the 5 that it tries.
	{
		last.Update(0.25, others);
		next.Update(0.25, events);
	}
	CHECK(events.empty());
	for (int i = 0; i < 8; i++)
		next.Update(0.25, events);
	REQUIRE_EQ(events.size(), 1);
	CHECK_EQ(events[0].Reason, "there is no answer from " + nobody);
	CHECK(others.empty());
}

TEST_CASE("What strangers send to the port of a session does it no harm")
{
	const std::string address = FreeAddress();
	NetworkSession host(std::make_unique<UdpTransport>(Open()), Settings("Ann"));
	NetworkSession guest(std::make_unique<UdpTransport>(Open()), Settings("Ben"));
	REQUIRE(host.StartHosting(address).IsOk());
	REQUIRE(guest.Join(address).IsOk());
	const auto step = [&]
	{
		static_cast<void>(host.Receive(s_Step));
		static_cast<void>(guest.Receive(s_Step));
		host.Flush();
		guest.Flush();
	};
	CHECK(WaitFor(
		[&]
		{
			step();
			return guest.State() == SessionState::Running;
		}));

	const UdpAddress to = UdpAddress::ThisComputer(PortOf(address));
	std::mt19937 random(11);
	Result<UdpSocket> opened = UdpSocket::Open(UdpAddress::ThisComputer(0));
	REQUIRE(opened.IsOk());
	UdpSocket stranger = opened.Take();
	// What the way in looks like, so that some of it gets further than the first byte: nobody's number, a time, and the
	// request to connect.
	const std::vector<uint8_t> request = {0x8F, 0xFF, 0, 1, 0x82, 0xFF, 0, 1, 0, 0, 0xFF, 0xFF, 0, 0, 5, 0x70, 0, 1, 0,
		0, 0, 0, 0, 9, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x13, 0x88, 0, 0, 0, 2, 0, 0, 0, 2, 0x4C, 0x55, 0x70, 0x31, 0x31};
	for (int i = 0; i < 20'000; i++)
	{
		std::vector<std::byte> bytes;
		if (i % 2)
		{
			for (const uint8_t byte : request)
				bytes.push_back(static_cast<std::byte>(random() % 20 ? byte : random()));
			bytes.resize(random() % 4 ? bytes.size() : random() % (bytes.size() + 100));
		}
		else
		{
			bytes.resize(random() % 64);
			std::ranges::generate(bytes, [&] { return static_cast<std::byte>(random()); });
		}
		stranger.Send(to, bytes);
		if (i % 50 == 0)
			step();
	}
	CHECK(host.Members().size() == 2);
	REQUIRE(guest.SendToAll(SendWay::Reliable, ToBytes("still here")).IsOk());
	CHECK(WaitFor(
		[&]
		{
			guest.Flush();
			for (const SessionEvent& event : host.Receive(s_Step))
				if (event.What == SessionEvent::Kind::Message)
					return ToText(event.Bytes) == "still here";
			static_cast<void>(guest.Receive(s_Step));
			return false;
		}));
}

TEST_SUITE_END();
