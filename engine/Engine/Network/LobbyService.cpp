#include "Engine/Network/LobbyService.h"

#include "Engine/Core/Id.h"
#include "Engine/Core/Text.h"

#include <algorithm>
#include <format>

namespace Engine
{

Result<void> CheckLobbyData(const LobbyData& data)
{
	if (data.size() > LobbyService::MostTexts)
		return Error{std::format("a lobby can have at most {} texts, not {}", LobbyService::MostTexts, data.size())};
	size_t bytes = 0;
	for (const auto& [key, text] : data)
	{
		if (key.empty() || key.size() > LobbyService::LongestKey || CleanLine(key, key.size()) != key)
			return Error{std::format(
				"'{}' is not a valid name for a text of a lobby. It has to be 1 to {} bytes long, without line breaks",
				CleanLine(key, LobbyService::LongestKey), LobbyService::LongestKey)};
		if (text.size() > LobbyService::LongestText || CleanLine(text, text.size()) != text)
			return Error{std::format("the text '{}' of a lobby has to be a single line of at most {} bytes", key,
				LobbyService::LongestText)};
		bytes += key.size() + text.size();
	}
	if (bytes > LobbyService::MostDataBytes)
		return Error{std::format("the texts of a lobby have {} bytes together, but at most {} are allowed", bytes,
			LobbyService::MostDataBytes)};
	return {};
}

bool HasAll(const LobbyData& data, const LobbyData& where)
{
	return std::ranges::all_of(where,
		[&](const auto& wanted)
		{
			const auto found = data.find(wanted.first);
			return found != data.end() && found->second == wanted.second;
		});
}

std::string MakeLobbyCode()
{
	constexpr std::string_view letters = "23456789ABCDEFGHJKMNPQRSTUVWXYZ"; // Without 0, O, 1, I and L.
	std::string code;
	for (uint64_t bits = RandomBits(); code.size() < 6; bits /= letters.size())
		code += letters[bits % letters.size()];
	return code;
}

} // namespace Engine
