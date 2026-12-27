#pragma once
// Stands in for Steam and everybody who uses it, as far as Valve's headers say how that behaves: news comes late, what
// is on different lanes overtakes each other, and a connection that has ended has to be closed here as well. What is
// asked of it that Steam does not allow is written down as a mistake.
#include "SteamPort.h"

#include "Engine/Core/Result.h"

#include <algorithm>
#include <deque>
#include <format>
#include <map>
#include <memory>
#include <set>
#include <string>

namespace Tests
{

class FakeSteam
{
public:
	static constexpr uint64_t FirstUser = 76561197960265801;
	static constexpr uint64_t FirstLobby = 109775240917155840;

	struct User
	{
		bool IsStarted = false;
		bool IsListening = false;
		bool WantsToEnd = false; // Steam itself.
		int Starts = 0;
		uint32_t App = 0;
		std::string Problem; // Why it does not start.
		size_t Room = 4 * 1024 * 1024;
		std::deque<std::pair<int, Steam::SteamNews>> News; // And when it is told.

		std::string Name;
		std::vector<Steam::SteamFriend> Friends;
		int LobbyProblem = 0;   // Why it can have none, and find none.
		bool IsOffline = false; // It can neither read a lobby nor invite.
		bool IsMaking = false;
		int Made = 0;             // Lobbies.
		std::set<uint64_t> Known; // Lobbies whose texts it may read.
	};
	struct Lobby
	{
		uint64_t Owner = 0;
		std::set<uint64_t> Members;
		Steam::LobbyTexts Texts; // By keys in small letters: nobody may rely on their case.
	};
	struct End
	{
		uint64_t Owner = 0;
		Steam::SteamConnection Other = 0; // 0: there is none, or none any more.
		bool IsOpen = false;
		bool IsOver = false;
		size_t Waiting = 0; // Bytes of its that have not arrived.
		std::deque<std::pair<int, Steam::SteamMessage>> Inbox;
	};

	int Late = 3; // Calls of Update, of anybody, until something arrives.
	int Now = 0;
	std::map<uint64_t, User> Users;
	std::map<Steam::SteamConnection, End> Ends; // Empty in the end: nothing was forgotten.
	std::map<uint64_t, Lobby> Lobbies;          // Likewise.
	std::vector<std::string> Mistakes;

	std::unique_ptr<Steam::SteamPort> MakePort(uint64_t user);

