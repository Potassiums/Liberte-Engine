#pragma once
// What materials made of nodes look like, in small pictures. Rays cannot run the nodes of whatever they hit, so they
// get a plain material with these pictures in its place. They are drawn as if the material lay on a square that is a
// metre wide and has the texture coordinates 0 to 1, at the beginning of the game's time.
#include "Engine/Render/Passes.h"
#include "Engine/Render/RenderAssets.h"

#include <unordered_map>

namespace Engine
{

class MaterialPictures
{
public:
	Result<void> Create(nvrhi::IDevice* device);

	// Before Get, for each picture: if assets or shaders have changed since the last time all are drawn anew.
	void Begin(RenderAssets& assets);
	// Between the two of RenderAssets: where the plain material is in the buffer of materials. That of the material
	// itself if it has no shader, or if there is no room for more textures.
	uint32_t Get(AssetId id, const MaterialOnCard& material, RenderAssets& assets);
	// After the two of RenderAssets, and before anything looks at the pictures: draws those that are not there yet.
	void Draw(nvrhi::ICommandList* commands, const RenderAssets& assets);

private:
	static constexpr uint32_t s_Size = 64, s_Mips = 7;
	struct Picture
	{
		std::array<nvrhi::TextureHandle, 3> Textures; // Colour and opacity, roughness and metalness, and what glows.
		std::array<uint32_t, 3> Places{};             // In the table.
		nvrhi::FramebufferHandle Target;
		uint32_t ShaderNumber = 0;
		MaterialOnCard Material; // What is to be drawn, and without a shader once it was.
		uint32_t Plain = 0;      // In the buffer of materials.
		bool IsKnown = false;    // Since the last change.
		bool HasNoRoom = false;  // In the table.
	};
	void DropWhatChanged(RenderAssets& assets);
	bool Make(Picture& picture, RenderAssets& assets);
	void Shrink(nvrhi::ICommandList* commands, nvrhi::ITexture* texture);

	nvrhi::IDevice* m_Device = nullptr;
	nvrhi::ShaderHandle m_Vertex;
	nvrhi::BindingLayoutHandle m_Layout;
	ComputePass m_Shrink;
	CachedBindings m_Set;
	std::unordered_map<AssetId, Picture> m_Pictures;
	std::unordered_map<uint32_t, nvrhi::GraphicsPipelineHandle> m_Pipelines; // By the numbers of shaders.
	uint64_t m_Generation = 0;                                               // Of the assets.
	bool m_HasNew = false;
};

} // namespace Engine
