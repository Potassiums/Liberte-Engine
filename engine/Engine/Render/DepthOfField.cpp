#include "Engine/Render/DepthOfField.h"

#include "Engine/Render/Shaders/SharedTypes.hlsli"

#include <algorithm>
#include <bit>
#include <cmath>

#include "Shaders/DepthOfFieldFillMain.h"
#include "Shaders/DepthOfFieldGatherMain.h"
#include "Shaders/DepthOfFieldHalveMain.h"
#include "Shaders/DepthOfFieldLayerPixel.h"
#include "Shaders/DepthOfFieldShrinkMain.h"
#include "Shaders/DepthOfFieldSpreadMain.h"
#include "Shaders/DepthOfFieldTileMain.h"
#include "Shaders/FinishScreenMain.h"

namespace Engine
{

using nvrhi::BindingSetItem;
using nvrhi::Format;

static_assert(DepthOfField::Mips == Shaders::FocusMips);

// Of the largest circle, as a share of the picture's height. A larger one would need more places than are looked at.
static constexpr float s_MostRadius = 0.04f;

static uvec2 HalfOf(uvec2 size)
{
	return glm::max(size / 2u, uvec2(1));
}

bool DepthOfField::Pictures::Make(nvrhi::IDevice* device, uvec2 viewSize)
{
	if (Half && Size == viewSize)
		return true;
	*this = {};
	const float most = s_MostRadius * static_cast<float>(viewSize.y) * 0.5f;
	const uint32_t tile = std::max(8u, static_cast<uint32_t>(std::ceil(most / Shaders::FocusReach)));
	const uvec2 half = HalfOf(viewSize), tiles = (half + tile - 1u) / tile;
	const auto make = [&](const char* name, Format format, uvec2 extent, uint32_t mips)
	{
		return device->createTexture(nvrhi::TextureDesc()
				.setDebugName(name)
				.setWidth(extent.x)
				.setHeight(extent.y)
				.setMipLevels(mips)
				.setFormat(format)
				.setIsUAV(true)
				.enableAutomaticStateTracking(nvrhi::ResourceStates::ShaderResource));
	};
	const uint32_t mips = std::min(Mips, static_cast<uint32_t>(std::bit_width(std::max(half.x, half.y))));
	Half = make("FocusHalf", Format::RGBA16_FLOAT, half, mips);
	Tiles = make("FocusTiles", Format::R16_FLOAT, tiles, 1);
	Spread = make("FocusSpread", Format::R16_FLOAT, tiles, 1);
	Behind = make("FocusBehind", Format::RGBA16_FLOAT, half, 1);
	Before = make("FocusBefore", Format::RGBA16_FLOAT, half, 1);
	FullBehind = make("FocusFullBehind", Format::RGBA16_FLOAT, half, 1);
	FullBefore = make("FocusFullBefore", Format::RGBA16_FLOAT, half, 1);
	if (!Half || !Tiles || !Spread || !Behind || !Before || !FullBehind || !FullBefore)
	{
		*this = {};
		return false;
	}
	Size = viewSize;
	TileSize = tile;
	return true;
}

Result<void> DepthOfField::Create(nvrhi::IDevice* device)
{
	m_Smooth = device->createSampler(
		nvrhi::SamplerDesc().setAllAddressModes(nvrhi::SamplerAddressMode::Clamp).setAllFilters(true));
	if (!m_Smooth)
		return Error{"the sampler for depth of field could not be created"};
	Result<void> good = m_Halve.Create(device, {"HalveMain", s_DepthOfFieldHalveMain});
	const auto also = [&](Result<void> made)
	{
		if (good && !made)
			good = std::move(made);
	};
	also(m_Shrink.Create(device, {"ShrinkMain", s_DepthOfFieldShrinkMain}));
	also(m_Tile.Create(device, {"TileMain", s_DepthOfFieldTileMain}));
	also(m_Spread.Create(device, {"SpreadMain", s_DepthOfFieldSpreadMain}));
	also(m_Gather.Create(device, {"GatherMain", s_DepthOfFieldGatherMain}));
	also(m_Fill.Create(device, {"FillMain", s_DepthOfFieldFillMain}));
	also(m_Layer.Create(
		device, {"ScreenMain", s_FinishScreenMain}, {"LayerPixel", s_DepthOfFieldLayerPixel}, ScreenMix::Layered));
	return good;
}

void DepthOfField::Run(nvrhi::ICommandList* commands, const Camera& lens, Pictures& pictures, nvrhi::ITexture* light,
	nvrhi::ITexture* distances, nvrhi::IFramebuffer* target)
{
	const uvec2 half = HalfOf(pictures.Size);
	const float height = static_cast<float>(pictures.Size.y);
	const float around = std::max(lens.FocusRange, 0.0f) * 0.5f;
	Shaders::FocusPush push{};
	push.WholeSize = pictures.Size;
	push.Size = half;
	push.SharpFrom = std::max(lens.FocusDistance - around, lens.Near);
	push.SharpTo = std::max(lens.FocusDistance + around, push.SharpFrom);
	push.MostRadius = s_MostRadius * height;
	push.FarRadius = push.MostRadius * std::min(lens.DepthOfField, 1.0f);
	push.TileSize = pictures.TileSize;

	const auto pushed = BindingSetItem::PushConstants(0, sizeof(push));
	const auto mipOf = [](BindingSetItem item, uint32_t mip)
	{ return item.setSubresources(nvrhi::TextureSubresourceSet(mip, 1, 0, 1)); };
	const uvec2 tiles = (half + pictures.TileSize - 1u) / pictures.TileSize;

	m_Halve.Run(commands,
		pictures.HalveSet.Get(m_Halve, nvrhi::BindingSetDesc()
										   .addItem(pushed)
										   .addItem(BindingSetItem::Texture_SRV(0, light))
										   .addItem(BindingSetItem::Texture_SRV(1, distances))
										   .addItem(mipOf(BindingSetItem::Texture_UAV(0, pictures.Half), 0))),
		push, GroupsOf8(half.x), GroupsOf8(half.y));
	for (uint32_t mip = 1; mip < pictures.Half->getDesc().mipLevels; mip++)
	{
		push.Mip = mip;
		m_Shrink.Run(commands,
			pictures.ShrinkSets[mip].Get(
				m_Shrink, nvrhi::BindingSetDesc()
							  .addItem(pushed)
							  .addItem(mipOf(BindingSetItem::Texture_SRV(2, pictures.Half), mip - 1))
							  .addItem(mipOf(BindingSetItem::Texture_UAV(0, pictures.Half), mip))),
			push, GroupsOf8(std::max(half.x >> mip, 1u)), GroupsOf8(std::max(half.y >> mip, 1u)));
	}
	m_Tile.Run(commands,
		pictures.TileSet.Get(m_Tile, nvrhi::BindingSetDesc()
										 .addItem(pushed)
										 .addItem(mipOf(BindingSetItem::Texture_SRV(2, pictures.Half), 0))
										 .addItem(BindingSetItem::Texture_UAV(2, pictures.Tiles))),
		push, GroupsOf8(tiles.x), GroupsOf8(tiles.y));
	m_Spread.Run(commands,
		pictures.SpreadSet.Get(m_Spread, nvrhi::BindingSetDesc()
											 .addItem(pushed)
											 .addItem(BindingSetItem::Texture_SRV(3, pictures.Tiles))
											 .addItem(BindingSetItem::Texture_UAV(2, pictures.Spread))),
		push, GroupsOf8(tiles.x), GroupsOf8(tiles.y));
	m_Gather.Run(commands,
		pictures.GatherSet.Get(m_Gather, nvrhi::BindingSetDesc()
											 .addItem(pushed)
											 .addItem(BindingSetItem::Texture_SRV(2, pictures.Half))
											 .addItem(BindingSetItem::Texture_SRV(3, pictures.Spread))
											 .addItem(BindingSetItem::Texture_UAV(0, pictures.Behind))
											 .addItem(BindingSetItem::Texture_UAV(1, pictures.Before))),
		push, GroupsOf8(half.x), GroupsOf8(half.y));
	m_Fill.Run(commands,
		pictures.FillSet.Get(m_Fill, nvrhi::BindingSetDesc()
										 .addItem(pushed)
										 .addItem(BindingSetItem::Texture_SRV(3, pictures.Spread))
										 .addItem(BindingSetItem::Texture_SRV(4, pictures.Behind))
										 .addItem(BindingSetItem::Texture_SRV(5, pictures.Before))
										 .addItem(BindingSetItem::Texture_UAV(0, pictures.FullBehind))
										 .addItem(BindingSetItem::Texture_UAV(1, pictures.FullBefore))),
		push, GroupsOf8(half.x), GroupsOf8(half.y));
	m_Layer.Run(commands,
		pictures.LayerSet.Get(m_Layer, nvrhi::BindingSetDesc()
										   .addItem(pushed)
										   .addItem(BindingSetItem::Texture_SRV(1, distances))
										   .addItem(BindingSetItem::Texture_SRV(4, pictures.FullBehind))
										   .addItem(BindingSetItem::Texture_SRV(5, pictures.FullBefore))
										   .addItem(BindingSetItem::Sampler(0, m_Smooth))),
		target, push);
}

} // namespace Engine