	void Tell(Steam::SteamConnection connection, Steam::SteamNews::Kind what, int why = 0, int late = 0)
	{
		Users[Ends[connection].Owner].News.push_back(
			{Now + std::max(late, Late), {.What = what, .Connection = connection, .Why = why}});
	}
	void Tell(uint64_t user, Steam::SteamNews news, int late = 0)
	{
		Users[user].News.push_back({Now + std::max(late, Late), std::move(news)});
	}
	uint64_t MakeLobby(uint64_t owner, Steam::LobbyTexts texts = {})
	{
		const uint64_t id = FirstLobby + ++m_LastLobby;
		Lobbies[id] = {.Owner = owner, .Members = {owner}, .Texts = std::move(texts)};
		return id;
	}
	// The user goes out of it, whether they want to or not.
	void Remove(uint64_t user, uint64_t lobby)
	{
		const auto found = Lobbies.find(lobby);
		if (found == Lobbies.end() || found->second.Members.erase(user) == 0)
			return;
		if (found->second.Members.empty())
			Lobbies.erase(found);
		else if (found->second.Owner == user)
			found->second.Owner = *found->second.Members.begin(); // Steam chooses another one.
	}
	// The user has said yes to a friend, in Steam.
	void Accept(uint64_t user, uint64_t lobby)
	{
		Tell(user, {.What = Steam::SteamNews::Kind::Invited, .Lobby = lobby});
	}
	// Of a program that crashes, or of a computer that is switched off: nobody says goodbye.
	void Vanish(uint64_t user)
	{
		for (auto end = Ends.begin(); end != Ends.end();)
		{
			if (end->second.Owner != user)
			{
				++end;
				continue;
			}
			Part(end->second.Other, Steam::Cause::OtherIsSilent, 20);
			end = Ends.erase(end);
		}
		for (uint64_t lobby = FirstLobby + 1; lobby <= FirstLobby + m_LastLobby; lobby++)
			Remove(user, lobby);
		User left;
		left.Name = Users[user].Name;
		left.Friends = Users[user].Friends;
		Users[user] = std::move(left);
	}
	// The other end is over.
	void Part(Steam::SteamConnection other, int why, int late = 0)
	{
		const auto found = Ends.find(other);
		if (found == Ends.end() || found->second.IsOver)
			return;
		found->second.Other = 0;
		found->second.IsOver = true;
		Tell(other, Steam::SteamNews::Kind::Closed, why, late);
	}
	End* Find(uint64_t user, Steam::SteamConnection connection, const char* what)
	{
		const auto found = Ends.find(connection);
		if (Users[user].IsStarted && found != Ends.end() && found->second.Owner == user)
			return &found->second;
		Mistakes.push_back(std::format("{} of a connection that is not there", what));
		return nullptr;
	}
	Steam::SteamConnection Add(uint64_t owner)
	{
		m_Last += 1234567;
		Ends[m_Last].Owner = owner;
		return m_Last;
	}

private:
	Steam::SteamConnection m_Last = 0;
	uint64_t m_LastLobby = 0;
};

class FakeSteamPort final : public Steam::SteamPort
{
public:
	FakeSteamPort(FakeSteam& steam, uint64_t user)
		: m_Steam(steam),
		  m_User(user)
	{
	}
	Engine::Result<void> Start(uint32_t app) override
	{
		FakeSteam::User& user = Self();
		if (user.IsStarted)
			m_Steam.Mistakes.push_back("started twice");
		if (!user.Problem.empty())
			return Engine::Error{user.Problem};
		user.IsStarted = true;
		user.App = app;
		user.Starts++;
		return {};
	}
	void Stop() override
	{
		if (!Self().IsStarted)
			m_Steam.Mistakes.push_back("stopped twice");
		const int starts = Self().Starts;
		m_Steam.Vanish(m_User);
		Self().Starts = starts;
	}
	uint64_t Me() const override
	{
		if (!m_Steam.Users[m_User].IsStarted)
			m_Steam.Mistakes.push_back("asked who is signed in without Steam");
		return m_User;
	}
	bool Update(std::vector<Steam::SteamNews>& news) override
	{
		m_Steam.Now++;
		for (auto& queue = Self().News; !queue.empty() && queue.front().first <= m_Steam.Now; queue.pop_front())
		{
			const Steam::SteamNews& what = queue.front().second;
			if (what.What == Steam::SteamNews::Kind::LobbyMade)
				Self().IsMaking = false;
			if (what.What == Steam::SteamNews::Kind::LobbyRead)
				Self().Known.insert(what.Lobby);
			if (what.What == Steam::SteamNews::Kind::LobbiesFound)
				Self().Known.insert(what.Lobbies.begin(), what.Lobbies.end());
			if (const auto end = m_Steam.Ends.find(what.Connection);
				end != m_Steam.Ends.end() && what.What == Steam::SteamNews::Kind::Opened)
				end->second.IsOpen = true;
			news.push_back(what); // Also about one that was closed here since, as Steam does.
		}
		return !Self().WantsToEnd;
	}
	bool Listen() override
	{
		Self().IsListening = true;
		return true;
	}
	Steam::SteamConnection Connect(uint64_t other) override
	{
		const Steam::SteamConnection mine = m_Steam.Add(m_User);
		const auto user = m_Steam.Users.find(other);
		if (user == m_Steam.Users.end() || !user->second.IsStarted || !user->second.IsListening)
		{
			m_Steam.Ends[mine].IsOver = true;
			m_Steam.Tell(mine, Steam::SteamNews::Kind::Closed, Steam::Cause::NoAnswer, 50);
			return mine;
		}
		const Steam::SteamConnection theirs = m_Steam.Add(other);
		m_Steam.Ends[mine].Other = theirs;
		m_Steam.Ends[theirs].Other = mine;
		m_Steam.Tell(theirs, Steam::SteamNews::Kind::Asked);
		return mine;
	}
	bool Accept(Steam::SteamConnection connection) override
	{
		FakeSteam::End* end = m_Steam.Find(m_User, connection, "Accept");
		if (!end || end->IsOver)
			return false;
		m_Steam.Tell(connection, Steam::SteamNews::Kind::Opened);
		m_Steam.Tell(end->Other, Steam::SteamNews::Kind::Opened);
		return true;
	}
	void Close(Steam::SteamConnection connection, int why) override
	{
		FakeSteam::End* end = m_Steam.Find(m_User, connection, "Close");
		if (!end)
			return;
		if (why > 2999)
			m_Steam.Mistakes.push_back(std::format("closed with Steam's own number {}", why));
		// After all that was sent.
		m_Steam.Part(end->Other, why, m_Steam.Late + 1);
		m_Steam.Ends.erase(connection);
	}
	Steam::SendResult Send(
		Steam::SteamConnection connection, uint16_t lane, bool isReliable, std::span<const std::byte> bytes) override
	{
		FakeSteam::End* end = m_Steam.Find(m_User, connection, "Send");
		if (!end || end->IsOver)
			return Steam::SendResult::Gone;
		if (end->Waiting + bytes.size() > Self().Room)
			return Steam::SendResult::Full;
		if (!isReliable && !end->IsOpen)
			return Steam::SendResult::Sent; // And lost, because there is no way yet.
		end->Waiting += bytes.size();
		m_Steam.Ends[end->Other].Inbox.push_back({m_Steam.Now + m_Steam.Late,
			{.Lane = lane, .IsReliable = isReliable, .Bytes = {bytes.begin(), bytes.end()}}});
		return Steam::SendResult::Sent;
	}
	void Flush(Steam::SteamConnection connection) override { m_Steam.Find(m_User, connection, "Flush"); }
	void Receive(Steam::SteamConnection connection, std::vector<Steam::SteamMessage>& messages) override
	{
		FakeSteam::End* end = m_Steam.Find(m_User, connection, "Receive");
		if (!end)
			return;
		if (!end->IsOpen)
			m_Steam.Mistakes.push_back("Receive before the connection was open");
		const size_t before = messages.size();
		for (; !end->Inbox.empty() && end->Inbox.front().first <= m_Steam.Now; end->Inbox.pop_front())
		{
			Steam::SteamMessage& message = end->Inbox.front().second;
			if (const auto other = m_Steam.Ends.find(end->Other); other != m_Steam.Ends.end())
				other->second.Waiting -= message.Bytes.size();
			messages.push_back(std::move(message));
		}
		// Nothing says which of two lanes is first.
		std::stable_sort(messages.begin() + static_cast<std::ptrdiff_t>(before), messages.end(),
			[](const auto& a, const auto& b) { return a.Lane > b.Lane; });
	}
	Engine::ConnectionNumbers Numbers(Steam::SteamConnection connection) const override
	{
		const FakeSteam::End* end = m_Steam.Find(m_User, connection, "Numbers");
		return {.Loss = 0, .BytesWaiting = end ? end->Waiting : 0};
	}

