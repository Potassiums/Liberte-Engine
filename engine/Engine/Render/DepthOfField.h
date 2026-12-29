#pragma once
// Blurs what is nearer or farther away than the camera is focused on, before exposure and glow are worked out.
#include "Engine/Render/Components.h"
#include "Engine/Render/Passes.h"

#include <array>

namespace Engine
{

class DepthOfField
{
public:
	static constexpr uint32_t Mips = 5;
	struct Pictures // Of one view, in half its size. There are none as long as its camera blurs nothing.
	{
		uvec2 Size{0};
		uint32_t TileSize = 0;
		nvrhi::TextureHandle Half, Tiles, Spread, Behind, Before, FullBehind, FullBefore;
		CachedBindings HalveSet, TileSet, SpreadSet, GatherSet, FillSet, LayerSet;
		std::array<CachedBindings, Mips> ShrinkSets;

		// For a view of this size. False: the card has no room for them.
		bool Make(nvrhi::IDevice* device, uvec2 viewSize);
	};

	Result<void> Create(nvrhi::IDevice* device);
	static bool IsOn(const Camera& lens) { return lens.DepthOfField > 0 && lens.Kind == Projection::Perspective; }
	// `distances`: how far away along the view what is solid is.
	void Run(nvrhi::ICommandList* commands, const Camera& lens, Pictures& pictures, nvrhi::ITexture* light,
		nvrhi::ITexture* distances, nvrhi::IFramebuffer* target);

private:
	ComputePass m_Halve, m_Shrink, m_Tile, m_Spread, m_Gather, m_Fill;
	ScreenPass m_Layer;
	nvrhi::SamplerHandle m_Smooth;
};

} // namespace Engine
