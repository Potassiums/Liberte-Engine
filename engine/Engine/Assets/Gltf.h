#pragma once
// glTF 2.0 files, as text (.gltf) or in one piece (.glb).
#include "Engine/Assets/Asset.h"
#include "Engine/Reflect/Type.h"

namespace Engine
{

// A material of a file that is drawn with one from elsewhere.
struct MaterialSlot
{
	std::string Name; // Of the material in the file. A program that writes the file anew keeps it.
	AssetId Material;
	bool operator==(const MaterialSlot&) const = default;
};
void Describe(StructBuilder<MaterialSlot>& type);

struct ModelSettings
{
	std::vector<MaterialSlot> Materials; // The others are drawn as the file says.
};
void Describe(StructBuilder<ModelSettings>& type);

// Meshes, the tree of nodes, materials, textures, cameras and lights. Of the extensions: KHR_lights_punctual,
// KHR_materials_emissive_strength, KHR_materials_unlit, KHR_mesh_quantization and KHR_texture_transform.
AssetImporter MakeGltfImporter();

} // namespace Engine
