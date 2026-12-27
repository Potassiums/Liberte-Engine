#pragma once
// A ground in a file of its own, a .terrain. What is read is to the last bit what was written.
#include "Engine/Assets/Asset.h"
#include "Engine/Terrain/Ground.h"

#include <filesystem>
#include <map>
#include <span>

namespace Engine
{

std::vector<std::byte> PackGround(const Ground& ground);
// Packs one again and again while somebody works on it: only the blocks that were not in it the last time take time.
class GroundPacker
{
public:
	std::vector<std::byte> Pack(const Ground& ground);

private:
	std::map<std::shared_ptr<const void>, std::vector<std::byte>> m_Blocks; // Those of the last one.
};
Result<Ground> UnpackGround(std::span<const std::byte> bytes);

Result<Ground> LoadGroundFile(const std::filesystem::path& path, const FileSource* from = nullptr);
Result<void> SaveGroundFile(const std::filesystem::path& path, const Ground& ground);
AssetImporter MakeGroundImporter(); // .terrain

} // namespace Engine
