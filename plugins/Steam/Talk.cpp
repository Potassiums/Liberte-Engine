// SteamTalk: two people try out whether games would reach each other through Steam. docs/NETWORKING.md says how.
#include "Engine/Core/Failures.h"
#include "Engine/Network/MemoryTransport.h"
#include "Engine/Network/NetworkSession.h"
#include "Engine/Network/Packet.h"
#include "SteamClient.h"
#include "SteamSdk.h"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <format>
#include <string>
#include <thread>

using namespace Engine;

namespace
{

constexpr double s_Step = 1.0 / 60;
constexpr double s_Seconds = 30;      // For which they talk.
constexpr double s_Farewell = 1;      // Until the last word has arrived.
constexpr size_t s_LargeOne = 60'000; // Bytes. One a second is so large, to see that it holds up nobody.

constexpr const char* s_Usage = "SteamTalk host               waits for another player and shows its address\n"
								"SteamTalk join <address>     talks to the host at this address for 30 seconds\n"
								"SteamTalk alone              tests this program itself, without Steam\n"
								"  --app <number>             the App ID. 480, Valve's example, by default\n"
								"Both need Steam to be running, each with its own account.\n";

int Fail(const std::string& message)
{
	std::fprintf(stderr, "%s\n", message.c_str());
	return 1;
}

// What came from the other side.
struct Heard
{
	uint32_t Reliable = 0;
	uint32_t Newest = 0;
	uint32_t Large = 0;
	bool IsInOrder = true;

	void Read(const SessionEvent& event)
	{
		PacketReader packet(event.Bytes);
		const auto number = static_cast<uint32_t>(packet.Unsigned());
		if (event.Channel == 1)
			Newest++;
		else if (event.Channel == 2)
			Large++;
		else
			IsInOrder &= number == ++Reliable;
	}
};

// One side of the talk.
class Talk
{
public:
	Talk(std::unique_ptr<Transport> transport, const std::string& name, bool isQuiet)
		: m_Session(std::move(transport),
			  // The first connection through the relays can take longer than later ones.
			  {.Game = "engine.steam-talk", .Version = 1, .Name = name, .MostMembers = 2, .SecondsToJoin = 30}),
		  m_IsQuiet(isQuiet)
	{
	}
	NetworkSession& Session() { return m_Session; }

	// False: it is over.
	bool Step(double seconds)
	{
		if (m_IsOver)
			m_Farewell -= seconds;
		for (const SessionEvent& event : m_Session.Receive(seconds))
			Take(event);
		if (m_Other == 0 || m_IsOver)
			return m_Farewell > 0;
		m_Age += seconds;
		for (m_ToSend += seconds; m_ToSend >= s_Step; m_ToSend -= s_Step)
			Speak();
		m_Session.Flush();
		if ((m_UntilReport -= seconds) <= 0)
		{
			m_UntilReport += 1;
			Report();
		}
		// The guest ends it, and says goodbye after all that it has said.
		if (!m_Session.IsHost() && m_Age >= s_Seconds)
		{
			m_Session.Leave();
			m_IsOver = true;
		}
		return true;
	}
	bool Judge() const
	{
		const bool isGood = m_Problem.empty() && m_Other != 0 && m_Heard.IsInOrder && m_Sent > 0 &&
							m_Heard.Reliable >= 0.9 * m_Sent && m_Heard.Large > 0;
		std::printf("%s\n",
			isGood ? "It works: all reliable messages arrived in order." : ("It does not work. " + m_Problem).c_str());
		return isGood;
	}

private:
	void Take(const SessionEvent& event)
	{
		switch (event.What)
		{
		case SessionEvent::Kind::Joined:
			if (event.Peer == m_Session.Me())
				break;
			m_Other = event.Peer;
			std::printf("Connected.\n");
			break;
		case SessionEvent::Kind::Message:
			m_Heard.Read(event);
			break;
		case SessionEvent::Kind::Left:
		case SessionEvent::Kind::Ended:
			if (!m_IsOver && event.Cause != EndCause::Left)
				m_Problem = event.Text.empty() ? "the connection was lost" : event.Text;
			m_IsOver = true;
			break;
		}
	}
	void Speak()
	{
		m_Sent++;
		PacketWriter packet;
		packet.Unsigned(m_Sent);
		Give(SendWay::Reliable, packet.Written(), 0);
		Give(SendWay::Newest, packet.Written(), 1);
		if (m_Sent % 60 == 0)
		{
			std::vector<std::byte> large(s_LargeOne);
			std::ranges::copy(packet.Written(), large.begin());
			Give(SendWay::Reliable, large, 2);
		}
	}
	void Give(SendWay way, std::span<const std::byte> bytes, uint8_t channel)
	{
		if (const Result<void> good = m_Session.Send(m_Other, way, bytes, channel); !good)
			m_Problem = good.GetError().Message;
	}
	void Report() const
	{
		if (m_IsQuiet)
			return;
		const PeerNumbers numbers = m_Session.Numbers(m_Other).value_or(PeerNumbers());
		std::printf("%3.0f s  ping %3.0f ms  loss %4.1f %%  heard %u reliable%s, %u of the unreliable, %u large\n",
			m_Age, numbers.Ping.value_or(0) * 1000, numbers.Loss * 100.0, m_Heard.Reliable,
			m_Heard.IsInOrder ? "" : " IN WRONG ORDER", m_Heard.Newest, m_Heard.Large);
		std::fflush(stdout);
	}

