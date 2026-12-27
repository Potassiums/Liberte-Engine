#include "Editor/Commands/Names.h"

#include "Engine/Core/File.h"

#include <format>
#include <string_view>
#include <unordered_set>

namespace Engine::Editor
{

std::string FreeName(const World& world, const std::string& name)
{
	std::unordered_set<std::string_view> taken;
	for (const World::OutlineEntry& entry : world.Outline())
		taken.insert(world.NameOf(entry.At));
	std::string free = name;
	for (int i = 2; taken.contains(free); i++)
		free = std::format("{} {}", name, i);
	return free;
}

std::string FreePath(const std::filesystem::path& project, const std::string& folder, const std::string& name)
{
	const std::filesystem::path file = PathFromUtf8(name);
	const std::string stem = PathToUtf8(file.stem()), ending = PathToUtf8(file.extension()),
					  before = folder.empty() ? "" : folder + "/";
	std::string path = before + name;
	std::error_code code;
	for (int i = 2; std::filesystem::exists(project / PathFromUtf8(path), code); i++)
		path = std::format("{}{} {}{}", before, stem, i, ending);
	return path;
}

} // namespace Engine::Editor
