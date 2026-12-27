#pragma once
// What every kind of transport promises (Transport.h). The tests of each call CheckContract.
#include "Engine/Network/Transport.h"

#include <doctest/doctest.h>

#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <thread>

namespace Tests
{

using namespace Engine;

inline constexpr double s_Step = 1.0 / 60;

inline std::vector<std::byte> ToBytes(std::string_view text)
{
	const auto bytes = std::as_bytes(std::span(text));
	return {bytes.begin(), bytes.end()};
}

inline std::string ToText(std::span<const std::byte> bytes)
{
	return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
}

// Of one kind of transport.
struct ContractAddresses
{
	std::string First = "memory:a";  // Where the first one that is made can listen,
	std::string Second = "memory:b"; // and where the second one can, while the first does or after that.
	std::string Nobody = "memory:nobody";
	std::string Broken = "memory:";
	std::string Foreign = "steam:1"; // Of another kind.
	bool TakesTime = false;          // What is sent goes through the system, and is not there at once.
};

// What one connection does to another below any session.
struct Pair
{
	explicit Pair(const std::function<std::unique_ptr<Transport>()>& make, const std::string& address = "memory:a",
		bool takesTime = false)
		: A(make()),
		  B(make()),
		  TakesTime(takesTime)
	{
		REQUIRE(A->Listen(address).IsOk());
		Result<ConnectionId> connection = B->Connect(address);
		REQUIRE(connection.IsOk());
		OfB = *connection;
		Run(1);
		REQUIRE(AtA.size() == 1);
		REQUIRE(AtA[0].What == TransportEvent::Kind::Connected);
		CHECK(AtA[0].IsIncoming);
		REQUIRE(AtB.size() == 1);
		REQUIRE(AtB[0].What == TransportEvent::Kind::Connected);
		CHECK(!AtB[0].IsIncoming);
		OfA = AtA[0].Connection;
		AtA.clear();
		AtB.clear();
	}
	void Run(double seconds)
	{
		for (double at = 0; at < seconds; at += s_Step)
		{
			if (A)
				A->Update(s_Step, AtA);
			if (B)
				B->Update(s_Step, AtB);
			if (TakesTime && ++Steps % 4 == 0)
				std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
	}

	std::unique_ptr<Transport> A;
	std::unique_ptr<Transport> B;
	ConnectionId OfA = 0; // What A calls the connection to B.
	ConnectionId OfB = 0;
	std::vector<TransportEvent> AtA;
	std::vector<TransportEvent> AtB;
	bool TakesTime = false;
	int Steps = 0;
};

inline void CheckContract(
	const std::function<std::unique_ptr<Transport>()>& make, const ContractAddresses& addresses = {})
{
	SUBCASE("Reliable messages arrive in order on each channel, also those right before the end")
	{
		Pair pair(make, addresses.First, addresses.TakesTime);
		for (int i = 0; i < 300; i++)
			REQUIRE(pair.B
					->Send(pair.OfB, static_cast<uint8_t>(i % Transport::Channels), Delivery::Reliable,
						ToBytes(std::to_string(i)))
					.IsOk());
		pair.B->Close(pair.OfB);
		CHECK(pair.B->Send(pair.OfB, 0, Delivery::Reliable, ToBytes("late")).IsOk());
		pair.Run(30);
		REQUIRE(pair.AtA.size() == 301);
		CHECK(pair.AtA.back().What == TransportEvent::Kind::Closed);
		std::vector<int> last(Transport::Channels, -1);
		for (int i = 0; i < 300; i++)
		{
			const TransportEvent& event = pair.AtA[i];
			REQUIRE(event.What == TransportEvent::Kind::Message);
			CHECK(event.Connection == pair.OfA);
			CHECK(event.Way == Delivery::Reliable);
			const int number = std::stoi(ToText(event.Bytes));
			CHECK(number % Transport::Channels == event.Channel);
			CHECK(number > last[event.Channel]);
			last[event.Channel] = number;
		}
		CHECK(pair.AtB.empty());
		CHECK(pair.A->Send(pair.OfA, 0, Delivery::Reliable, ToBytes("to nobody")).IsOk());
	}
	SUBCASE("After Close nothing comes any more")
	{
		Pair pair(make, addresses.First, addresses.TakesTime);
		REQUIRE(pair.B->Send(pair.OfB, 0, Delivery::Reliable, ToBytes("one")).IsOk());
		pair.B->Flush();
		pair.A->Close(pair.OfA);
		pair.Run(10);
		CHECK(pair.AtA.empty());
		REQUIRE(pair.AtB.size() == 1);
		CHECK(pair.AtB[0].What == TransportEvent::Kind::Closed);
		CHECK(pair.AtB[0].Reason != "");
	}
	SUBCASE("Who is suddenly gone is told as closed")
	{
		Pair pair(make, addresses.First, addresses.TakesTime);
		pair.A.reset();
		pair.Run(30);
		REQUIRE(pair.AtB.size() == 1);
		CHECK(pair.AtB[0].What == TransportEvent::Kind::Closed);
	}
	SUBCASE("Nobody there, and addresses that are none")
	{
		const std::unique_ptr<Transport> transport = make();
		CHECK(!transport->Connect("").IsOk());
		CHECK(!transport->Connect(addresses.Foreign).IsOk());
		CHECK(!transport->Listen(addresses.Broken).IsOk());
		CHECK(transport->Address() == "");
		const Result<ConnectionId> connection = transport->Connect(addresses.Nobody);
		REQUIRE(connection.IsOk());
		std::vector<TransportEvent> events;
		for (int i = 0; i < 600 && events.empty(); i++)
			transport->Update(s_Step, events);
		REQUIRE(events.size() == 1);
		CHECK(events[0].What == TransportEvent::Kind::Closed);
		CHECK(events[0].Connection == *connection);
		CHECK(events[0].Reason == "there is no answer from " + addresses.Nobody);
	}
	SUBCASE("Who stops listening keeps those who are there")
	{
		Pair pair(make, addresses.First, addresses.TakesTime);
		CHECK(pair.A->Address() == addresses.First);
		CHECK(!pair.A->Listen(addresses.Second).IsOk());
		CHECK(!pair.B->Listen(addresses.First).IsOk());
		pair.A->StopListening();
		CHECK(pair.A->Address() == "");
		REQUIRE(pair.A->Send(pair.OfA, 0, Delivery::Reliable, ToBytes("still here")).IsOk());
		pair.Run(10);
		REQUIRE(pair.AtB.size() == 1);
		CHECK(ToText(pair.AtB[0].Bytes) == "still here");
		CHECK(pair.B->Listen(addresses.Second).IsOk());
	}
}

} // namespace Tests
