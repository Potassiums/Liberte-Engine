#include "SteamLobbies.h"

#include "Engine/Core/Json.h"
#include "Engine/Core/Text.h"

#include <algorithm>
#include <charconv>
#include <format>
#include <tuple>
#include <utility>

namespace Steam
{

using namespace Engine;

namespace
{

// The texts that every lobby of this engine has on Steam.
constexpr const char *s_Game = "game", *s_Version = "version", *s_Address = "address", *s_Name = "name",
					 *s_Members = "members", *s_Most = "most", *s_Texts = "texts";

std::optional<uint32_t> ReadNumber(const std::string& text)
{
	uint32_t number = 0;
	const char* end = text.data() + text.size();
	const auto [stop, error] = std::from_chars(text.data(), end, number);
	return error == std::errc() && stop == end ? std::optional(number) : std::nullopt;
}

// The game's own texts lie on Steam twice: as they are, all in one, and each by itself for searches. Steam says nothing
// about whether "Map" and "map" are the same to it, so those get names that differ in any case.
std::string SearchKey(const std::string& key)
{
	std::string out = "text_";
	for (const char letter : key)
		if ((letter >= 'a' && letter <= 'z') || (letter >= '0' && letter <= '9'))
			out += letter;
		else
			out += std::format("_{:02x}", static_cast<unsigned char>(letter));
	return out;
}

LobbyTexts Write(const LobbyGame& game, const Lobby& lobby)
{
	LobbyTexts texts{{s_Game, CleanLine(game.Id, SteamLobbies::LongestGame)}, {s_Version, std::to_string(game.Version)},
		{s_Address, lobby.Address}, {s_Name, CleanLine(lobby.Name, SteamLobbies::LongestName)},
		{s_Members, std::to_string(lobby.Members)}, {s_Most, std::to_string(lobby.Most)}};
	Json all = Json::MakeObject();
	for (const auto& [key, text] : lobby.Data)
	{
		all.Set(key, text);
		texts[SearchKey(key)] = text;
	}
	texts[s_Texts] = WriteJson(all, JsonStyle::Compact);
	return texts;
}

std::optional<LobbyData> ReadData(const std::string& text)
{
	const Result<Json> all = ReadJson(text);
	if (!all || !all->IsObject())
		return {};
	LobbyData data;
	for (const auto& [key, value] : all->AsObject())
	{
		if (!value.IsString())
			return {};
		data[key] = value.AsString();
	}
	return CheckLobbyData(data) ? std::optional(std::move(data)) : std::nullopt;
}

} // namespace

SteamLobbies::SteamLobbies(std::shared_ptr<SteamClient> client, uint32_t app)
	: m_Client(std::move(client)),
	  m_App(app)
{
	m_Client->m_Lobbies.push_back(this);
}

SteamLobbies::~SteamLobbies()
{
	Close();
	std::erase(m_Client->m_Lobbies, this);
	if (m_Client->m_Maker == this)
		m_Client->m_Maker = nullptr;
	if (m_Client->m_Seeker == this)
		m_Client->m_Seeker = nullptr;
}

// --- to be found -----------------------------------------------------------------------------------------------------

Result<void> SteamLobbies::Open(const LobbyGame& game, const Lobby& lobby)
{
	if (const Result<void> good = CheckLobbyData(lobby.Data); !good)
		return good;
	if (!ReadAddress(lobby.Address))
		return Error{
			std::format("nobody who finds a lobby on Steam can join at '{}'. The session has to be hosted at '{}'",
				lobby.Address, s_AddressStart)};
	if (const Result<void> good = Connect(); !good)
		return good;
	m_Wanted = Write(game, lobby);
	Show();
	return {};
}

void SteamLobbies::Show()
{
	if (m_Lobby == 0)
	{
		if (m_Client->m_IsMaking || m_SecondsToWait > 0)
			return;
		m_Client->m_IsMaking = true;
		m_Client->m_Maker = this;
		Port().CreateLobby();
		return;
	}
	LobbyTexts texts = m_Wanted;
	for (const auto& [key, text] : m_Shown)
		texts.try_emplace(key, ""); // Steam knows no other way to take one away.
	for (const auto& [key, text] : texts)
	{
		const auto shown = m_Shown.find(key);
		if (text == (shown == m_Shown.end() ? "" : shown->second))
			continue;
		if (!Port().SetLobbyText(m_Lobby, key, text))
		{
			Port().LeaveLobby(m_Lobby);
			Lose("Steam does not take what the lobby is to say");
			return;
		}
	}
	m_Shown = m_Wanted;
}

void SteamLobbies::Lose(const std::string& problem)
{
	m_Lobby = 0;
	m_Shown.clear();
	m_SecondsToWait = SecondsToNextTry;
	if (std::exchange(m_Problem, problem) != problem)
		m_Client->m_Tell(std::format("Nobody can find this session on Steam: {}. It is tried again", problem));
}

void SteamLobbies::Close()
{
	m_Wanted.clear();
	m_Problem.clear();
	m_SecondsToWait = 0;
	if (m_Lobby == 0)
		return;
	// A stranger may have gone into it, with a program of their own. Then it does not end, but it leads nowhere.
	static_cast<void>(Port().SetLobbyText(m_Lobby, s_Game, ""));
	Port().LeaveLobby(std::exchange(m_Lobby, 0));
	m_Shown.clear();
}

void SteamLobbies::TakeMade(uint64_t lobby, int why)
{
	if (m_Wanted.empty())
	{
		if (lobby != 0)
			Port().LeaveLobby(lobby);
		return;
	}
	if (lobby == 0)
	{
		Lose(DescribeNoLobby(why));
		return;
	}
	m_Lobby = lobby;
	m_Problem.clear();
	Show();
}

void SteamLobbies::TakeLost(uint64_t lobby)
{
	if (m_Lobby != 0 && lobby == m_Lobby)
		Lose("this computer has lost its connection to Steam for a while");
}

// --- to find ---------------------------------------------------------------------------------------------------------

Result<void> SteamLobbies::Find(const LobbyGame& game, const LobbyData& where)
{
	if (const Result<void> good = CheckLobbyData(where); !good)
		return good;
	if (const Result<void> good = Connect(); !good)
		return good;
	// The number of an App may be shared: Valve's example is. So each search asks for the game as well.
	LobbyTexts texts{{s_Game, CleanLine(game.Id, LongestGame)}, {s_Version, std::to_string(game.Version)}};
	for (const auto& [key, text] : where)
		if (!text.empty()) // On Steam that is the same as none.
			texts[SearchKey(key)] = text;
	if (SteamLobbies* other = std::exchange(m_Client->m_Seeker, this); other && other != this)
		other->TakeFound({}, 0);
	m_Search = Search{.Game = {texts[s_Game], game.Version}, .Where = where};
	m_Answer.reset();
	Port().FindLobbies(texts);
	return {};
}

std::optional<SteamLobbies::Notice> SteamLobbies::Read(uint64_t lobby) const
{
	const auto text = [&](const char* key) { return Port().LobbyText(lobby, key); };
	Notice notice{.Game = {.Id = text(s_Game)}, .Is = {.Address = text(s_Address)}};
	const std::optional<uint32_t> version = ReadNumber(text(s_Version)), members = ReadNumber(text(s_Members)),
								  most = ReadNumber(text(s_Most));
	std::optional<LobbyData> data = ReadData(text(s_Texts));
	if (notice.Game.Id.empty() || !version || !members || !most || !data || !ReadAddress(notice.Is.Address))
		return {};
	notice.Game.Version = *version;
	notice.Is.Name = CleanLine(text(s_Name), LongestName);
	notice.Is.Members = *members;
	notice.Is.Most = *most;
	notice.Is.Data = std::move(*data);
	return notice;
}

void SteamLobbies::TakeFound(const std::vector<uint64_t>& lobbies, int why)
{
	if (!m_Search)
		return;
	const Search search = *std::exchange(m_Search, {});
	LobbyAnswer answer;
	if (why != 0)
		answer.Problem = DescribeNoLobby(why);
	for (const uint64_t lobby : lobbies)
		if (std::optional<Notice> notice = Read(lobby);
			notice && notice->Game == search.Game && HasAll(notice->Is.Data, search.Where))
			answer.Lobbies.push_back(std::move(notice->Is));
	m_Answer = std::move(answer);
}

std::optional<LobbyAnswer> SteamLobbies::Update(double seconds)
{
	m_Client->Update();
	if (m_Client->m_IsStarted)
	{
		m_SecondsToWait -= seconds;
		if (!m_Wanted.empty() && m_Lobby == 0)
			Show();
		if (m_Search && (m_Search->SecondsLeft -= seconds) <= 0)
		{
			if (m_Client->m_Seeker == this)
				m_Client->m_Seeker = nullptr;
			TakeFound({}, LobbyCause::NoAnswer);
		}
		if (m_Reading != 0 && (m_ReadingLeft -= seconds) <= 0)
			TakeRead(m_Reading, LobbyCause::NoAnswer);
		if (m_Client->m_Invited != 0)
		{
			m_Reading = std::exchange(m_Client->m_Invited, 0);
			m_ReadingLeft = SecondsToAnswer;
			Port().ReadLobby(m_Reading);
		}
	}
	return std::exchange(m_Answer, {});
}

// --- people ----------------------------------------------------------------------------------------------------------

std::string SteamLobbies::MyName()
{
	return m_Client->m_IsStarted ? CleanLine(Port().MyName(), LongestName) : "";
}

std::vector<LobbyFriend> SteamLobbies::Friends()
{
	std::vector<LobbyFriend> all;
	if (!m_Client->m_IsStarted)
		return all;
	for (const SteamFriend& known : Port().Friends())
		all.push_back({std::to_string(known.Id), CleanLine(known.Name, LongestName), known.IsOnline, known.IsPlaying});
	std::ranges::sort(all, {},
		[](const LobbyFriend& known) { return std::tuple(!known.IsPlaying, !known.IsOnline, known.Name, known.Id); });
	return all;
}

Result<void> SteamLobbies::Invite(const std::string& id)
{
	const std::optional<uint64_t> account = ReadAccount(id);
	if (!account)
		return Error{std::format("'{}' is nobody's Steam ID. Friends has those of the user's friends", id)};
	if (m_Lobby == 0)
		return Error{m_Problem.empty() ? "Steam has not made the lobby yet. It takes a moment" : m_Problem};
	if (!Port().InviteToLobby(m_Lobby, *account))
		return Error{"Steam could not send the invitation: it is not connected"};
	return {};
}

void SteamLobbies::TakeRead(uint64_t lobby, int why)
{
	if (m_Reading == 0 || lobby != m_Reading)
		return;
	m_Reading = 0;
	if (why == 0)
		m_Invitation = Read(lobby);
	if (why != 0)
		m_Client->m_Tell("The lobby that the invitation leads to is not there any more");
	else if (!m_Invitation)
		m_Client->m_Tell("The invitation leads to a lobby of another game");
}

std::optional<Lobby> SteamLobbies::TakeInvitation(const LobbyGame& game)
{
	const std::optional<Notice> invitation = std::exchange(m_Invitation, {});
	if (!invitation)
		return {};
	// Another version is let through: joining says that it is one, which helps the player more than silence.
	if (invitation->Game.Id == CleanLine(game.Id, LongestGame))
		return invitation->Is;
	m_Client->m_Tell(std::format(
		"The invitation leads to another game, which calls itself '{}'", CleanLine(invitation->Game.Id, LongestGame)));
	return {};
}

void SteamLobbies::TakeArguments(const std::vector<std::string>& arguments)
{
	// Steam starts the game so for somebody who said yes to an invitation while it did not run.
	const auto found = std::ranges::find(arguments, "+connect_lobby");
	if (found == arguments.end() || found + 1 == arguments.end())
		return;
	uint64_t lobby = 0;
	const std::string& number = *(found + 1);
	const char* const end = number.data() + number.size();
	if (const auto [stop, error] = std::from_chars(number.data(), end, lobby); error == std::errc() && stop == end)
		m_Client->m_Invited = lobby;
}

void SteamLobbies::End(const std::string& reason)
{
	Close();
	if (std::exchange(m_Search, {}))
		m_Answer = LobbyAnswer{.Lobbies = {}, .Problem = reason};
	m_Reading = 0;
	m_Invitation.reset();
}

} // namespace Steam
