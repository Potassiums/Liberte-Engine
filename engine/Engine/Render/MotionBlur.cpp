#include "Engine/Render/MotionBlur.h"

#include <nvrhi/utils.h>

#include <algorithm>
#include <cmath>
#include <utility>

#include "Shaders/MotionBlurBlurMain.h"
#include "Shaders/MotionBlurSpreadMain.h"
#include "Shaders/MotionBlurTileMain.h"
#include "Shaders/MotionBlurWayMain.h"

namespace Engine
{

using nvrhi::BindingSetItem;
using nvrhi::Format;

// For how long light is gathered at an amount of 1. So streaks are as long on a screen with 144 pictures a second as on
// one with 60.
static constexpr double s_MostSeconds = 1.0 / 30;
// Of half a streak, as a share of the picture's height. In a longer one the gaps between the places that are looked at
// would be seen.
static constexpr float s_MostLength = 0.04f;

static uvec2 SizeOf(nvrhi::ITexture* texture)
{
	return {texture->getDesc().width, texture->getDesc().height};
}

static uvec2 TilesOf(uvec2 size, uint32_t tile)
{
	return (size + tile - 1u) / tile;
}

bool MotionBlur::Pictures::Make(nvrhi::IDevice* device, const nvrhi::TextureHandle& depth)
{
	if (Target && Depth == depth)
		return true;
	*this = {};
	const uvec2 size = SizeOf(depth);
	TileSize = std::max(4u, static_cast<uint32_t>(std::ceil(s_MostLength * static_cast<float>(size.y))));
	const auto make = [&](const char* name, Format format, uvec2 extent, bool isTarget)
	{
		return device->createTexture(nvrhi::TextureDesc()
				.setDebugName(name)
				.setWidth(extent.x)
				.setHeight(extent.y)
				.setFormat(format)
				.setIsRenderTarget(isTarget)
				.setIsUAV(!isTarget)
				.enableAutomaticStateTracking(nvrhi::ResourceStates::ShaderResource));
	};
	Moved = make("Moved", Format::RG16_FLOAT, size, true);
	Ways = make("Ways", Format::RGBA16_FLOAT, size, false);
	Tiles = make("WaysInTiles", Format::RG16_FLOAT, TilesOf(size, TileSize), false);
	Longest = make("LongestWays", Format::RG16_FLOAT, TilesOf(size, TileSize), false);
	Blurred = make("MotionBlurred", Format::RGBA16_FLOAT, size, false);
	if (Moved && Ways && Tiles && Longest && Blurred)
		Target =
			device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(Moved).setDepthAttachment(depth));
	if (!Target)
	{
		*this = {};
		return false;
	}
	Depth = depth;
	return true;
}

Result<void> MotionBlur::Create(nvrhi::IDevice* device)
{
	m_Device = device;
	m_Constants = device->createBuffer(
		nvrhi::utils::CreateVolatileConstantBufferDesc(sizeof(Shaders::MotionConstants), "Motion", 16));
	m_Layout = device->createBindingLayout(nvrhi::BindingLayoutDesc()
			.setVisibility(nvrhi::ShaderType::AllGraphics)
			.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(2))
			.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(41)));
	if (!m_Constants || !m_Layout)
		return Error{"the resources for motion blur could not be created"};
	Result<void> good = m_Way.Create(device, {"WayMain", s_MotionBlurWayMain});
	if (good)
		good = m_Tile.Create(device, {"TileMain", s_MotionBlurTileMain});
	if (good)
		good = m_Spread.Create(device, {"SpreadMain", s_MotionBlurSpreadMain});
	if (good)
		good = m_Blur.Create(device, {"BlurMain", s_MotionBlurBlurMain});
	return good;
}

void MotionBlur::Begin(nvrhi::ICommandList* commands, Pictures& pictures, const mat4& clipFromWorld,
	const mat4& clipBefore, double seconds, float amount)
{
	const uvec2 size = SizeOf(pictures.Depth);
	Shaders::MotionConstants constants{};
	constants.ClipBefore = clipBefore;
	// Far from the world's origin both are large numbers that nearly cancel each other out.
	constants.ClipBeforeFromClip = mat4(glm::dmat4(clipBefore) * glm::inverse(glm::dmat4(clipFromWorld)));
	constants.Size = vec2(size);
	constants.Share = static_cast<float>(std::clamp(amount, 0.0f, 1.0f) * s_MostSeconds / seconds * 0.5);
	constants.Most = s_MostLength * static_cast<float>(size.y);
	constants.PixelCount = size;
	constants.TileSize = pictures.TileSize;
	commands->writeBuffer(m_Constants, &constants, sizeof(constants));
}

nvrhi::IBindingSet* MotionBlur::Resources(Pictures& pictures, nvrhi::IBuffer* before)
{
	return pictures.DrawSet.Get(m_Device, m_Layout,
		nvrhi::BindingSetDesc()
			.addItem(BindingSetItem::ConstantBuffer(2, m_Constants))
			.addItem(BindingSetItem::StructuredBuffer_SRV(41, before)));
}

nvrhi::ITexture* MotionBlur::Run(
	nvrhi::ICommandList* commands, Pictures& pictures, nvrhi::ITexture* light, nvrhi::ITexture* distances)
{
	const uvec2 size = SizeOf(pictures.Depth), tiles = TilesOf(size, pictures.TileSize);
	const auto constants = BindingSetItem::ConstantBuffer(2, m_Constants);
	m_Way.Run(commands,
		pictures.WaySet.Get(m_Way,
			nvrhi::BindingSetDesc()
				.addItem(constants)
				.addItem(BindingSetItem::Texture_SRV(1, pictures.Depth))
				.addItem(
					BindingSetItem::Texture_SRV(2, distances).setSubresources(nvrhi::TextureSubresourceSet(0, 1, 0, 1)))
				.addItem(BindingSetItem::Texture_SRV(3, pictures.Moved))
				.addItem(BindingSetItem::Texture_UAV(0, pictures.Ways))),
		GroupsOf8(size.x), GroupsOf8(size.y));
	m_Tile.Run(commands,
		pictures.TileSet.Get(m_Tile, nvrhi::BindingSetDesc()
										 .addItem(constants)
										 .addItem(BindingSetItem::Texture_SRV(4, pictures.Ways))
										 .addItem(BindingSetItem::Texture_UAV(1, pictures.Tiles))),
		GroupsOf8(tiles.x), GroupsOf8(tiles.y));
	m_Spread.Run(commands,
		pictures.SpreadSet.Get(m_Spread, nvrhi::BindingSetDesc()
											 .addItem(constants)
											 .addItem(BindingSetItem::Texture_SRV(5, pictures.Tiles))
											 .addItem(BindingSetItem::Texture_UAV(1, pictures.Longest))),
		GroupsOf8(tiles.x), GroupsOf8(tiles.y));
	m_Blur.Run(commands,
		pictures.BlurSet.Get(m_Blur, nvrhi::BindingSetDesc()
										 .addItem(constants)
										 .addItem(BindingSetItem::Texture_SRV(0, light))
										 .addItem(BindingSetItem::Texture_SRV(4, pictures.Ways))
										 .addItem(BindingSetItem::Texture_SRV(5, pictures.Longest))
										 .addItem(BindingSetItem::Texture_UAV(0, pictures.Blurred))),
		GroupsOf8(size.x), GroupsOf8(size.y));
	return pictures.Blurred;
}

} // namespace Engine
