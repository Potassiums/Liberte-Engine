#pragma once
// A ground in a file of its own, a .terrain. What is read is to the last bit what was written.
#include "Engine/Assets/Asset.h"
#include "Engine/Terrain/Ground.h"

#include <filesystem>
#include <span>

namespace Engine
{

std::vector<std::byte> PackGround(const Ground& ground);
Result<Ground> UnpackGround(std::span<const std::byte> bytes);

Result<Ground> LoadGroundFile(const std::filesystem::path& path, const FileSource* from = nullptr);
Result<void> SaveGroundFile(const std::filesystem::path& path, const Ground& ground);
AssetImporter MakeGroundImporter(); // .terrain

} // namespace Engine
