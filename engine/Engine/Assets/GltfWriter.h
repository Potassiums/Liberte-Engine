#pragma once
// Writes models as .glb files, so that other programs can change them. Whoever reads one of these gets the same meshes
// and the same skeleton, to the last bit.
#include "Engine/Animation/Skeleton.h"
#include "Engine/Assets/Gltf.h"
#include "Engine/Assets/Mesh.h"
#include "Engine/Assets/Model.h"

namespace Engine
{

struct GltfNode
{
	std::string Name;
	int Parent = -1; // Comes before its children.
	Placement Place;
	std::string Joint; // As in ModelNode.
	std::string MeshName;
	std::shared_ptr<const Mesh> Shape; // Null: none.
};

struct GltfScene
{
	std::vector<GltfNode> Nodes;
	std::shared_ptr<const Skeleton> Joints; // Null: none.
	std::vector<AssetId> Sources;           // The meshes and the skeleton that it was made from.
};
// Without its cameras, lights and animations.
Result<GltfScene> ToGltfScene(AssetView& assets, const Model& model);

struct WrittenGltf
{
	std::vector<std::byte> Bytes;
	// Which material each one in the file was. Not everything that ours can do has a place in glTF, so whoever imports
	// it may go on with these.
	std::vector<MaterialSlot> Materials;
	std::vector<AssetId> Sources; // All whose content is in it: those of the scene, the materials and their textures.
};
// With its materials and their textures.
Result<WrittenGltf> WriteGlb(AssetView& assets, const GltfScene& scene);

} // namespace Engine
