#pragma once
// What the system shows of a program before it runs: its picture and its name.
#include "Engine/Core/Image.h"

#include <filesystem>
#include <string>

namespace Engine::Editor
{

// Changes them in the file of a program, which must not be running. Null: it keeps its picture. Only programs of
// Windows have either; for others nothing happens.
Result<void> DressProgram(const std::filesystem::path& program, const std::string& name, const Image* picture);

} // namespace Engine::Editor