	std::string MyName() const override
	{
		CheckIsStarted("asked for the name");
		return m_Steam.Users[m_User].Name;
	}
	std::vector<Steam::SteamFriend> Friends() const override
	{
		CheckIsStarted("asked for friends");
		return m_Steam.Users[m_User].Friends;
	}
	void CreateLobby() override
	{
		CheckIsStarted("made a lobby");
		if (std::exchange(Self().IsMaking, true))
			m_Steam.Mistakes.push_back("asked for a second lobby before the first was there");
		Steam::SteamNews news{.What = Steam::SteamNews::Kind::LobbyMade, .Why = Self().LobbyProblem};
		if (news.Why == 0)
		{
			news.Lobby = m_Steam.MakeLobby(m_User);
			Self().Made++;
		}
		m_Steam.Tell(m_User, news);
	}
	void LeaveLobby(uint64_t lobby) override
	{
		if (const auto found = m_Steam.Lobbies.find(lobby);
			found == m_Steam.Lobbies.end() || !found->second.Members.contains(m_User))
			m_Steam.Mistakes.push_back("left a lobby that it was not in");
		m_Steam.Remove(m_User, lobby);
	}
	void FindLobbies(const Steam::LobbyTexts& where) override
	{
		CheckIsStarted("looked for lobbies");
		std::erase_if(
			Self().News, [](const auto& news) { return news.second.What == Steam::SteamNews::Kind::LobbiesFound; });
		Steam::SteamNews news{.What = Steam::SteamNews::Kind::LobbiesFound, .Why = Self().LobbyProblem};
		for (const auto& [id, lobby] : m_Steam.Lobbies)
			if (std::ranges::all_of(where, [&](const auto& text) { return TextOf(id, text.first) == text.second; }) &&
				news.Why == 0)
				news.Lobbies.push_back(id);
		m_Steam.Tell(m_User, news);
	}
	void ReadLobby(uint64_t lobby) override
	{
		CheckIsStarted("read a lobby");
		m_Steam.Tell(m_User, {.What = Steam::SteamNews::Kind::LobbyRead,
								 .Why = Self().IsOffline || !m_Steam.Lobbies.contains(lobby) ? 2 : 0,
								 .Lobby = lobby});
	}
	std::string LobbyText(uint64_t lobby, const std::string& key) const override
	{
		if (!m_Steam.Users[m_User].Known.contains(lobby))
			m_Steam.Mistakes.push_back("read the texts of a lobby that it knows nothing of");
		return TextOf(lobby, key);
	}
	bool SetLobbyText(uint64_t lobby, const std::string& key, const std::string& text) override
	{
		const auto found = m_Steam.Lobbies.find(lobby);
		if (found == m_Steam.Lobbies.end() || found->second.Owner != m_User)
		{
			m_Steam.Mistakes.push_back("wrote on a lobby that is not its own");
			return false;
		}
		if (key.size() > 255 || text.size() > 8192)
			m_Steam.Mistakes.push_back("wrote more than fits");
		if (Self().IsOffline)
			return false;
		found->second.Texts[Small(key)] = text;
		// Everybody in it hears of that, and so does who wrote it.
		for (const uint64_t member : found->second.Members)
			m_Steam.Tell(member, {.What = Steam::SteamNews::Kind::LobbyRead, .Lobby = lobby});
		return true;
	}
	bool InviteToLobby(uint64_t lobby, uint64_t user) override
	{
		if (const auto found = m_Steam.Lobbies.find(lobby);
			found == m_Steam.Lobbies.end() || !found->second.Members.contains(m_User))
			m_Steam.Mistakes.push_back("invited into a lobby that it is not in");
		if (Self().IsOffline)
			return false;
		m_Steam.Accept(user, lobby); // They say yes at once.
		return true;
	}

private:
	FakeSteam::User& Self() { return m_Steam.Users[m_User]; }
	void CheckIsStarted(const char* what) const
	{
		if (!m_Steam.Users[m_User].IsStarted)
			m_Steam.Mistakes.push_back(std::format("{} without Steam", what));
	}
	static std::string Small(std::string key)
	{
		for (char& letter : key)
			if (letter >= 'A' && letter <= 'Z')
				letter = static_cast<char>(letter - 'A' + 'a');
		return key;
	}
	std::string TextOf(uint64_t lobby, const std::string& key) const
	{
		const auto found = m_Steam.Lobbies.find(lobby);
		if (found == m_Steam.Lobbies.end())
			return "";
		const auto text = found->second.Texts.find(Small(key));
		return text == found->second.Texts.end() ? "" : text->second;
	}

	FakeSteam& m_Steam;
	uint64_t m_User;
};

inline std::unique_ptr<Steam::SteamPort> FakeSteam::MakePort(uint64_t user)
{
	return std::make_unique<FakeSteamPort>(*this, user);
}

} // namespace Tests
