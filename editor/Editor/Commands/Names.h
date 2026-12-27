#pragma once
// Names for what is new.
#include "Engine/World/World.h"

#include <filesystem>
#include <string>

namespace Engine::Editor
{

// "Cube", and if there is one already "Cube 2".
std::string FreeName(const World& world, const std::string& name);

// The same for a file in a folder of the project: "Terrains/Terrain 2.terrain".
std::string FreePath(const std::filesystem::path& project, const std::string& folder, const std::string& name);

} // namespace Engine::Editor