	NetworkSession m_Session;
	bool m_IsQuiet;
	PeerId m_Other = 0;
	Heard m_Heard;
	uint32_t m_Sent = 0;
	double m_Age = 0;
	double m_ToSend = 0;
	double m_UntilReport = 1;
	double m_Farewell = s_Farewell;
	bool m_IsOver = false;
	std::string m_Problem;
};

// Both sides in one program and without Steam: shows that whatever goes wrong with Steam is not this program's fault.
int TalkAlone()
{
	const auto network = std::make_shared<MemoryNetwork>();
	Talk host(std::make_unique<MemoryTransport>(network), "Host", true);
	Talk guest(std::make_unique<MemoryTransport>(network), "Guest", true);
	if (!host.Session().StartHosting("memory:talk") || !guest.Session().Join("memory:talk"))
		return Fail("the two could not connect");
	for (bool goesOn = true; goesOn;)
	{
		const bool hostGoesOn = host.Step(s_Step);
		goesOn = guest.Step(s_Step) || hostGoesOn;
	}
	const bool isHostGood = host.Judge();
	return guest.Judge() && isHostGood ? 0 : 1;
}

} // namespace

int main(int argc, char** argv)
{
	SendFailuresToStderr();
	std::vector<std::string> words;
	uint32_t app = 480;
	for (int i = 1; i < argc; i++)
	{
		if (std::strcmp(argv[i], "--app") != 0)
		{
			words.emplace_back(argv[i]);
			continue;
		}
		const char* number = ++i < argc ? argv[i] : "";
		const char* end = number + std::strlen(number);
		if (const auto [stop, error] = std::from_chars(number, end, app); error != std::errc() || stop != end)
			return Fail("--app needs a number");
	}
	if (words.size() == 1 && words[0] == "alone")
		return TalkAlone();
	const bool isHost = words.size() == 1 && words[0] == "host";
	if (!isHost && !(words.size() == 2 && words[0] == "join"))
		return Fail(s_Usage);

	const auto client = std::make_shared<Steam::SteamClient>(
		Steam::MakeSteamSdk(), [](const std::string& message) { std::printf("%s\n", message.c_str()); });
	Result<std::unique_ptr<Transport>> transport = Steam::SteamClient::Open(client, app);
	if (!transport)
		return Fail(transport.GetError().Describe());
	Talk talk(transport.Take(), isHost ? "Host" : "Guest", false);
	NetworkSession& session = talk.Session();
	if (const Result<void> good = isHost ? session.StartHosting("steam:") : session.Join(words[1]); !good)
		return Fail(good.GetError().Describe());
	if (isHost)
		std::printf("Waiting. On the other computer: SteamTalk join %s\n", session.Address().c_str());
	std::fflush(stdout);
	auto last = std::chrono::steady_clock::now();
	for (bool goesOn = true; goesOn;)
	{
		std::this_thread::sleep_for(std::chrono::milliseconds(4));
		const auto now = std::chrono::steady_clock::now();
		goesOn = talk.Step(std::chrono::duration<double>(now - last).count());
		last = now;
	}
	return talk.Judge() ? 0 : 1;
}
