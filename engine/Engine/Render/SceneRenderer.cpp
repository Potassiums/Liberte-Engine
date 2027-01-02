#include "Engine/Render/SceneRenderer.h"

#include "Engine/Core/Hash.h"
#include "Engine/Core/Log.h"
#include "Engine/Modelling/ModellingComponents.h"
#include "Engine/Render/AtmosphereMaps.h"
#include "Engine/Render/BouncedLight.h"
#include "Engine/Render/Cascades.h"
#include "Engine/Render/CloudPainter.h"
#include "Engine/Render/DecalPainter.h"
#include "Engine/Render/DepthOfField.h"
#include "Engine/Render/FlatPainter.h"
#include "Engine/Render/InterfacePainter.h"
#include "Engine/Render/KeptTextures.h"
#include "Engine/Render/LightGrid.h"
#include "Engine/Render/LightShafts.h"
#include "Engine/Render/MotionBlur.h"
#include "Engine/Render/NodePictures.h"
#include "Engine/Render/ParticlePainter.h"
#include "Engine/Render/RenderAssets.h"
#include "Engine/Render/SkyMaps.h"
#include "Engine/Render/TerrainPainter.h"
#include "Engine/Render/ViewRays.h"
#include "Engine/Sky/Daylight.h"

#include <nvrhi/utils.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <format>
#include <iterator>
#include <map>
#include <numbers>
#include <set>
#include <span>
#include <tuple>
#include <unordered_map>
#include <utility>

#include "Shaders/AtmosphereSkyAtmospherePixel.h"
#include "Shaders/BloomDownMain.h"
#include "Shaders/BloomUpMain.h"
#include "Shaders/DepthPrepassCutoutPixel.h"
#include "Shaders/DepthPrepassPixel.h"
#include "Shaders/DepthPrepassVertex.h"
#include "Shaders/DepthShadowCutoutPixel.h"
#include "Shaders/DepthShadowCutoutVertex.h"
#include "Shaders/DepthShadowVertex.h"
#include "Shaders/ExposureBeginMain.h"
#include "Shaders/ExposureChooseMain.h"
#include "Shaders/ExposureCountMain.h"
#include "Shaders/FinishCopyPixel.h"
#include "Shaders/FinishEdgePixel.h"
#include "Shaders/FinishScreenMain.h"
#include "Shaders/FinishTonePixel.h"
#include "Shaders/GraphVertexCameraVertex.h"
#include "Shaders/GraphVertexShadowVertex.h"
#include "Shaders/MotionMotionPixel.h"
#include "Shaders/MotionMotionVertex.h"
#include "Shaders/OcclusionBlurMain.h"
#include "Shaders/OcclusionDistanceMain.h"
#include "Shaders/OcclusionOcclusionMain.h"
#include "Shaders/OcclusionShrinkMain.h"
#include "Shaders/OverlayFacePixel.h"
#include "Shaders/OverlayFaceVertex.h"
#include "Shaders/OverlayLinePixel.h"
#include "Shaders/OverlayLineVertex.h"
#include "Shaders/OverlayMaskPixel.h"
#include "Shaders/OverlayMaskVertex.h"
#include "Shaders/OverlayOverlayPixel.h"
#include "Shaders/SkinPlaceMain.h"
#include "Shaders/SkinShapeMain.h"
#include "Shaders/SkinSkinMain.h"
#include "Shaders/SurfaceSkyPixel.h"
#include "Shaders/SurfaceSkyVertex.h"
#include "Shaders/SurfaceSurfacePixel.h"
#include "Shaders/SurfaceSurfaceVertex.h"
#include "Shaders/WireframeMeshVertex.h"
#include "Shaders/WireframeSquareVertex.h"
#include "Shaders/WireframeWirePixel.h"

namespace Engine
{

using nvrhi::BindingSetItem;
using nvrhi::Format;
using nvrhi::ResourceStates;
using nvrhi::TextureSubresourceSet;

static_assert(Shaders::CascadeCount == s_CascadeCount);
static_assert(Shaders::ClusterColumns == LightGrid::Columns && Shaders::ClusterRows == LightGrid::Rows &&
			  Shaders::ClusterSlices == LightGrid::Slices);
static_assert(
	sizeof(Shaders::FrameConstants) == 400 && sizeof(Shaders::Instance) == 64 && sizeof(Shaders::MaterialData) == 128 &&
	sizeof(Shaders::LightData) == 64 && sizeof(Shaders::ShadowView) == 80 && sizeof(Shaders::JointMatrix) == 48 &&
	sizeof(Shaders::SkyMoment) == 272 && sizeof(Shaders::CloudSky) == 208 && sizeof(Shaders::CloudShadow) == 96);

static constexpr uint32_t s_SunShadowSize = 2048, s_LampShadowSize = 1024;
static constexpr uint32_t s_MostLampShadows = 24; // Four megabytes each.
static constexpr uint32_t s_OcclusionMips = 5;
static constexpr uint32_t s_MostBloomMips = 8;
static constexpr float s_BloomSpread = 0.7f;
static constexpr uint32_t s_BrightnessSteps = 256;
static constexpr double s_OutlineTurn = 4, s_GlowPulse = 3; // Seconds.

void Describe(EnumBuilder<RenderShow>& type)
{
	type.Name("RenderShow").Value("Picture", RenderShow::Picture).Value("Occlusion", RenderShow::Occlusion);
	type.Value("Normals", RenderShow::Normals).Value("Wireframe", RenderShow::Wireframe);
}

// ---------------------------------------------------------------------------------------------------------------------

class ViewBuffers
{
public:
	uvec2 Size{0};
	nvrhi::TextureHandle Depth, Normals, Distances, NoisyOcclusion, Occlusion, Light, Toned, BloomDown, BloomUp;
	nvrhi::TextureHandle Mask;  // Of what is outlined. Null until something is.
	nvrhi::TextureHandle Wires; // Of a view of lines, and only as long as that is shown.
	nvrhi::FramebufferHandle PrepassTarget, SurfaceTarget, LightTarget, TonedTarget, MaskTarget, WireTarget;
	uint32_t BloomMips = 0;
	nvrhi::BufferHandle Exposure, Counts;
	bool IsNew = true;  // Nothing was drawn yet, so there is nothing to adapt from.
	double Seconds = 0; // Since the first picture.
	AirVolume Haze;
	CloudPainter::Pictures Clouds;
	LightShafts::Pictures Shafts;
	DecalPainter::Pictures Decals;
	DepthOfField::Pictures Focus;
	MotionBlur::Pictures Motion;
	std::unique_ptr<ViewRays> Rays; // Null: it sends none.
	// With these settings the card had no room for them at this size.
	std::optional<GraphicsSettings> TooMuchForRays;

	CachedBindings Lighting, Atmosphere, MakeDistances, ComputeOcclusion, BlurOcclusion, BeginExposure, CountLight,
		ChooseExposure, Tone, SmoothEdges, Copy, MaskDepth, Overlay, Faces, Lines;
	std::array<CachedBindings, s_OcclusionMips> ShrinkDistances;
	std::array<CachedBindings, s_MostBloomMips> BloomDownSets, BloomUpSets;
	PassTimer Timer;

	// False: the card has no room for pictures of this size.
	bool Resize(nvrhi::IDevice* device, uvec2 size, RenderShow show)
	{
		if (show != RenderShow::Wireframe)
		{
			Wires = nullptr;
			WireTarget = nullptr;
		}
		else if ((!Wires || Size != size) && !MakeWires(device, size))
			return false;
		if (!Exposure)
		{
			const auto make = [&](const char* name, size_t count, uint32_t stride)
			{
				return device->createBuffer(nvrhi::BufferDesc()
						.setDebugName(name)
						.setByteSize(count * stride)
						.setStructStride(stride)
						.setCanHaveUAVs(true)
						.enableAutomaticStateTracking(ResourceStates::ShaderResource));
			};
			Exposure = make("Exposure", 1, sizeof(Shaders::ExposureState));
			Counts = make("Brightnesses", s_BrightnessSteps, sizeof(uint32_t));
		}
		if (Size == size)
			return true;
		Size = size;
		TooMuchForRays.reset();
		Mask = nullptr;
		Decals = {};
		const auto make = [&](const char* name, Format format, bool isTarget, uvec2 extent, uint32_t mips = 1)
		{
			nvrhi::TextureDesc desc;
			desc.setDebugName(name).setWidth(extent.x).setHeight(extent.y).setMipLevels(mips).setFormat(format);
			desc.setIsRenderTarget(isTarget).setIsUAV(!isTarget);
			return device->createTexture(desc.enableAutomaticStateTracking(ResourceStates::ShaderResource));
		};
		Depth = make("Depth", Format::D32, true, size);
		Normals = make("Normals", Format::RG16_SNORM, true, size);
		Distances = make("Distances", Format::R32_FLOAT, false, size, HasOcclusion() ? s_OcclusionMips : 1);
		NoisyOcclusion = make("NoisyOcclusion", Format::R8_UNORM, false, size);
		Occlusion = make("Occlusion", Format::R8_UNORM, false, size);
		Light = make("Light", Format::RGBA16_FLOAT, true, size);
		Toned = make("Toned", Format::RGBA8_UNORM, true, size);
		// Down to a few pixels, so that the glow is as wide in a small picture as in a large one.
		const uvec2 half = glm::max(size / 2u, uvec2(1));
		BloomMips =
			std::clamp(static_cast<uint32_t>(std::bit_width(std::min(half.x, half.y))) - 2, 1u, s_MostBloomMips);
		if (std::min(half.x, half.y) < 4)
			BloomMips = 1;
		BloomDown = make("BloomDown", Format::RGBA16_FLOAT, false, half, BloomMips);
		BloomUp = make("BloomUp", Format::RGBA16_FLOAT, false, half, BloomMips);

		for (const nvrhi::TextureHandle& texture :
			{Depth, Normals, Distances, NoisyOcclusion, Occlusion, Light, Toned, BloomDown, BloomUp})
			if (!texture)
			{
				Size = uvec2(0);
				return false;
			}
		PrepassTarget =
			device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(Normals).setDepthAttachment(Depth));
		SurfaceTarget =
			device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(Light).setDepthAttachment(Depth));
		LightTarget = device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(Light));
		TonedTarget = device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(Toned));
		return true;
	}
	// False: there is no room for it. With four samples of each pixel its lines are smooth.
	bool MakeWires(nvrhi::IDevice* device, uvec2 size)
	{
		Wires = device->createTexture(nvrhi::TextureDesc()
				.setDebugName("Wires")
				.setDimension(nvrhi::TextureDimension::Texture2DMS)
				.setSampleCount(4)
				.setWidth(size.x)
				.setHeight(size.y)
				.setFormat(Format::RGBA8_UNORM)
				.setIsRenderTarget(true)
				.enableAutomaticStateTracking(ResourceStates::RenderTarget));
		if (Wires)
			WireTarget = device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(Wires));
		return Wires != nullptr;
	}
	// False: there is no room for it.
	bool MakeMask(nvrhi::IDevice* device)
	{
		if (Mask)
			return true;
		Mask = device->createTexture(nvrhi::TextureDesc()
				.setDebugName("Mask")
				.setWidth(Size.x)
				.setHeight(Size.y)
				.setFormat(Format::RG8_UNORM)
				.setIsRenderTarget(true)
				.enableAutomaticStateTracking(ResourceStates::ShaderResource));
		if (Mask)
			MaskTarget = device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(Mask));
		return Mask != nullptr;
	}
	bool HasOcclusion() const { return std::min(Size.x, Size.y) >= 32; }
};

// ---------------------------------------------------------------------------------------------------------------------

namespace
{

float ShareOf(double clock, double length) // How far it is through something that happens again and again, 0 to 1.
{
	return static_cast<float>(clock / length - std::floor(clock / length));
}

struct DrawItem // A part of a mesh somewhere in the scene.
{
	const MeshOnCard* Mesh = nullptr;
	uint32_t Part = 0;
	uint32_t Instance = 0;
	const GraphOnCard* Shader = nullptr; // Null: the engine's own.
	MaterialMode Mode = MaterialMode::Opaque;
	bool IsTwoSided = false;
	bool IsMirrored = false;
	bool CastsShadows = false;
	bool IsMoving = false; // By itself, and somebody wants to know: see RenderMotion.
	uint32_t Rank = 0;     // In the outliner, as RenderThing.Order.
	int Skin = -1;         // Its vertices are moved: which of the skins.
	uint8_t Outline = 0;   // As Shaders::InstanceOutline.
	uint64_t Order = 0;    // The same for all that can be drawn at once.
	Bounds Box;
	uint32_t Particles = 0;  // It is drawn for so many. Their numbers are in the list of drawn instances already,
	uint32_t FirstDrawn = 0; // from here on.
};

struct Skin // A mesh that follows the joints of a character, or whose vertices somebody has set.
{
	const MeshOnCard* Mesh = nullptr;
	const RenderCharacter* Character = nullptr; // One of the two is there.
	const MeshShape* Shape = nullptr;
	const mat4* World = nullptr; // In the scene, from where its moved vertices are.
	size_t Thing = 0;            // In the scene.
	size_t Number = 0;           // Of the character.
	Bounds Box;
	bool IsSeen = false;      // By the camera or a light, or rays may meet it.
	uint32_t FirstVertex = 0; // Where its moved vertices are.
	uint64_t Form = 0;        // Another number when they are elsewhere in the model.
};

struct Batch // Items with everything but their places in common.
{
	const DrawItem* Item = nullptr;
	uint32_t First = 0; // In the list of drawn instances.
	uint32_t Count = 0;
};

enum class DrawPass : uint8_t
{
	SunShadow,
	LampShadow,
	Prepass,
	Decal,
	Surface,
	TransparentBack, // The far sides of two-sided things, before their near ones.
	Transparent,
	Motion, // How far what moves by itself has got.
	Flat,
	Particles,
	Background,
	Atmosphere,
	Mask,
	FlatMask,
	Wires,     // The edges of all triangles,
	FlatWires, // and of the squares of sprites and tiles.
	TerrainSunShadow,
	TerrainLampShadow,
	TerrainPrepass,
	Terrain,
	TerrainMask,
	TerrainWires,
	TerrainMotion,
};

struct PipelineKey
{
	DrawPass Pass = DrawPass::Surface;
	bool IsCutout = false;
	bool IsTwoSided = false;
	bool IsMirrored = false;
	uint32_t Shader = 0; // GraphOnCard::Number.
	auto operator<=>(const PipelineKey&) const = default;
};

nvrhi::GraphicsPipelineDesc DescribePipeline(const PipelineKey& key)
{
	nvrhi::GraphicsPipelineDesc desc;
	auto& raster = desc.renderState.rasterState;
	auto& depth = desc.renderState.depthStencilState;
	raster.setFrontCounterClockwise(!key.IsMirrored);
	raster.setCullMode(key.IsTwoSided ? nvrhi::RasterCullMode::None : nvrhi::RasterCullMode::Back);
	raster.setDepthClipEnable(true);
	depth.setDepthTestEnable(true).setDepthWriteEnable(false).setDepthFunc(nvrhi::ComparisonFunc::GreaterOrEqual);
	switch (key.Pass)
	{
	case DrawPass::SunShadow:
	case DrawPass::TerrainSunShadow:
		raster.setDepthClipEnable(false); // What stands nearer to the sun is pressed onto the near side.
		[[fallthrough]];
	case DrawPass::LampShadow:
	case DrawPass::TerrainLampShadow:
		depth.setDepthWriteEnable(true).setDepthFunc(nvrhi::ComparisonFunc::LessOrEqual);
		raster.setDepthBias(1).setSlopeScaleDepthBias(1.5f);
		break;
	case DrawPass::Prepass:
	case DrawPass::TerrainPrepass:
		depth.setDepthWriteEnable(true);
		break;
	case DrawPass::Decal: // The far sides of its box, where something solid is before them.
		raster.setCullMode(nvrhi::RasterCullMode::Front).setDepthClipEnable(false);
		depth.setDepthFunc(nvrhi::ComparisonFunc::LessOrEqual);
		// Of what was there, as much is left as it does not cover: that much stands in the last number.
		for (uint32_t i = 0; i < 4; i++)
			desc.renderState.blendState.targets[i]
				.enableBlend()
				.setDestBlend(nvrhi::BlendFactor::InvSrcAlpha)
				.setSrcBlendAlpha(nvrhi::BlendFactor::Zero)
				.setDestBlendAlpha(nvrhi::BlendFactor::InvSrcAlpha);
		break;
	case DrawPass::Surface:
	case DrawPass::Terrain:
	case DrawPass::Motion:
	case DrawPass::TerrainMotion:
		depth.setDepthFunc(nvrhi::ComparisonFunc::Equal);
		break;
	case DrawPass::TransparentBack:
		raster.setCullMode(nvrhi::RasterCullMode::Front);
		break;
	case DrawPass::Transparent:
		raster.setCullMode(nvrhi::RasterCullMode::Back);
		break;
	case DrawPass::Flat: // Is seen from both sides.
	case DrawPass::Particles:
		raster.setCullMode(nvrhi::RasterCullMode::None);
		break;
	case DrawPass::Background:
	case DrawPass::Atmosphere:
		raster.setCullMode(nvrhi::RasterCullMode::None).setDepthClipEnable(false);
		break;
	case DrawPass::Wires:
	case DrawPass::TerrainWires:
		raster.setFillWireframe();
		[[fallthrough]];
	case DrawPass::FlatWires:
		raster.setCullMode(nvrhi::RasterCullMode::None);
		depth.setDepthTestEnable(false);
		break;
	case DrawPass::Mask:
	case DrawPass::TerrainMask:
	case DrawPass::FlatMask: // All of it, whatever hides it. The shaders of the masks ask for the depth.
		raster.setCullMode(nvrhi::RasterCullMode::None);
		depth.setDepthTestEnable(false);
		// The strongest of all that is drawn there.
		desc.renderState.blendState.targets[0]
			.enableBlend()
			.setDestBlend(nvrhi::BlendFactor::One)
			.setBlendOp(nvrhi::BlendOp::Max);
		break;
	}
	if (key.Pass == DrawPass::FlatWires)
		desc.setPrimType(nvrhi::PrimitiveType::LineList);
	if (key.Pass == DrawPass::Transparent || key.Pass == DrawPass::TransparentBack || key.Pass == DrawPass::Flat ||
		key.Pass == DrawPass::Particles || key.Pass == DrawPass::Wires || key.Pass == DrawPass::FlatWires ||
		key.Pass == DrawPass::TerrainWires)
		desc.renderState.blendState.targets[0]
			.enableBlend()
			.setDestBlend(nvrhi::BlendFactor::InvSrcAlpha)
			.setDestBlendAlpha(nvrhi::BlendFactor::InvSrcAlpha);
	return desc;
}

uint64_t OrderOf(const DrawItem& item)
{
	return uint64_t(item.Mode) << 62 | uint64_t(item.IsTwoSided) << 61 | uint64_t(item.IsMirrored) << 60 |
		   uint64_t(item.Shader ? item.Shader->Number & 0xfff : 0) << 48 | uint64_t(item.Mesh->Number) << 16 |
		   (item.Part & 0xffff);
}

mat4 ToTexture(const mat4& clipFromWorld) // Texture coordinates go from 0 to 1, downwards.
{
	return glm::translate(mat4(1.0f), vec3(0.5f, 0.5f, 0)) * glm::scale(mat4(1.0f), vec3(0.5f, -0.5f, 1)) *
		   clipFromWorld;
}

// What can throw a shadow into this map: also what stands before it, between it and the sun.
Frustum FrustumOfSun(const mat4& clipFromWorld)
{
	const mat4 rows = glm::transpose(clipFromWorld);
	Frustum frustum;
	for (const int axis : {0, 1})
	{
		frustum.Add(rows[3] + rows[axis]);
		frustum.Add(rows[3] - rows[axis]);
	}
	frustum.Add(rows[3] - rows[2]);
	return frustum;
}

template <class T>
uint64_t HashOf(const T& value, uint64_t seed)
{
	return HashBytes(std::as_bytes(std::span(&value, 1)), seed);
}

uint64_t HashOfSky(const SkyPicture& sky, vec3 color)
{
	const nvrhi::ITexture* picture = sky.Picture;
	return HashBytes(std::as_bytes(std::span(&picture, 1)), HashBytes(std::as_bytes(std::span(&color, 1))));
}

BindingSetItem Mip(BindingSetItem item, uint32_t mip)
{
	item.subresources = TextureSubresourceSet(mip, 1, 0, 1);
	return item;
}

} // namespace

struct SceneRenderer::Parts
{
	nvrhi::IDevice* Device = nullptr;
	KeptTextures Copies;
	RenderAssets Assets;
	SkyMaps Sky;
	AtmosphereMaps Air;
	CloudPainter Clouds;
	LightShafts Shafts;
	DaylightMaker Day;
	FlatPainter Flats;
	TerrainPainter Terrains;
	ParticlePainter Particles;
	DecalPainter Decals;
	DepthOfField Focus;
	MotionBlur Blur;
	NodePictures Nodes;
	InterfacePainter Interface;
	std::shared_ptr<RayShapes> Shapes;
	MaterialPictures Pictures; // For rays.
	BouncedLight Bounces;
	RayTracer Rays;

	nvrhi::ShaderHandle ShadowVertex, ShadowCutoutVertex, ShadowCutoutPixel, PrepassVertex, PrepassPixel,
		PrepassCutoutPixel, SurfaceVertex, SurfacePixel, SkyVertex, SkyPixel, AtmospherePixel, MaskVertex, MaskPixel,
		GraphCameraVertex, GraphShadowVertex, MeshWireVertex, SquareWireVertex, WirePixel, MotionVertex, MotionPixel;
	nvrhi::InputLayoutHandle PositionInput, CutoutInput, DepthInput, FullInput, MotionInput;
	nvrhi::BindingLayoutHandle SceneLayout, ShadowLayout, LightingLayout, MaskLayout;
	std::map<PipelineKey, nvrhi::GraphicsPipelineHandle> Pipelines;

	ComputePass MoveSkins, MoveSkinsBack, SetShapes, MakeDistances, ShrinkDistances, ComputeOcclusion, BlurOcclusion,
		BloomDown, BloomUp, BeginExposure, CountLight, ChooseExposure;
	ScreenPass Tone, SmoothEdges, Copy, Overlay, Faces, Lines;

	nvrhi::SamplerHandle Smooth, Compare;
	nvrhi::BufferHandle Frame;
	GrowingBuffer Instances{"Instances", sizeof(Shaders::Instance), true};
	GrowingBuffer Drawn{"DrawnInstances", sizeof(uint32_t)};
	GrowingBuffer Joints{"Joints", sizeof(Shaders::JointMatrix)};
	GrowingBuffer ShapesOnCard{"ShapeVertices", sizeof(Shaders::ShapeVertex)};
	nvrhi::BufferHandle MovedPositions, MovedAttributes; // The vertices of all skins that are seen.
	uint32_t MovedCapacity = 0;
	GrowingBuffer PlacesBefore{"PlacesBefore", sizeof(Shaders::JointMatrix), true}; // Of the instances: RenderMotion.
	nvrhi::BufferHandle PositionsBefore;                                            // Of the vertices of skins.
	uint32_t PositionsBeforeCapacity = 0;
	std::unordered_map<uint32_t, CachedBindings> SkinSets, SkinSetsBack, ShapeSets; // By the number of the mesh.
	GrowingBuffer Lights{"Lights", sizeof(Shaders::LightData)};
	GrowingBuffer Clusters{"Clusters", sizeof(Shaders::ClusterRange)};
	GrowingBuffer ClusterLights{"ClusterLights", sizeof(uint32_t)};
	GrowingBuffer ShadowViews{"ShadowViews", sizeof(Shaders::ShadowView)};
	GrowingBuffer OverlayFaces{"OverlayFaces", sizeof(Shaders::OverlayFace)};
	GrowingBuffer OverlayLines{"OverlayLines", sizeof(Shaders::OverlayLine)};
	nvrhi::TextureHandle SunShadows, LampShadows;
	std::vector<nvrhi::FramebufferHandle> SunTargets, LampTargets;
	CachedBindings SceneSet, ShadowSet;

	Parts(nvrhi::IDevice* device, AssetDatabase& assets)
		: Device(device),
		  Copies(assets),
		  Assets(device, assets),
		  Particles(assets),
		  Shapes(std::make_shared<RayShapes>(device)),
		  Bounces(Shapes, Pictures)
	{
		if (assets.Files())
			Assets.TakeTexturesFrom(Copies);
	}

	Result<void> Create();
	void BeginAssets(nvrhi::ICommandList* commands);
	bool HaveAssetsChanged = false; // Since the last picture of a scene, whatever else was drawn meanwhile.
	void MakeShadowMaps(
		nvrhi::TextureHandle& texture, std::vector<nvrhi::FramebufferHandle>& targets, uint32_t size, uint32_t slices);
	nvrhi::BindingSetDesc SceneResources(bool isShadow) const;
	nvrhi::IGraphicsPipeline* Pipeline(
		const PipelineKey& key, nvrhi::IFramebuffer* target, const GraphOnCard* shader = nullptr);
	void UseGraph(nvrhi::GraphicsPipelineDesc& desc, DrawPass pass, const GraphOnCard& shader) const;
	// Fills Items, Places and Skins, and what the painters draw.
	void Gather(const RenderScene& scene, const RenderOverlay& overlay, const RenderCamera& eye, vec2 size,
		bool haveChanged, bool isWireframe);
	// Which joints of the skeleton those of the mesh are; -1: it has none of that name.
	const std::vector<int>& JointsOf(const MeshOnCard& mesh, const std::shared_ptr<const Skeleton>& skeleton);
	// `motion`: also to where they were then.
	void MoveSeenSkins(nvrhi::ICommandList* commands, const RenderMotion* motion);
	void FillShape(Skin& skin);
	// Says so, once for each thing and mesh, if it has a Shape that cannot be used.
	bool IsShaped(const RenderThing& thing, const MeshOnCard& mesh);

	// Kept from picture to picture for their memory alone: asking the system for megabytes takes longer than filling
	// them.
	std::vector<DrawItem> Items, Unsorted;
	std::vector<std::pair<uint64_t, uint32_t>> Order;
	std::vector<Shaders::Instance> Places;
	std::vector<Skin> Skins;
	std::vector<Shaders::JointMatrix> JointMatrices;
	std::vector<Shaders::JointMatrix> BeforePlaces; // As Places, and empty when nobody asks for them.
	std::vector<Shaders::ShapeVertex> ShapeVertices;
	struct Binding
	{
		std::weak_ptr<const Skeleton> Joints;
		std::vector<int> Numbers;
	};
	std::map<std::pair<uint32_t, const Skeleton*>, Binding> Bindings; // By the number of the mesh.
	std::set<std::pair<Entity, uint32_t>> BadShapes;                  // The same. Of these the log has spoken.
	std::vector<uint32_t> DrawnPlaces;
	std::vector<Shaders::OverlayFace> FaceData;
	std::vector<Shaders::OverlayLine> LineData;
	std::vector<const DrawItem*> ShadowCasters, SolidItems, NearLamp;
};

Result<void> SceneRenderer::Parts::Create()
{
	struct Shader
	{
		nvrhi::ShaderHandle& Handle;
		nvrhi::ShaderType Stage;
		ShaderCode Code;
	};
	const auto vertex = nvrhi::ShaderType::Vertex, pixel = nvrhi::ShaderType::Pixel;
	for (const Shader& shader : std::initializer_list<Shader>{
			 {ShadowVertex, vertex, {"ShadowVertex", s_DepthShadowVertex}},
			 {ShadowCutoutVertex, vertex, {"ShadowCutoutVertex", s_DepthShadowCutoutVertex}},
			 {ShadowCutoutPixel, pixel, {"ShadowCutoutPixel", s_DepthShadowCutoutPixel}},
			 {PrepassVertex, vertex, {"PrepassVertex", s_DepthPrepassVertex}},
			 {PrepassPixel, pixel, {"PrepassPixel", s_DepthPrepassPixel}},
			 {PrepassCutoutPixel, pixel, {"PrepassCutoutPixel", s_DepthPrepassCutoutPixel}},
			 {SurfaceVertex, vertex, {"SurfaceVertex", s_SurfaceSurfaceVertex}},
			 {SurfacePixel, pixel, {"SurfacePixel", s_SurfaceSurfacePixel}},
			 {SkyVertex, vertex, {"SkyVertex", s_SurfaceSkyVertex}},
			 {SkyPixel, pixel, {"SkyPixel", s_SurfaceSkyPixel}},
			 {AtmospherePixel, pixel, {"AtmospherePixel", s_AtmosphereSkyAtmospherePixel}},
			 {MaskVertex, vertex, {"MaskVertex", s_OverlayMaskVertex}},
			 {MaskPixel, pixel, {"MaskPixel", s_OverlayMaskPixel}},
			 {GraphCameraVertex, vertex, {"CameraVertex", s_GraphVertexCameraVertex}},
			 {GraphShadowVertex, vertex, {"ShadowVertex", s_GraphVertexShadowVertex}},
			 {MeshWireVertex, vertex, {"MeshVertex", s_WireframeMeshVertex}},
			 {SquareWireVertex, vertex, {"SquareVertex", s_WireframeSquareVertex}},
			 {WirePixel, pixel, {"WirePixel", s_WireframeWirePixel}},
			 {MotionVertex, vertex, {"MotionVertex", s_MotionMotionVertex}},
			 {MotionPixel, pixel, {"MotionPixel", s_MotionMotionPixel}},
		 })
	{
		shader.Handle = MakeShader(Device, shader.Stage, shader.Code);
		if (!shader.Handle)
			return Error{std::string("the graphics card did not accept the shader ") + shader.Code.Entry};
	}
	const ShaderCode screen{"ScreenMain", s_FinishScreenMain};
	for (const Result<void>& created : {
			 Sky.Create(Device),
			 Air.Create(Device),
			 Clouds.Create(Device),
			 Shafts.Create(Device),
			 Flats.Create(Device),
			 Terrains.Create(Device),
			 Particles.Create(Device),
			 Decals.Create(Device),
			 Focus.Create(Device),
			 Blur.Create(Device),
			 Nodes.Create(Device),
			 Interface.Create(Device),
			 Pictures.Create(Device),
			 Bounces.Create(Device, Assets.TextureLayout()),
			 Rays.Create(Device, Assets.TextureLayout()),
			 MoveSkins.Create(Device, {"SkinMain", s_SkinSkinMain}),
			 MoveSkinsBack.Create(Device, {"PlaceMain", s_SkinPlaceMain}),
			 SetShapes.Create(Device, {"ShapeMain", s_SkinShapeMain}),
			 MakeDistances.Create(Device, {"DistanceMain", s_OcclusionDistanceMain}),
			 ShrinkDistances.Create(Device, {"ShrinkMain", s_OcclusionShrinkMain}),
			 ComputeOcclusion.Create(Device, {"OcclusionMain", s_OcclusionOcclusionMain}),
			 BlurOcclusion.Create(Device, {"BlurMain", s_OcclusionBlurMain}),
			 BloomDown.Create(Device, {"DownMain", s_BloomDownMain}),
			 BloomUp.Create(Device, {"UpMain", s_BloomUpMain}),
			 BeginExposure.Create(Device, {"BeginMain", s_ExposureBeginMain}),
			 CountLight.Create(Device, {"CountMain", s_ExposureCountMain}),
			 ChooseExposure.Create(Device, {"ChooseMain", s_ExposureChooseMain}),
			 Tone.Create(Device, screen, {"TonePixel", s_FinishTonePixel}),
			 SmoothEdges.Create(Device, screen, {"EdgePixel", s_FinishEdgePixel}),
			 Copy.Create(Device, screen, {"CopyPixel", s_FinishCopyPixel}),
			 Overlay.Create(Device, screen, {"OverlayPixel", s_OverlayOverlayPixel}, ScreenMix::Covered),
			 Faces.Create(
				 Device, {"FaceVertex", s_OverlayFaceVertex}, {"FacePixel", s_OverlayFacePixel}, ScreenMix::Covered),
			 Lines.Create(
				 Device, {"LineVertex", s_OverlayLineVertex}, {"LinePixel", s_OverlayLinePixel}, ScreenMix::Covered),
		 })
		if (!created)
			return created;

	const auto attribute = [](const char* name, Format format, uint32_t buffer, uint32_t offset)
	{
		return nvrhi::VertexAttributeDesc()
			.setName(name)
			.setFormat(format)
			.setBufferIndex(buffer)
			.setOffset(offset)
			.setElementStride(buffer == 0 ? sizeof(vec3) : s_VertexAttributesSize);
	};
	// In this order, so that each kind of pass takes the first few.
	const nvrhi::VertexAttributeDesc attributes[] = {
		attribute("POSITION", Format::RGB32_FLOAT, 0, 0),
		attribute("TEXCOORD0", Format::RG32_FLOAT, 1, 16),
		attribute("COLOR", Format::RGBA8_UNORM, 1, 32),
		attribute("NORMAL", Format::RGBA16_SNORM, 1, 0),
		attribute("TANGENT", Format::RGBA16_SNORM, 1, 8),
		attribute("TEXCOORD1", Format::RG32_FLOAT, 1, 24),
	};
	PositionInput = Device->createInputLayout(attributes, 1);
	CutoutInput = Device->createInputLayout(attributes, 3);
	DepthInput = Device->createInputLayout(attributes, 4);
	FullInput = Device->createInputLayout(attributes, static_cast<uint32_t>(std::size(attributes)));
	const nvrhi::VertexAttributeDesc places[] = {attribute("POSITION", Format::RGB32_FLOAT, 0, 0),
		attribute("BEFORE", Format::RGB32_FLOAT, 1, 0).setElementStride(sizeof(vec3))};
	MotionInput = Device->createInputLayout(places, 2);

	const auto layout = [&](std::initializer_list<nvrhi::BindingLayoutItem> items)
	{
		nvrhi::BindingLayoutDesc desc;
		desc.setVisibility(nvrhi::ShaderType::AllGraphics);
		for (const nvrhi::BindingLayoutItem& item : items)
			desc.addItem(item);
		return Device->createBindingLayout(desc);
	};
	using Item = nvrhi::BindingLayoutItem;
	SceneLayout = layout({Item::VolatileConstantBuffer(0), Item::StructuredBuffer_SRV(0), Item::StructuredBuffer_SRV(1),
		Item::StructuredBuffer_SRV(2), Item::StructuredBuffer_SRV(24),
		Item::Sampler(0).setSize(Shaders::SamplerCount)});
	ShadowLayout = layout({Item::PushConstants(0, sizeof(Shaders::ShadowPush)), Item::StructuredBuffer_SRV(0),
		Item::StructuredBuffer_SRV(1), Item::StructuredBuffer_SRV(2), Item::StructuredBuffer_SRV(24),
		Item::Sampler(0).setSize(Shaders::SamplerCount)});
	LightingLayout =
		layout({Item::StructuredBuffer_SRV(3), Item::StructuredBuffer_SRV(4), Item::StructuredBuffer_SRV(5),
			Item::StructuredBuffer_SRV(6), Item::Texture_SRV(7), Item::Texture_SRV(8), Item::Texture_SRV(9),
			Item::Texture_SRV(10), Item::Texture_SRV(11), Item::Texture_SRV(12), Item::StructuredBuffer_SRV(13),
			Item::Texture_SRV(14), Item::Texture_SRV(15), Item::Texture_SRV(16), Item::StructuredBuffer_SRV(17),
			Item::StructuredBuffer_SRV(18), Item::Texture_SRV(19), Item::Texture_SRV(34), Item::Texture_SRV(35),
			Item::Texture_SRV(36), Item::Texture_SRV(37), Item::Texture_SRV(38), Item::Texture_SRV(39),
			Item::Texture_SRV(40), Item::ConstantBuffer(3), Item::Texture_SRV(42), Item::StructuredBuffer_SRV(43),
			Item::StructuredBuffer_SRV(44), Item::Texture_SRV(45), Item::Texture_SRV(46), Item::Texture_SRV(47),
			Item::Texture_UAV(0), Item::Texture_UAV(1), Item::Sampler(18), Item::Sampler(19), Item::Sampler(20)});
	MaskLayout = layout({Item::Texture_SRV(20)});
	if (!SceneLayout || !ShadowLayout || !LightingLayout || !MaskLayout)
		return Error{"the renderer's resources could not be created"};

	Smooth = Device->createSampler(nvrhi::SamplerDesc().setAllAddressModes(nvrhi::SamplerAddressMode::Clamp));
	Compare = Device->createSampler(nvrhi::SamplerDesc()
			.setAllAddressModes(nvrhi::SamplerAddressMode::Clamp)
			.setReductionType(nvrhi::SamplerReductionType::Comparison));
	Frame = Device->createBuffer(
		nvrhi::utils::CreateVolatileConstantBufferDesc(sizeof(Shaders::FrameConstants), "Frame", 16));
	MakeShadowMaps(SunShadows, SunTargets, s_SunShadowSize, s_CascadeCount);
	MakeShadowMaps(LampShadows, LampTargets, s_LampShadowSize, 1);
	return {};
}

void SceneRenderer::Parts::MakeShadowMaps(
	nvrhi::TextureHandle& texture, std::vector<nvrhi::FramebufferHandle>& targets, uint32_t size, uint32_t slices)
{
	texture = Device->createTexture(nvrhi::TextureDesc()
			.setDebugName("ShadowMaps")
			.setDimension(nvrhi::TextureDimension::Texture2DArray)
			.setWidth(size)
			.setHeight(size)
			.setArraySize(slices)
			.setFormat(Format::D32)
			.setIsRenderTarget(true)
			.enableAutomaticStateTracking(ResourceStates::ShaderResource));
	targets.clear();
	for (uint32_t slice = 0; slice < slices; slice++)
		targets.push_back(Device->createFramebuffer(
			nvrhi::FramebufferDesc().setDepthAttachment(texture, TextureSubresourceSet(0, 1, slice, 1))));
}

nvrhi::BindingSetDesc SceneRenderer::Parts::SceneResources(bool isShadow) const
{
	nvrhi::BindingSetDesc desc;
	desc.addItem(isShadow ? BindingSetItem::PushConstants(0, sizeof(Shaders::ShadowPush))
						  : BindingSetItem::ConstantBuffer(0, Frame));
	desc.addItem(BindingSetItem::StructuredBuffer_SRV(0, Instances.Get()));
	desc.addItem(BindingSetItem::StructuredBuffer_SRV(1, Drawn.Get()));
	desc.addItem(BindingSetItem::StructuredBuffer_SRV(2, Assets.Materials()));
	desc.addItem(BindingSetItem::StructuredBuffer_SRV(24, Assets.Shaders().Values()));
	for (uint32_t i = 0; i < Shaders::SamplerCount; i++)
		desc.addItem(BindingSetItem::Sampler(0, Assets.Samplers()[i]).setArrayElement(i));
	return desc;
}

// In place of the engine's own shaders. What they are given stays the same.
void SceneRenderer::Parts::UseGraph(nvrhi::GraphicsPipelineDesc& desc, DrawPass pass, const GraphOnCard& shader) const
{
	if (pass == DrawPass::Decal)
	{
		desc.setPixelShader(shader.Stages[static_cast<size_t>(ShaderStage::Decal)]);
		return;
	}
	const bool isShadow = pass == DrawPass::SunShadow || pass == DrawPass::LampShadow;
	const ShaderStage stage = isShadow                    ? ShaderStage::Shadow
							  : pass == DrawPass::Prepass ? ShaderStage::Prepass
							  : pass == DrawPass::Mask    ? ShaderStage::Mask
														  : ShaderStage::Surface;
	desc.setVertexShader(isShadow ? GraphShadowVertex : GraphCameraVertex).setInputLayout(FullInput);
	desc.setPixelShader(shader.Stages[static_cast<size_t>(stage)]);
}

nvrhi::IGraphicsPipeline* SceneRenderer::Parts::Pipeline(
	const PipelineKey& key, nvrhi::IFramebuffer* target, const GraphOnCard* shader)
{
	nvrhi::GraphicsPipelineHandle& pipeline = Pipelines[key];
	if (pipeline)
		return pipeline;
	nvrhi::GraphicsPipelineDesc desc = DescribePipeline(key);
	switch (key.Pass)
	{
	case DrawPass::SunShadow:
	case DrawPass::LampShadow:
		desc.setVertexShader(key.IsCutout ? ShadowCutoutVertex : ShadowVertex);
		desc.setInputLayout(key.IsCutout ? CutoutInput : PositionInput);
		if (key.IsCutout)
			desc.setPixelShader(ShadowCutoutPixel);
		desc.addBindingLayout(ShadowLayout).addBindingLayout(Assets.TextureLayout());
		break;
	case DrawPass::Prepass:
		desc.setVertexShader(PrepassVertex).setInputLayout(DepthInput);
		desc.setPixelShader(key.IsCutout ? PrepassCutoutPixel : PrepassPixel);
		desc.addBindingLayout(SceneLayout).addBindingLayout(Assets.TextureLayout());
		break;
	case DrawPass::Decal:
		desc.setVertexShader(Decals.VertexShader()).setPixelShader(Decals.PixelShader());
		desc.addBindingLayout(SceneLayout).addBindingLayout(Assets.TextureLayout()).addBindingLayout(Decals.Layout());
		break;
	case DrawPass::Mask:
		desc.setVertexShader(MaskVertex).setPixelShader(MaskPixel).setInputLayout(CutoutInput);
		desc.addBindingLayout(SceneLayout).addBindingLayout(Assets.TextureLayout()).addBindingLayout(MaskLayout);
		break;
	case DrawPass::Flat:
		desc.setVertexShader(Flats.VertexShader()).setPixelShader(Flats.PixelShader());
		desc.addBindingLayout(SceneLayout).addBindingLayout(Assets.TextureLayout()).addBindingLayout(LightingLayout);
		desc.addBindingLayout(Flats.Layout());
		break;
	case DrawPass::Particles:
		desc.setVertexShader(Particles.VertexShader()).setPixelShader(Particles.PixelShader());
		desc.addBindingLayout(SceneLayout).addBindingLayout(Assets.TextureLayout()).addBindingLayout(LightingLayout);
		desc.addBindingLayout(Particles.Layout());
		break;
	case DrawPass::FlatMask:
		desc.setVertexShader(Flats.VertexShader()).setPixelShader(Flats.MaskShader());
		desc.addBindingLayout(SceneLayout).addBindingLayout(Assets.TextureLayout()).addBindingLayout(MaskLayout);
		desc.addBindingLayout(Flats.Layout());
		break;
	case DrawPass::Wires:
		desc.setVertexShader(MeshWireVertex).setPixelShader(WirePixel).setInputLayout(PositionInput);
		desc.addBindingLayout(SceneLayout).addBindingLayout(Assets.TextureLayout());
		break;
	case DrawPass::FlatWires:
		desc.setVertexShader(SquareWireVertex).setPixelShader(WirePixel);
		desc.addBindingLayout(SceneLayout).addBindingLayout(Assets.TextureLayout()).addBindingLayout(Flats.Layout());
		break;
	case DrawPass::TerrainSunShadow:
	case DrawPass::TerrainLampShadow:
		desc.setVertexShader(Terrains.ShadowVertex);
		desc.addBindingLayout(ShadowLayout).addBindingLayout(Assets.TextureLayout());
		desc.addBindingLayout(Terrains.Layout());
		break;
	case DrawPass::TerrainPrepass:
		desc.setVertexShader(Terrains.PrepassVertex).setPixelShader(Terrains.PrepassPixel);
		desc.addBindingLayout(SceneLayout).addBindingLayout(Assets.TextureLayout());
		desc.addBindingLayout(Terrains.Layout());
		break;
	case DrawPass::Terrain:
		desc.setVertexShader(Terrains.SurfaceVertex).setPixelShader(Terrains.SurfacePixel);
		desc.addBindingLayout(SceneLayout).addBindingLayout(Assets.TextureLayout()).addBindingLayout(LightingLayout);
		desc.addBindingLayout(Terrains.Layout());
		break;
	case DrawPass::TerrainMask:
		desc.setVertexShader(Terrains.SurfaceVertex).setPixelShader(Terrains.MaskPixel);
		desc.addBindingLayout(SceneLayout).addBindingLayout(Assets.TextureLayout()).addBindingLayout(MaskLayout);
		desc.addBindingLayout(Terrains.Layout());
		break;
	case DrawPass::Motion:
		desc.setVertexShader(MotionVertex).setPixelShader(MotionPixel).setInputLayout(MotionInput);
		desc.addBindingLayout(SceneLayout).addBindingLayout(Assets.TextureLayout()).addBindingLayout(Blur.Layout());
		break;
	case DrawPass::TerrainMotion:
		desc.setVertexShader(Terrains.MotionVertex).setPixelShader(Terrains.MotionPixel);
		desc.addBindingLayout(SceneLayout).addBindingLayout(Assets.TextureLayout()).addBindingLayout(Blur.Layout());
		desc.addBindingLayout(Terrains.Layout());
		break;
	case DrawPass::TerrainWires:
		desc.setVertexShader(Terrains.WireVertex).setPixelShader(WirePixel);
		desc.addBindingLayout(SceneLayout).addBindingLayout(Assets.TextureLayout());
		desc.addBindingLayout(Terrains.Layout());
		break;
	case DrawPass::Atmosphere:
		desc.setVertexShader(SkyVertex).setPixelShader(AtmospherePixel);
		desc.addBindingLayout(SceneLayout).addBindingLayout(Air.SkyLayout());
		break;
	default:
		if (key.Pass == DrawPass::Background)
			desc.setVertexShader(SkyVertex).setPixelShader(SkyPixel);
		else
			desc.setVertexShader(SurfaceVertex).setPixelShader(SurfacePixel).setInputLayout(FullInput);
		desc.addBindingLayout(SceneLayout).addBindingLayout(Assets.TextureLayout()).addBindingLayout(LightingLayout);
		break;
	}
	if (shader)
		UseGraph(desc, key.Pass, *shader);
	return pipeline = Device->createGraphicsPipeline(desc, target->getFramebufferInfo());
}

void SceneRenderer::Parts::Gather(const RenderScene& scene, const RenderOverlay& overlay, const RenderCamera& eye,
	vec2 size, bool haveChanged, bool isWireframe)
{
	const float aspect = size.x / size.y;
	std::unordered_map<Entity, uint8_t> outlined;
	for (const Entity entity : overlay.Outlined)
		outlined[entity] = 1;
	for (const Entity entity : overlay.MainOutlined)
		outlined[entity] = 2;
	Items.clear();
	Unsorted.clear();
	Order.clear();
	Places.clear();
	BeforePlaces.clear();
	Skins.clear();
	const RenderMotion* const motion = MotionOf(scene);
	for (size_t number = 0; number < scene.Things.size(); number++)
	{
		const RenderThing& thing = scene.Things[number];
		const MeshOnCard& mesh =
			thing.Edited ? Assets.GetMesh(thing.Edited->Content) : Assets.GetMesh(thing.Renderer->Mesh);
		const bool isShaped = thing.Shape && IsShaped(thing, mesh), hasJoints = mesh.Weights && thing.Character >= 0;
		const bool isSkin = isShaped || hasJoints;
		const RenderCharacter* character =
			hasJoints && !isShaped ? &scene.Characters[static_cast<size_t>(thing.Character)] : nullptr;
		// Where its own entity is does not matter for a mesh that follows joints: they say where it is in the model.
		const mat4& world = character ? character->WorldFromModel : thing.WorldFromLocal;
		const mat4 rows = glm::transpose(world);
		const float turned = glm::determinant(mat3(world));
		if (!std::isfinite(turned)) // Nothing sensible can be drawn, and one such number would reach every pixel.
			continue;
		Bounds moved;
		if (isSkin)
		{
			moved = Transformed(
				character ? BoxOf(mesh.SkinJoints, JointsOf(mesh, character->Joints), character->Places, mesh.Box)
						  : thing.ShapeBox,
				world);
			Skins.push_back({&mesh, character, isShaped ? thing.Shape : nullptr, &world, number,
				character ? static_cast<size_t>(thing.Character) : 0, moved});
		}
		float scale = 1; // In a view of lines: how much larger it is in the world than as a mesh.
		if (isWireframe)
			scale = isSkin
						? glm::length(moved.HalfSize()) / std::max(glm::length(mesh.Box.HalfSize()), 1e-9f)
						: (glm::length(vec3(world[0])) + glm::length(vec3(world[1])) + glm::length(vec3(world[2]))) / 3;
		const auto outline = outlined.find(thing.Source);
		for (uint32_t part = 0; part < mesh.Parts.size(); part++)
		{
			if (mesh.Parts[part].IndexCount == 0)
				continue;
			AssetId id = mesh.Parts[part].Material;
			if (part < thing.Renderer->Materials.size() && thing.Renderer->Materials[part])
				id = thing.Renderer->Materials[part];
			const MaterialOnCard material = Assets.GetMaterial(id);
			DrawItem item;
			item.Mesh = &mesh;
			item.Part = part;
			item.Instance = static_cast<uint32_t>(Places.size());
			item.Shader = material.Shader;
			item.Mode = material.Mode;
			item.IsTwoSided = material.IsTwoSided;
			item.IsMirrored = turned < 0;
			item.Rank = thing.Order;
			item.Outline = outline == outlined.end() ? uint8_t(0) : outline->second;
			item.CastsShadows = thing.Renderer->CastsShadows && material.Mode != MaterialMode::Transparent;
			item.Order = OrderOf(item);
			item.Skin = isSkin ? static_cast<int>(Skins.size()) - 1 : -1;
			item.Box = isSkin ? moved : Transformed(mesh.Parts[part].Box, world);
			if (motion)
			{
				const mat4& before =
					character ? motion->Characters[static_cast<size_t>(thing.Character)] : motion->Things[number];
				item.IsMoving = character || motion->Shapes.contains(number) || before != world;
				const mat4 was = glm::transpose(before);
				BeforePlaces.push_back({was[0], was[1], was[2]});
			}
			Order.push_back({item.Order, item.Instance});
			Unsorted.push_back(item);
			Places.push_back({rows[0], rows[1], rows[2], material.Index,
				item.Outline | (thing.Renderer->ReceivesDecals ? 0 : Shaders::InstanceTakesNoDecals),
				item.Shader ? item.Shader->FirstValue : 0,
				isWireframe ? std::bit_cast<uint32_t>(mesh.EdgeGaps[part] * scale) : 0});
		}
	}
	// Those that are left out catch up when they are shown again, as any do that were not seen for a while.
	Particles.Gather(isWireframe ? std::span<const RenderParticles>() : std::span(scene.Particles), Assets, eye, aspect,
		haveChanged);
	for (const ParticlePainter::Body& body : Particles.Bodies())
	{
		DrawItem item;
		item.Mesh = body.Mesh;
		item.Part = body.Part;
		item.Shader = body.Material.Shader;
		item.Mode = body.Material.Mode;
		item.IsTwoSided = body.Material.IsTwoSided;
		item.Rank = body.Order;
		item.CastsShadows = body.CastsShadows;
		item.IsMoving = motion != nullptr;
		item.Order = OrderOf(item);
		item.Box = body.Box;
		item.Particles = body.Count;
		item.FirstDrawn = body.First;
		Order.push_back({item.Order, static_cast<uint32_t>(Unsorted.size())});
		Unsorted.push_back(item);
	}
	std::ranges::sort(Order); // Not the items themselves, which are large.
	for (const auto& [_, index] : Order)
		Items.push_back(Unsorted[index]);
	Flats.Gather(scene, outlined, Assets, eye, aspect);
	Terrains.Gather(scene, outlined, Assets, eye, size.y);
	Decals.Gather(scene, Assets, Places);
	if (motion)
		BeforePlaces.resize(Places.size()); // Decals need none, but bodies among the particles come after them.
}

const std::vector<int>& SceneRenderer::Parts::JointsOf(
	const MeshOnCard& mesh, const std::shared_ptr<const Skeleton>& skeleton)
{
	Binding& binding = Bindings[{mesh.Number, skeleton.get()}];
	if (binding.Joints.lock() == skeleton) // Another one may have come to lie where an old one was.
		return binding.Numbers;
	binding = {skeleton, BindSkin(mesh.SkinJoints, *skeleton)};
	for (size_t i = 0; i < binding.Numbers.size() && !Assets.IsQuiet; i++)
		if (binding.Numbers[i] < 0)
		{
			Log::Warning("Render",
				"A mesh is bound to the joint '{}', which does not exist in the skeleton of its Animator",
				mesh.SkinJoints[i].Name);
			break;
		}
	return binding.Numbers;
}

bool SceneRenderer::Parts::IsShaped(const RenderThing& thing, const MeshOnCard& mesh)
{
	if (HasShape(thing, mesh.VertexCount))
		return true;
	if (mesh.VertexCount == 0 || Assets.IsQuiet || !BadShapes.emplace(thing.Source, mesh.Number).second)
		return false;
	const AssetEntry* entry = thing.Edited ? nullptr : Assets.Source().Find(thing.Renderer->Mesh);
	if (!thing.Edited && !Assets.Source().Load<Mesh>(thing.Renderer->Mesh))
		return false; // What is drawn only stands in for it, and that has been said.
	const std::string name = entry ? std::format("The mesh '{}'", entry->Name) : "An edited mesh";
	const MeshShape& shape = *thing.Shape;
	if (thing.ShapeBox.IsEmpty())
		Log::Warning("Render",
			"{} is drawn without its Shape: some of its Positions are not finite numbers or are too large", name);
	else
		Log::Warning("Render",
			"{} is drawn without its Shape: the mesh has {} vertices, but the Shape has {} Positions, {} Normals and "
			"{} Tangents",
			name, mesh.VertexCount, shape.Positions.size(), shape.Normals.size(), shape.Tangents.size());
	return false;
}

void SceneRenderer::Parts::FillShape(Skin& skin)
{
	const MeshShape& shape = *skin.Shape;
	const size_t first = ShapeVertices.size(), count = shape.Positions.size();
	ShapeVertices.resize(first + count); // All 0.
	const std::span<Shaders::ShapeVertex> out = std::span(ShapeVertices).subspan(first);
	for (size_t i = 0; i < count; i++)
		out[i].Position = shape.Positions[i];
	for (size_t i = 0; i < shape.Normals.size(); i++)
		out[i].Normal = vec4(shape.Normals[i], 0);
	for (size_t i = 0; i < shape.Tangents.size(); i++)
		out[i].Tangent = shape.Tangents[i];
	skin.Form = HashBytes(std::as_bytes(out));
}

void SceneRenderer::Parts::MoveSeenSkins(nvrhi::ICommandList* commands, const RenderMotion* motion)
{
	// Mesh by mesh, so that all characters with the same one are moved at once.
	std::vector<Skin*> seen, shaped;
	uint32_t vertices = 0;
	for (Skin& skin : Skins)
		if (skin.IsSeen)
			(skin.Shape ? shaped : seen).push_back(&skin);
	std::ranges::stable_sort(seen, {}, [](const Skin* skin) { return skin->Mesh->Number; });
	JointMatrices.clear();
	for (Skin* skin : seen)
	{
		skin->FirstVertex = vertices;
		vertices += skin->Mesh->VertexCount;
		const std::vector<int>& joints = JointsOf(*skin->Mesh, skin->Character->Joints);
		for (size_t i = 0; i < joints.size(); i++)
		{
			const mat4 rows = glm::transpose(PlaceOf(skin->Mesh->SkinJoints[i], joints[i], skin->Character->Places));
			JointMatrices.push_back({rows[0], rows[1], rows[2]});
		}
		skin->Form = HashBytes(std::as_bytes(std::span(JointMatrices).last(joints.size())));
	}
	ShapeVertices.clear();
	for (Skin* skin : shaped)
	{
		skin->FirstVertex = vertices;
		vertices += skin->Mesh->VertexCount;
		FillShape(*skin);
	}
	if (vertices == 0)
		return;
	const auto jointCount = static_cast<uint32_t>(JointMatrices.size());
	for (size_t i = 0; motion && i < seen.size(); i++)
	{
		const std::vector<int>& joints = JointsOf(*seen[i]->Mesh, seen[i]->Character->Joints);
		const std::vector<mat4>& places = motion->Poses[seen[i]->Number];
		for (size_t joint = 0; joint < joints.size(); joint++)
		{
			const mat4 rows = glm::transpose(PlaceOf(seen[i]->Mesh->SkinJoints[joint], joints[joint], places));
			JointMatrices.push_back({rows[0], rows[1], rows[2]});
		}
	}
	if (motion && vertices > PositionsBeforeCapacity)
	{
		PositionsBeforeCapacity = std::max(vertices, PositionsBeforeCapacity * 2);
		PositionsBefore = Device->createBuffer(nvrhi::BufferDesc()
				.setDebugName("PositionsBefore")
				.setByteSize(uint64_t(PositionsBeforeCapacity) * sizeof(vec3))
				.setIsVertexBuffer(true)
				.setCanHaveRawViews(true)
				.setCanHaveUAVs(true)
				.enableAutomaticStateTracking(ResourceStates::VertexBuffer));
	}
	if (vertices > MovedCapacity)
	{
		MovedCapacity = std::max(vertices, MovedCapacity * 2);
		const auto make = [&](const char* name, uint32_t size)
		{
			return Device->createBuffer(nvrhi::BufferDesc()
					.setDebugName(name)
					.setByteSize(uint64_t(MovedCapacity) * size)
					.setIsVertexBuffer(true)
					.setCanHaveRawViews(true)
					.setCanHaveUAVs(true)
					.setIsAccelStructBuildInput(Rays.IsPossible())
					.enableAutomaticStateTracking(ResourceStates::VertexBuffer));
		};
		MovedPositions = make("MovedPositions", sizeof(vec3));
		MovedAttributes = make("MovedAttributes", s_VertexAttributesSize);
	}
	if (!seen.empty())
		Joints.Write(Device, commands, JointMatrices.data(), JointMatrices.size());
	if (!shaped.empty())
		ShapesOnCard.Write(Device, commands, ShapeVertices.data(), ShapeVertices.size());
	// None writes where another does, so they need not wait for each other.
	commands->setEnableUavBarriersForBuffer(MovedPositions, false);
	commands->setEnableUavBarriersForBuffer(MovedAttributes, false);
	uint32_t firstJoint = 0;
	for (size_t i = 0; i < seen.size();)
	{
		const MeshOnCard& mesh = *seen[i]->Mesh;
		size_t end = i;
		while (end < seen.size() && seen[end]->Mesh == &mesh)
			end++;
		const auto count = static_cast<uint32_t>(end - i), joints = static_cast<uint32_t>(mesh.SkinJoints.size());
		const Shaders::SkinPush push{mesh.VertexCount, joints, firstJoint, seen[i]->FirstVertex};
		MoveSkins.Run(commands,
			SkinSets[mesh.Number].Get(MoveSkins, nvrhi::BindingSetDesc()
													 .addItem(BindingSetItem::PushConstants(0, sizeof(push)))
													 .addItem(BindingSetItem::RawBuffer_SRV(0, mesh.Positions))
													 .addItem(BindingSetItem::RawBuffer_SRV(1, mesh.Attributes))
													 .addItem(BindingSetItem::RawBuffer_SRV(2, mesh.Weights))
													 .addItem(BindingSetItem::StructuredBuffer_SRV(3, Joints.Get()))
													 .addItem(BindingSetItem::RawBuffer_UAV(0, MovedPositions))
													 .addItem(BindingSetItem::RawBuffer_UAV(1, MovedAttributes))),
			push, (mesh.VertexCount + 63) / 64, count);
		if (motion)
		{
			const Shaders::SkinPush back{mesh.VertexCount, joints, jointCount + firstJoint, seen[i]->FirstVertex};
			MoveSkinsBack.Run(commands,
				SkinSetsBack[mesh.Number].Get(
					MoveSkinsBack, nvrhi::BindingSetDesc()
									   .addItem(BindingSetItem::PushConstants(0, sizeof(back)))
									   .addItem(BindingSetItem::RawBuffer_SRV(0, mesh.Positions))
									   .addItem(BindingSetItem::RawBuffer_SRV(2, mesh.Weights))
									   .addItem(BindingSetItem::StructuredBuffer_SRV(3, Joints.Get()))
									   .addItem(BindingSetItem::RawBuffer_UAV(0, PositionsBefore))),
				back, (mesh.VertexCount + 63) / 64, count);
		}
		firstJoint += joints * count;
		i = end;
	}
	uint32_t firstShape = 0;
	for (const Skin* skin : shaped)
	{
		const MeshOnCard& mesh = *skin->Mesh;
		if (motion)
		{
			const auto found = motion->Shapes.find(skin->Thing);
			const std::vector<vec3>& now = skin->Shape->Positions;
			const std::vector<vec3>& before =
				found != motion->Shapes.end() && found->second.size() == now.size() ? found->second : now;
			commands->writeBuffer(PositionsBefore, before.data(), before.size() * sizeof(vec3),
				uint64_t(skin->FirstVertex) * sizeof(vec3));
		}
		const Shaders::SkinPush push{mesh.VertexCount, 0, firstShape, skin->FirstVertex};
		SetShapes.Run(commands,
			ShapeSets[mesh.Number].Get(
				SetShapes, nvrhi::BindingSetDesc()
							   .addItem(BindingSetItem::PushConstants(0, sizeof(push)))
							   .addItem(BindingSetItem::RawBuffer_SRV(1, mesh.Attributes))
							   .addItem(BindingSetItem::StructuredBuffer_SRV(4, ShapesOnCard.Get()))
							   .addItem(BindingSetItem::RawBuffer_UAV(0, MovedPositions))
							   .addItem(BindingSetItem::RawBuffer_UAV(1, MovedAttributes))),
			push, (mesh.VertexCount + 63) / 64, 1);
		firstShape += mesh.VertexCount;
	}
	commands->setEnableUavBarriersForBuffer(MovedPositions, true);
	commands->setEnableUavBarriersForBuffer(MovedAttributes, true);
}

// ---------------------------------------------------------------------------------------------------------------------

SceneRenderer::SceneRenderer(GraphicsDevice& device, AssetDatabase& assets)
	: m_Device(device),
	  m_Assets(assets),
	  m_Animations(assets),
	  m_Parts(std::make_unique<Parts>(device.Nvrhi(), assets))
{
}

SceneRenderer::~SceneRenderer()
{
	m_Device.Nvrhi()->waitForIdle();
}

Result<std::unique_ptr<SceneRenderer>> SceneRenderer::Create(GraphicsDevice& device, AssetDatabase& assets)
{
	std::unique_ptr<SceneRenderer> renderer(new SceneRenderer(device, assets));
	if (const Result<void> created = renderer->m_Parts->Create(); !created)
		return created.GetError();
	return renderer;
}

void SceneRenderer::TakeShadersFrom(CompiledShaders& compiled)
{
	m_Parts->Assets.Shaders().TakeFrom(compiled);
}

void SceneRenderer::TakeTexturesFrom(CompressedTextures& copies)
{
	m_Parts->Assets.TakeTexturesFrom(copies);
}

uint64_t SceneRenderer::TextureBytes() const
{
	return m_Parts->Assets.TextureBytes();
}

void SceneRenderer::TakeAssetsFrom(AssetView& source)
{
	m_Parts->Assets.TakeFrom(source);
}

AssetView& SceneRenderer::AssetSource()
{
	return m_Parts->Assets.Source();
}

void SceneRenderer::LeaveRemarksToOthers()
{
	m_Parts->Assets.IsQuiet = true;
}

void SceneRenderer::ForgetGrounds()
{
	m_Parts->Terrains.Forget();
}

void SceneRenderer::Parts::BeginAssets(nvrhi::ICommandList* commands)
{
	if (!Assets.Begin(commands))
		return;
	HaveAssetsChanged = true;
	const std::vector<uint32_t> dropped = Assets.Shaders().TakeDropped();
	std::erase_if(Pipelines,
		[&](const auto& pipeline) { return std::ranges::find(dropped, pipeline.first.Shader) != dropped.end(); });
	SkinSets.clear();
	SkinSetsBack.clear();
	ShapeSets.clear();
	Bindings.clear();
}

void SceneRenderer::DrawNodes(nvrhi::ICommandList* commands, nvrhi::IFramebuffer* target,
	std::span<const NodePicture> pictures, AssetId material, double clock)
{
	m_Parts->BeginAssets(commands);
	m_Parts->Nodes.Draw(commands, target, pictures, material, static_cast<float>(clock), m_Parts->Assets);
}

void SceneRenderer::DrawInterfaces(
	nvrhi::ICommandList* commands, nvrhi::IFramebuffer* target, std::span<const InterfaceLayout> layouts)
{
	m_Parts->BeginAssets(commands);
	m_Parts->Interface.Gather(layouts, m_Parts->Assets);
	m_Parts->Assets.End();
	m_Parts->Interface.Draw(commands, target, m_Parts->Assets, true);
}

bool SceneRenderer::CanTraceRays() const
{
	return m_Parts->Bounces.CanTraceRays();
}

std::shared_ptr<ViewBuffers> SceneRenderer::MakeBuffers() const
{
	return std::make_shared<ViewBuffers>();
}

void SceneRenderer::Render(nvrhi::ICommandList* commands, nvrhi::IFramebuffer* target, const RenderScene& scene,
	const RenderView& view, ViewBuffers& buffers)
{
	Parts& parts = *m_Parts;
	nvrhi::IDevice* device = parts.Device;
	const nvrhi::FramebufferInfoEx& info = target->getFramebufferInfo();
	const uvec2 size(info.width, info.height);
	const bool isPicture = view.Show == RenderShow::Picture, isWireframe = view.Show == RenderShow::Wireframe;
	const RenderCamera eye = AlignToPixels(view.Eye, size);
	// What is baked is the same for whoever comes near it.
	const RenderLook look = LookFrom(scene, view.Bake ? std::nullopt : std::optional(eye.Position));
	const PostProcessing& effects = look.Effects;
	const float aspect = static_cast<float>(size.x) / static_cast<float>(size.y);
	m_Statistics = {};
	if (!buffers.Resize(device, size, view.Show))
	{
		Log::Error("Render", "The graphics card does not have enough memory for an image of {} x {}", size.x, size.y);
		return;
	}
	buffers.Timer.BeginPicture(device);
	// Stars twinkle by it. After an hour it begins again, or its steps would get coarse.
	if (std::isfinite(view.Seconds))
		buffers.Seconds = std::fmod(buffers.Seconds + static_cast<double>(view.Seconds), 3600.0);

	// --- what there is ---

	parts.Shapes->BeginRound();
	parts.BeginAssets(commands);
	const bool haveChanged = std::exchange(parts.HaveAssetsChanged, false);
	parts.Gather(scene, view.Overlay, eye, vec2(size), haveChanged, isWireframe);
	const std::vector<DrawItem>& items = parts.Items;
	const Daylight* day = scene.Air ? &parts.Day.Of(*scene.Air) : nullptr;
	const SkyPicture sky = day                  ? SkyPicture{}
						   : scene.Surroundings ? parts.Assets.GetSkyPicture(scene.Surroundings)
												: parts.Assets.GetSkyPicture(scene.Background.Texture);
	const bool hasInterface = view.Interface && isPicture;
	if (hasInterface)
		parts.Interface.Gather({view.Interface, 1}, parts.Assets);
	parts.Pictures.Begin(parts.Assets);
	if (isPicture)
		parts.Bounces.Gather(scene, parts.Assets, &buffers, view.BounceSeconds.value_or(view.Seconds), view.Bake);
	if (!isPicture || view.Bake || !parts.Rays.IsPossible() || !view.Graphics.WantRays() ||
		buffers.TooMuchForRays == view.Graphics)
		buffers.Rays = nullptr;
	else
	{
		if (!buffers.Rays)
			buffers.Rays = std::make_unique<ViewRays>(device, parts.Shapes);
		parts.Rays.Gather(*buffers.Rays, scene, parts.Particles.Bodies(), eye, aspect, parts.Assets, parts.Pictures);
	}
	ViewRays* rays = buffers.Rays.get();
	parts.Assets.GetMaterial({}); // So that there is at least one: an empty buffer cannot be bound.
	parts.Assets.End();
	buffers.Timer.Begin(commands, "SkyMaps");
	if (day)
	{
		parts.Air.Update(commands, day->Moment);
		Shaders::CloudSky clouds = day->Clouds;
		Blow(clouds, view.WindWay.value_or(static_cast<double>(scene.Air->WindSpeed) * view.Clock));
		parts.Clouds.Update(commands, clouds, scene, eye.Position);
		parts.Sky.Update(commands, parts.Air, parts.Clouds);
	}
	else
	{
		Shaders::CloudSky clouds{};
		clouds.Along = vec2(1, 0);
		clouds.ToLight = look.Suns.empty() ? vec3(0, 1, 0) : -look.Suns.front().Direction;
		clouds.Light = look.Suns.empty() ? vec3(0) : look.Suns.front().Color;
		parts.Clouds.Update(commands, clouds, scene, eye.Position);
		parts.Sky.Update(commands, sky, scene.Background.Color);
	}
	m_Statistics.CloudTables = parts.Clouds.Placed().TablesMade();
	buffers.Timer.End(commands);

	// --- the camera ---

	const Camera& lens = eye.Lens;
	const bool isOrthographic = lens.Kind == Projection::Orthographic;
	const vec3 forward = eye.Rotation * vec3(0, 0, -1);
	float farthest = lens.Near + 1;
	for (const DrawItem& item : items)
		if (item.Particles == 0)
			farthest = std::max(farthest,
				glm::dot(item.Box.Center() - eye.Position, forward) + glm::dot(item.Box.HalfSize(), glm::abs(forward)));
	farthest = std::max({farthest, parts.Flats.Farthest(), parts.Particles.Farthest(), parts.Terrains.Farthest()});
	const mat4 viewFromWorld = ViewMatrix(eye), clipFromView = ProjectionMatrix(lens, aspect, farthest * 1.001f);
	const mat4 clipFromWorld = clipFromView * viewFromWorld;
	const Frustum seen = FrustumOf(clipFromWorld);

	// --- lights and where their shadows are drawn from ---

	std::vector<const RenderLight*> suns;
	if (!day) // An atmosphere has a sun of its own.
		for (const RenderLight& sun : look.Suns)
			suns.push_back(&sun);
	std::vector<RenderLight> lamps;
	for (const RenderLight& light : scene.Lights)
	{
		const Bounds reach{light.Position - light.Range, light.Position + light.Range};
		if (light.Kind != RenderLight::LightKind::Sun && seen.Touches(reach))
			lamps.push_back(light);
	}
	RenderLight fromSky; // The sun or the moon of the atmosphere.
	if (day)
	{
		fromSky.Direction = -day->ToLight;
		fromSky.Color = day->Light;
		fromSky.CastsShadows = scene.Air->CastsShadows;
		fromSky.ShadowSoftness = scene.Air->ShadowSoftness;
		fromSky.ShadowDistance = scene.Air->ShadowDistance;
		fromSky.Size = 2 * day->LightRadius;
		fromSky.Shafts = scene.Air->LightShafts;
		suns.push_back(&fromSky);
	}
	suns.resize(std::min<size_t>(suns.size(), Shaders::MostSuns));
	// Late in the evening the sun may still shine on the clouds, but the moon on the ground.
	const bool isSameLight = day && day->ToLight == (day->IsSunOnClouds ? day->At.ToSun : day->At.ToMoon);
	const auto onClouds = day ? std::ranges::find(suns, &fromSky) : suns.begin(); // The brightest one is the first.
	const bool haveCloudsShadow = (isSameLight || !day) && onClouds != suns.end();
	parts.Clouds.ShareShadow(commands, haveCloudsShadow ? static_cast<int>(onClouds - suns.begin()) : -1,
		haveCloudsShadow && (*onClouds)->CastsShadows);
	// The nearest first: when there are too many shadows, these are missed most.
	std::ranges::stable_sort(
		lamps, {}, [&](const RenderLight& light) { return glm::distance(light.Position, eye.Position) - light.Range; });

	// Rays ask for what is solid in the picture. Whatever one sees through still needs maps.
	const bool hasShadowedSun = std::ranges::any_of(suns, [](const RenderLight* sun) { return sun->CastsShadows; });
	std::vector<uint32_t> rayShadows(lamps.size(), 0);
	if (rays && view.Graphics.RayTracedShadows)
		rayShadows = ShareRayShadows(lamps, hasShadowedSun ? 2 : 1);
	if (rays && !parts.Rays.MakePictures(*rays, size, view.Graphics,
					std::ranges::any_of(rayShadows, [](uint32_t number) { return number > 4; })))
	{
		Log::Error(
			"Render", "The graphics card does not have enough memory for ray tracing at {} x {}", size.x, size.y);
		buffers.Rays = nullptr;
		buffers.TooMuchForRays = view.Graphics;
		rays = nullptr;
		std::ranges::fill(rayShadows, 0);
	}
	const bool hasRayShadows = rays && view.Graphics.RayTracedShadows;
	const bool canHaveShafts = isPicture && !isOrthographic;
	const bool needsMaps =
		!hasRayShadows || !scene.Flats.empty() || !parts.Particles.Flats().empty() ||
		(canHaveShafts && (std::ranges::any_of(suns, [](const RenderLight* sun) { return sun->Shafts > 0; }) ||
							  std::ranges::any_of(lamps, [](const RenderLight& lamp) { return lamp.Shafts > 0; }))) ||
		std::ranges::any_of(items,
			[&](const DrawItem& item) { return item.Mode == MaterialMode::Transparent && seen.Touches(item.Box); });

	std::vector<Shaders::LightData> lights;
	std::vector<float> lightRadii;               // For the rays.
	std::vector<ShadowMap> maps(s_CascadeCount); // First the sun's.
	parts.Shafts.Begin();
	int shadowedSun = -1;
	for (const RenderLight* sun : suns)
	{
		Shaders::LightData data{};
		if (sun->CastsShadows && shadowedSun < 0)
		{
			shadowedSun = static_cast<int>(lights.size());
			data.RayShadow = hasRayShadows ? 1 : 0;
			std::ranges::copy(
				FitCascades(eye, aspect, sun->Direction, sun->ShadowDistance, s_SunShadowSize), maps.begin());
		}
		data.Color = sun->Color;
		data.Direction = sun->Direction;
		data.ShadowSoftness = sun->ShadowSoftness;
		data.FirstShadow = -1;
		if (canHaveShafts)
			parts.Shafts.Add(static_cast<uint32_t>(lights.size()), sun->Shafts, sun->ShadowDistance);
		lights.push_back(data);
		lightRadii.push_back(std::tan(std::min(sun->Size, 3.0f) / 2));
	}
	for (size_t number = 0; number < lamps.size(); number++)
	{
		const RenderLight& lamp = lamps[number];
		const bool isSpot = lamp.Kind == RenderLight::LightKind::Spot;
		Shaders::LightData data{};
		data.Kind = isSpot ? Shaders::LightIsSpot : Shaders::LightIsPoint;
		data.Position = lamp.Position;
		data.InverseRangeSquared = 1 / (lamp.Range * lamp.Range);
		data.Color = lamp.Color;
		data.Direction = lamp.Direction;
		data.ShadowSoftness = lamp.ShadowSoftness;
		if (isSpot)
		{
			const float outer = std::cos(lamp.OuterAngle);
			data.ConeScale = 1 / std::max(std::cos(lamp.InnerAngle) - outer, 0.001f);
			data.ConeOffset = -outer * data.ConeScale;
		}
		data.FirstShadow = -1;
		data.RayShadow = rayShadows[number];
		lightRadii.push_back(lamp.Size / 2);
		if (lamp.CastsShadows && isPicture && (needsMaps || data.RayShadow == 0))
		{
			const int sides = isSpot ? 1 : 6;
			if (maps.size() - s_CascadeCount + static_cast<size_t>(sides) <= s_MostLampShadows)
			{
				data.FirstShadow = static_cast<int>(maps.size());
				for (int side = 0; side < sides; side++)
					maps.push_back(
						isSpot ? SpotShadow(lamp, s_LampShadowSize) : PointShadow(lamp, side, s_LampShadowSize));
			}
			else if (data.RayShadow == 0)
				m_Statistics.LampsWithoutTheirShadow++;
		}
		if (canHaveShafts)
			parts.Shafts.Add(static_cast<uint32_t>(lights.size()), lamp.Shafts);
		lights.push_back(data);
	}
	m_Statistics.RayShadows = static_cast<uint32_t>(
		std::ranges::count_if(lights, [](const Shaders::LightData& light) { return light.RayShadow > 0; }));
	const LightGrid grid =
		MakeLightGrid(lamps, viewFromWorld, vec2(clipFromView[0][0], clipFromView[1][1]), isOrthographic);

	// --- who sees what ---

	std::vector<uint32_t>& drawn = parts.DrawnPlaces;
	drawn.clear();
	// Those of all bodies that are particles, once for all that draw them. The card fills in where they are.
	for (uint32_t i = 0; i < parts.Particles.BodyCount(); i++)
		drawn.push_back(static_cast<uint32_t>(parts.Places.size()) + i);
	const auto collect = [&](std::span<const DrawItem* const> among, const Frustum& frustum)
	{
		std::vector<Batch> batches;
		for (const DrawItem* one : among)
		{
			const DrawItem& item = *one;
			if (!frustum.Touches(item.Box))
				continue;
			if (item.Skin >= 0)
				parts.Skins[static_cast<size_t>(item.Skin)].IsSeen = true;
			if (item.Particles > 0)
			{
				batches.push_back({&item, item.FirstDrawn, item.Particles});
				continue;
			}
			// The order alone has no room for every number.
			const DrawItem* last = batches.empty() ? nullptr : batches.back().Item;
			if (!last || last->Order != item.Order || last->Shader != item.Shader || last->Part != item.Part ||
				item.Skin >= 0 || last->Skin >= 0 || last->Particles > 0)
				batches.push_back({&item, static_cast<uint32_t>(drawn.size()), 0});
			batches.back().Count++;
			drawn.push_back(item.Instance);
		}
		return batches;
	};
	std::vector<const DrawItem*>&shadowCasters = parts.ShadowCasters, &solidItems = parts.SolidItems,
					  &nearLamp = parts.NearLamp;
	shadowCasters.clear();
	solidItems.clear();
	for (const DrawItem& item : items)
	{
		if (item.CastsShadows)
			shadowCasters.push_back(&item);
		if (item.Mode != MaterialMode::Transparent || isWireframe) // Whose edges are all alike.
			solidItems.push_back(&item);
	}
	std::vector<std::vector<Batch>> shadowBatches(maps.size());
	std::vector<std::vector<TerrainPainter::Run>> shadowGround(maps.size());
	const bool hasSunMaps = shadowedSun >= 0 && isPicture && needsMaps;
	for (size_t i = 0; i < s_CascadeCount && hasSunMaps; i++)
	{
		const Frustum frustum = FrustumOfSun(maps[i].ClipFromWorld);
		shadowBatches[i] = collect(shadowCasters, frustum);
		shadowGround[i] = parts.Terrains.Choose(frustum);
	}
	for (size_t lamp = 0; lamp < lamps.size(); lamp++)
	{
		const int first = lights[suns.size() + lamp].FirstShadow;
		if (first < 0)
			continue;
		// Most things are far from most lamps, so they are not asked again for each side of a point light.
		nearLamp.clear();
		const vec3 center = lamps[lamp].Position;
		const float range = lamps[lamp].Range;
		for (const DrawItem* item : shadowCasters)
		{
			const vec3 away = glm::clamp(center, item->Box.Min, item->Box.Max) - center;
			if (glm::dot(away, away) <= range * range)
				nearLamp.push_back(item);
		}
		const int sides = lamps[lamp].Kind == RenderLight::LightKind::Spot ? 1 : 6;
		for (auto i = static_cast<size_t>(first); i < static_cast<size_t>(first + sides); i++)
		{
			const Frustum frustum = FrustumOf(maps[i].ClipFromWorld);
			shadowBatches[i] = collect(nearLamp, frustum);
			shadowGround[i] = parts.Terrains.Choose(frustum);
		}
	}
	const std::vector<Batch> solid = collect(solidItems, seen);
	const std::vector<TerrainPainter::Run> ground = parts.Terrains.Choose(seen);
	parts.Decals.Choose(seen);
	bool hasDecals = parts.Decals.Count() > 0 && (isPicture || view.Show == RenderShow::Normals);
	if (scene.Decals.empty())
		buffers.Decals = {};
	else if (hasDecals && !buffers.Decals.Make(device, buffers.Depth))
	{
		Log::Error("Render", "The graphics card does not have enough memory for decals in an image of {} x {}", size.x,
			size.y);
		hasDecals = false;
	}
	bool hasFocus = isPicture && DepthOfField::IsOn(lens);
	if (!hasFocus)
		buffers.Focus = {};
	else if (!buffers.Focus.Make(device, size))
	{
		Log::Error("Render", "The graphics card does not have enough memory for depth of field in an image of {} x {}",
			size.x, size.y);
		hasFocus = false;
	}
	const RenderMotion* const motion = MotionOf(scene);
	bool hasMotionBlur = isPicture && motion && lens.MotionBlur > 0;
	if (!isPicture || !(lens.MotionBlur > 0))
		buffers.Motion = {}; // Not where only this picture has none, as when the camera is put elsewhere.
	else if (hasMotionBlur && !buffers.Motion.Make(device, buffers.Depth))
	{
		Log::Error("Render", "The graphics card does not have enough memory for motion blur in an image of {} x {}",
			size.x, size.y);
		hasMotionBlur = false;
	}
	std::vector<Batch> moving;
	std::vector<TerrainPainter::Run> movingGround;
	if (hasMotionBlur)
	{
		std::vector<const DrawItem*> movingItems;
		std::ranges::copy_if(solidItems, std::back_inserter(movingItems), &DrawItem::IsMoving);
		moving = collect(movingItems, seen);
		std::ranges::copy_if(ground, std::back_inserter(movingGround),
			[&](const TerrainPainter::Run& run) { return parts.Terrains.IsMoving(run); });
	}
	std::vector<const DrawItem*> outlinedItems;
	for (const DrawItem& item : items)
		if (item.Outline > 0)
			outlinedItems.push_back(&item);
	const std::vector<Batch> outlined = collect(outlinedItems, seen);
	const std::vector<TerrainPainter::Run> outlinedGround = parts.Terrains.Choose(seen, true);
	// In the order of the outliner until something says otherwise: that is how they were gathered.
	struct SeeThrough
	{
		Batch Things;
		const ParticlePainter::Flat* Particles = nullptr; // Or these.
		FlatPainter::Other Place;
	};
	std::vector<SeeThrough> transparent;
	for (const DrawItem& item : parts.Unsorted)
		if (item.Mode == MaterialMode::Transparent && !isWireframe && seen.Touches(item.Box))
		{
			if (item.Skin >= 0)
				parts.Skins[static_cast<size_t>(item.Skin)].IsSeen = true;
			const Batch batch = item.Particles > 0 ? Batch{&item, item.FirstDrawn, item.Particles}
												   : Batch{&item, static_cast<uint32_t>(drawn.size()), 1};
			transparent.push_back({batch, nullptr, {item.Box.Center(), item.Rank}});
			if (item.Particles == 0)
				drawn.push_back(item.Instance);
		}
	m_Statistics.Parts = static_cast<uint32_t>(transparent.size());
	for (const ParticlePainter::Flat& flat : parts.Particles.Flats())
		transparent.push_back({{}, &flat, {flat.Center, flat.Order, flat.Layer}});
	if (parts.Particles.Emitters() > 0)
		std::ranges::stable_sort(transparent, {}, [](const SeeThrough& one) { return one.Place.Order; });
	std::vector<FlatPainter::Other> others;
	for (const SeeThrough& one : transparent)
		others.push_back(one.Place);
	parts.Flats.Arrange(eye, others);
	m_Statistics.Particles = parts.Particles.Particles();
	m_Statistics.ParticleEmitters = parts.Particles.Emitters();
	for (const Batch& batch : solid)
		m_Statistics.Parts += batch.Count;
	m_Statistics.Decals = hasDecals ? parts.Decals.Count() : 0;
	m_Statistics.Sprites = parts.Flats.Sprites();
	m_Statistics.TileSquares = parts.Flats.TileSquares();
	for (const TerrainPainter::Run& run : ground)
		m_Statistics.TerrainPatches += run.Count;
	std::vector<std::pair<size_t, size_t>> walkers; // Skins that rays may meet, and which of the rays' own they are.
	if (rays)
	{
		RayReach reach{.Eye = eye, .Seen = seen, .HasMirrors = view.Graphics.RayTracedReflections};
		if (shadowedSun >= 0)
			reach.AlongSun = suns[static_cast<size_t>(shadowedSun)]->Direction;
		for (const RenderLight& lamp : lamps)
			if (lamp.CastsShadows)
				reach.Lamps.push_back(&lamp);
		size_t skin = 0; // Both are in the order of the scene.
		for (size_t i = 0; i < rays->Skins.size(); i++)
		{
			while (skin < parts.Skins.size() && parts.Skins[skin].Thing < rays->Skins[i].Thing)
				skin++;
			if (skin == parts.Skins.size() || parts.Skins[skin].Thing != rays->Skins[i].Thing)
				continue;
			if (parts.Skins[skin].IsSeen || reach.Has(parts.Skins[skin].Box))
			{
				parts.Skins[skin].IsSeen = true;
				walkers.emplace_back(skin, i);
			}
		}
	}
	m_Statistics.Skinned =
		static_cast<uint32_t>(std::ranges::count(parts.Skins, true, [](const Skin& skin) { return skin.IsSeen; }));
	m_Statistics.Lamps = static_cast<uint32_t>(lamps.size());
	m_Statistics.LampShadowMaps = static_cast<uint32_t>(maps.size() - s_CascadeCount);
	m_Statistics.HasMotion = !isWireframe && std::ranges::any_of(items, [](const DrawItem& item)
												 { return item.Shader && item.Shader->HasMotion; });
	m_Statistics.HasMotion |= hasDecals && std::ranges::any_of(parts.Decals.Runs(), [](const DecalPainter::Run& run)
											   { return run.Shader && run.Shader->HasMotion; });

	// --- to the card ---

	const bool hasOcclusion =
		effects.Occlusion > 0 && (isPicture || view.Show == RenderShow::Occlusion) && buffers.HasOcclusion();
	const bool isAutomatic = effects.AutoExposure && isPicture;
	Shaders::FrameConstants frame{};
	frame.ClipFromWorld = clipFromWorld;
	frame.WorldFromClip = glm::inverse(clipFromWorld);
	frame.ViewFromWorld = viewFromWorld;
	frame.CameraPosition = eye.Position;
	frame.IsOrthographic = isOrthographic ? 1 : 0;
	frame.CameraForward = forward;
	frame.Near = lens.Near;
	frame.ScreenSize = vec2(size);
	frame.PixelSize = 1.0f / vec2(size);
	frame.ViewScale = 1.0f / vec2(clipFromView[0][0], clipFromView[1][1]);
	frame.Far = farthest * 1.001f;
	frame.SliceScale = grid.SliceScale;
	frame.SliceOffset = grid.SliceOffset;
	frame.SunCount = static_cast<uint32_t>(suns.size());
	frame.ShadowedSun = shadowedSun;
	frame.ShadowDistance = shadowedSun < 0 ? 1 : suns[static_cast<size_t>(shadowedSun)]->ShadowDistance;
	const float turn = day ? 0 : glm::radians(scene.Background.Rotation);
	frame.SkyTurnX = vec3(std::cos(turn), 0, -std::sin(turn));
	frame.SkyTurnZ = vec3(std::sin(turn), 0, std::cos(turn));
	frame.SkyLight = day ? day->Dimming : scene.Background.Intensity;
	frame.SkyLastMip = SkyMaps::ReflectionMips - 1;
	frame.Occlusion = hasOcclusion ? effects.Occlusion : 0;
	frame.SunShadowTexel = 1.0f / s_SunShadowSize;
	frame.LampShadowTexel = 1.0f / s_LampShadowSize;
	frame.Show = static_cast<uint32_t>(view.Show);
	const bool hasMirrors = rays && view.Graphics.RayTracedReflections;
	frame.TracesMirrors = hasMirrors ? 1 : 0;
	frame.HasDecals = hasDecals ? 1 : 0;
	const bool hasSkyClouds = day && !isOrthographic && parts.Clouds.HasAny();
	const bool hasClouds = isPicture && (parts.Clouds.LookForPlaced(frame) || hasSkyClouds) &&
						   buffers.Clouds.Make(device, size, view.Graphics.CloudQuality == CloudQuality::Low ? 4 : 2);
	frame.CloudPixels = hasClouds ? buffers.Clouds.PixelsWide : 0;
	const bool hasShafts = parts.Shafts.HasAny() && buffers.Shafts.Make(device, size);
	frame.AirPerMetre = day && isPicture ? scene.Air->Distance * 0.001f / Shaders::AirVolumeReach : 0;
	frame.Seconds = static_cast<float>(buffers.Seconds);
	frame.Clock = static_cast<float>(view.Clock);
	if (isPicture && look.Mist)
		SetFog(frame, *look.Mist);
	if (isPicture)
	{
		BouncedLight::Sky around{&parts.Sky, 0, frame.SkyLight, frame.SkyTurnX, frame.SkyTurnZ};
		around.Hash = day ? HashBytes(std::as_bytes(std::span(&day->Moment, 1)), parts.Clouds.Hash())
						  : HashOfSky(sky, scene.Background.Color);
		if (const PlacedClouds& placed = parts.Clouds.Placed(); placed.HasAny())
			around.Hash = placed.Hash(around.Hash);
		around.Clouds = &parts.Clouds;
		parts.Bounces.Update(commands, scene, suns, around, parts.Assets, buffers.Timer);
		frame.ProbeVolumes = parts.Bounces.Volumes();
		m_Statistics.ProbeVolumes = parts.Bounces.Volumes();
		m_Statistics.Probes = parts.Bounces.Probes();
		m_Statistics.ProbeRays = parts.Bounces.RaysSent();
		m_Statistics.TerrainPiecesForRays = parts.Bounces.GroundPiecesMade();
		m_Statistics.HasUnsettledLight = !parts.Bounces.IsSettled();
		m_Statistics.HasMotion |= m_Statistics.HasUnsettledLight;
	}
	m_Statistics.HasMotion |= day && parts.Clouds.HasAny() && scene.Air->WindSpeed > 0;
	if (view.Bake)
		return;
	commands->writeBuffer(parts.Frame, &frame, sizeof(frame));

	std::vector<Shaders::ShadowView> shadowViews;
	for (const ShadowMap& map : maps)
		shadowViews.push_back({ToTexture(map.ClipFromWorld), map.TexelSize, 0, 0, 0});
	std::vector<uint32_t> clusterLights = grid.Lamps;
	for (uint32_t& lamp : clusterLights)
		lamp += frame.SunCount;
	parts.Instances.Write(device, commands, parts.Places.data(), parts.Places.size(), parts.Particles.BodyCount());
	parts.Drawn.Write(device, commands, drawn.data(), drawn.size());
	parts.PlacesBefore.Write(device, commands, parts.BeforePlaces.data(), hasMotionBlur ? parts.BeforePlaces.size() : 0,
		std::max(hasMotionBlur ? parts.Particles.BodyCount() : 0u, 1u)); // An empty buffer cannot be bound.
	// Nothing that draws lines reads these. If they were written all the same, the next picture in this list would
	// write them again without waiting, because NVRHI sees no other use in between.
	const auto writeForLight = [&](GrowingBuffer& buffer, const auto& data)
	{ buffer.Write(device, commands, data.data(), isWireframe ? 0 : data.size()); };
	writeForLight(parts.Lights, lights);
	writeForLight(parts.Clusters, grid.Cells);
	writeForLight(parts.ClusterLights, clusterLights);
	writeForLight(parts.ShadowViews, shadowViews);
	parts.Flats.Write(device, commands);
	if (hasDecals) // For the same reason.
		parts.Decals.Write(device, commands);
	buffers.Timer.Begin(commands, "TerrainBlocks");
	parts.Terrains.Write(device, commands, parts.Assets.IsQuiet);
	m_Statistics.TerrainBlocks = parts.Terrains.BlocksWritten();
	m_Statistics.TerrainsLeftOut = parts.Terrains.LeftOut();
	buffers.Timer.End(commands);

	buffers.Timer.Begin(commands, "Skins");
	parts.MoveSeenSkins(commands, hasMotionBlur ? motion : nullptr);
	buffers.Timer.End(commands);

	// --- shadows ---

	nvrhi::IBindingSet* sceneSet = parts.SceneSet.Get(device, parts.SceneLayout, parts.SceneResources(false));
	nvrhi::IBindingSet* shadowSet = parts.ShadowSet.Get(device, parts.ShadowLayout, parts.SceneResources(true));
	nvrhi::IBindingSet* lightingSet = nullptr;
	nvrhi::IBindingSet* motionSet = nullptr;
	const auto maskSet = [&]
	{
		return buffers.MaskDepth.Get(
			device, parts.MaskLayout, nvrhi::BindingSetDesc().addItem(BindingSetItem::Texture_SRV(20, buffers.Depth)));
	};
	const auto draw = [&](DrawPass pass, nvrhi::IFramebuffer* into, std::span<const Batch> batches,
						  const Shaders::ShadowPush* push = nullptr)
	{
		const nvrhi::IGraphicsPipeline* lastPipeline = nullptr;
		const MeshOnCard* lastMesh = nullptr;
		bool wasSkin = false;
		for (const Batch& batch : batches)
		{
			const DrawItem& item = *batch.Item;
			if (item.Particles > 0 && parts.Particles.Emitters() == 0) // There was no memory for them.
				continue;
			const bool isShaded =
				pass == DrawPass::Surface || pass == DrawPass::Transparent || pass == DrawPass::TransparentBack;
			// Where its depth is that of the picture it has none.
			const bool isMotion = pass == DrawPass::Motion;
			const bool hasHoles = item.Mode == MaterialMode::Cutout && pass != DrawPass::Wires && !isMotion;
			// Of a depth nodes only say something where it has holes.
			const GraphOnCard* shader = isShaded || hasHoles ? item.Shader : nullptr;
			PipelineKey key{pass};
			if (pass != DrawPass::Mask && pass != DrawPass::Wires)
				key = {pass, !isShaded && hasHoles, item.IsTwoSided, item.IsMirrored};
			key.Shader = shader ? shader->Number : 0;
			nvrhi::IGraphicsPipeline* pipeline = parts.Pipeline(key, into, shader);
			const bool isSkin = item.Skin >= 0;
			if (pipeline != lastPipeline || item.Mesh != lastMesh || isSkin != wasSkin)
			{
				nvrhi::GraphicsState state;
				state.setPipeline(pipeline).setFramebuffer(into);
				state.addBindingSet(push ? shadowSet : sceneSet).addBindingSet(parts.Assets.Textures());
				if (isShaded)
					state.addBindingSet(lightingSet);
				if (pass == DrawPass::Mask)
					state.addBindingSet(maskSet());
				if (isMotion)
					state.addBindingSet(motionSet);
				state.addVertexBuffer(nvrhi::VertexBufferBinding()
						.setBuffer(isSkin ? parts.MovedPositions : item.Mesh->Positions)
						.setSlot(0));
				if (isMotion)
					state.addVertexBuffer(nvrhi::VertexBufferBinding()
							.setBuffer(isSkin ? parts.PositionsBefore : item.Mesh->Positions)
							.setSlot(1));
				else if ((!push && pass != DrawPass::Wires) || hasHoles)
					state.addVertexBuffer(nvrhi::VertexBufferBinding()
							.setBuffer(isSkin ? parts.MovedAttributes : item.Mesh->Attributes)
							.setSlot(1));
				state.setIndexBuffer(
					nvrhi::IndexBufferBinding().setBuffer(item.Mesh->Indices).setFormat(Format::R32_UINT));
				state.viewport.addViewportAndScissorRect(into->getFramebufferInfo().getViewport());
				commands->setGraphicsState(state);
				if (push)
					commands->setPushConstants(push, sizeof(*push));
				lastPipeline = pipeline;
				lastMesh = item.Mesh;
				wasSkin = isSkin;
			}
			const MeshPart& part = item.Mesh->Parts[item.Part];
			commands->drawIndexed(nvrhi::DrawArguments()
					.setVertexCount(part.IndexCount)
					.setInstanceCount(batch.Count)
					.setStartIndexLocation(part.FirstIndex)
					.setStartVertexLocation(isSkin ? parts.Skins[static_cast<size_t>(item.Skin)].FirstVertex : 0)
					.setStartInstanceLocation(batch.First));
			m_Statistics.DrawCalls++;
			m_Statistics.Triangles += uint64_t(part.IndexCount) / 3 * batch.Count;
		}
	};
	const auto drawFlat = [&](DrawPass pass, nvrhi::IFramebuffer* into, const FlatPainter::Run& run)
	{
		nvrhi::GraphicsState state;
		state.setPipeline(parts.Pipeline({pass}, into)).setFramebuffer(into);
		state.addBindingSet(sceneSet).addBindingSet(parts.Assets.Textures());
		state.addBindingSet(pass == DrawPass::Flat ? lightingSet : maskSet());
		state.addBindingSet(parts.Flats.Resources(device, parts.Assets));
		state.viewport.addViewportAndScissorRect(into->getFramebufferInfo().getViewport());
		commands->setGraphicsState(state);
		commands->draw(nvrhi::DrawArguments().setVertexCount(run.Count * 6).setStartVertexLocation(run.First * 6));
		m_Statistics.DrawCalls++;
		m_Statistics.Triangles += uint64_t(run.Count) * 2;
	};
	// `extra`: what this pass needs between the textures and the terrain's own.
	const auto drawGround = [&](DrawPass pass, nvrhi::IFramebuffer* into, std::span<const TerrainPainter::Run> runs,
								const Shaders::ShadowPush* push = nullptr, nvrhi::IBindingSet* extra = nullptr)
	{
		const bool isSided =
			pass == DrawPass::TerrainPrepass || pass == DrawPass::Terrain || pass == DrawPass::TerrainMotion;
		for (const TerrainPainter::Run& run : runs)
		{
			nvrhi::IBindingSet* resources = parts.Terrains.Resources(device, run);
			if (!resources) // There was no memory for it.
				continue;
			const PipelineKey key{pass, false, !isSided, isSided && parts.Terrains.IsMirrored(run)};
			nvrhi::GraphicsState state;
			state.setPipeline(parts.Pipeline(key, into)).setFramebuffer(into);
			state.addBindingSet(push ? shadowSet : sceneSet).addBindingSet(parts.Assets.Textures());
			if (extra)
				state.addBindingSet(extra);
			state.addBindingSet(resources);
			state.setIndexBuffer(
				nvrhi::IndexBufferBinding().setBuffer(parts.Terrains.Corners()).setFormat(Format::R16_UINT));
			state.viewport.addViewportAndScissorRect(into->getFramebufferInfo().getViewport());
			commands->setGraphicsState(state);
			if (push)
				commands->setPushConstants(push, sizeof(*push));
			commands->drawIndexed(nvrhi::DrawArguments()
					.setVertexCount(TerrainPainter::CornerCount)
					.setInstanceCount(run.Count)
					.setStartInstanceLocation(run.First));
			m_Statistics.DrawCalls++;
			m_Statistics.Triangles += uint64_t(TerrainPainter::CornerCount) / 3 * run.Count;
		}
	};
	const auto drawParticles = [&](const ParticlePainter::Flat& flat)
	{
		if (parts.Particles.Emitters() == 0) // There was no memory for them.
			return;
		nvrhi::GraphicsState state;
		state.setPipeline(parts.Pipeline({DrawPass::Particles}, buffers.SurfaceTarget));
		state.setFramebuffer(buffers.SurfaceTarget);
		state.addBindingSet(sceneSet).addBindingSet(parts.Assets.Textures()).addBindingSet(lightingSet);
		state.addBindingSet(parts.Particles.Resources(parts.Assets, buffers.Distances));
		state.viewport.addViewportAndScissorRect(buffers.SurfaceTarget->getFramebufferInfo().getViewport());
		commands->setGraphicsState(state);
		commands->draw(nvrhi::DrawArguments()
				.setVertexCount(6)
				.setInstanceCount(flat.Count)
				.setStartVertexLocation(flat.Emitter * 6));
		m_Statistics.DrawCalls++;
		m_Statistics.Triangles += uint64_t(flat.Count) * 2;
	};
	const auto lampMaps = static_cast<uint32_t>(maps.size() - s_CascadeCount);
	if (lampMaps > parts.LampTargets.size())
		parts.MakeShadowMaps(parts.LampShadows, parts.LampTargets, s_LampShadowSize,
			std::min((lampMaps + 5) / 6 * 6, s_MostLampShadows));
	const auto drawShadows = [&](size_t map)
	{
		const bool isSun = map < s_CascadeCount;
		const auto slice = static_cast<uint32_t>(isSun ? map : map - s_CascadeCount);
		nvrhi::IFramebuffer* into = (isSun ? parts.SunTargets : parts.LampTargets)[slice];
		commands->clearDepthStencilTexture(
			isSun ? parts.SunShadows : parts.LampShadows, TextureSubresourceSet(0, 1, slice, 1), true, 1, false, 0);
		const Shaders::ShadowPush push{maps[map].ClipFromWorld, eye.Position, frame.Clock};
		draw(isSun ? DrawPass::SunShadow : DrawPass::LampShadow, into, shadowBatches[map], &push);
		drawGround(isSun ? DrawPass::TerrainSunShadow : DrawPass::TerrainLampShadow, into, shadowGround[map], &push);
	};
	// NVRHI keeps what is drawn with until the card has finished, but not what is only cleared. The next picture may
	// be of another size and let go of it before that. Naming its state keeps it as well.
	const auto hold = [&](nvrhi::ITexture* texture)
	{ commands->setTextureState(texture, nvrhi::AllSubresources, ResourceStates::CopyDest); };
	const auto clear = [&](nvrhi::ITexture* texture, const nvrhi::Color& color)
	{
		hold(texture);
		commands->clearTextureFloat(texture, nvrhi::AllSubresources, color);
	};
	// Before the shadows, because particles bounce off what is seen here, and some of them throw shadows.
	std::vector<Batch> solidThings, solidParticles;
	for (const Batch& batch : solid)
		(batch.Item->Particles > 0 ? solidParticles : solidThings).push_back(batch);
	buffers.Timer.Begin(commands, "Prepass");
	hold(buffers.Depth);
	commands->clearDepthStencilTexture(buffers.Depth, nvrhi::AllSubresources, true, 0, false, 0);
	if (!isWireframe) // There nothing hides anything, nor what an editor shows over it.
	{
		clear(buffers.Normals, nvrhi::Color(0));
		draw(DrawPass::Prepass, buffers.PrepassTarget, solidThings);
		drawGround(DrawPass::TerrainPrepass, buffers.PrepassTarget, ground);
	}
	buffers.Timer.End(commands);
	if (parts.Particles.Emitters() > 0)
	{
		buffers.Timer.Begin(commands, "Particles");
		parts.Particles.Simulate(commands, parts.Frame, buffers.Depth, buffers.Normals);
		parts.Particles.Sort(commands, parts.Frame);
		parts.Particles.PlaceBodies(commands, parts.Instances.Get(), static_cast<uint32_t>(parts.Places.size()),
			parts.PlacesBefore.Get(), hasMotionBlur);
		buffers.Timer.End(commands);
	}
	if (!solidParticles.empty())
	{
		buffers.Timer.Begin(commands, "PrepassParticles");
		draw(DrawPass::Prepass, buffers.PrepassTarget, solidParticles);
		buffers.Timer.End(commands);
	}

	buffers.Timer.Begin(commands, "SunShadows");
	for (size_t map = 0; map < s_CascadeCount && hasSunMaps; map++)
		drawShadows(map);
	buffers.Timer.End(commands);
	buffers.Timer.Begin(commands, "LampShadows");
	for (size_t map = s_CascadeCount; map < maps.size(); map++)
		drawShadows(map);
	buffers.Timer.End(commands);

	// --- occlusion ---

	const uint32_t groupsX = GroupsOf8(size.x), groupsY = GroupsOf8(size.y);
	const auto constants = BindingSetItem::ConstantBuffer(0, parts.Frame);
	const auto makeDistances = [&]
	{
		parts.MakeDistances.Run(commands,
			buffers.MakeDistances.Get(
				parts.MakeDistances, nvrhi::BindingSetDesc()
										 .addItem(constants)
										 .addItem(BindingSetItem::Texture_SRV(0, buffers.Depth))
										 .addItem(Mip(BindingSetItem::Texture_UAV(0, buffers.Distances), 0))),
			groupsX, groupsY);
	};
	if (hasOcclusion)
	{
		buffers.Timer.Begin(commands, "Occlusion");
		makeDistances();
		const auto pushed = BindingSetItem::PushConstants(1, sizeof(Shaders::OcclusionPush));
		Shaders::OcclusionPush push{effects.OcclusionRadius, 0, 0, 0};
		for (uint32_t mip = 1; mip < s_OcclusionMips; mip++)
		{
			push.Mip = mip;
			parts.ShrinkDistances.Run(commands,
				buffers.ShrinkDistances[mip].Get(
					parts.ShrinkDistances, nvrhi::BindingSetDesc()
											   .addItem(pushed)
											   .addItem(Mip(BindingSetItem::Texture_SRV(2, buffers.Distances), mip - 1))
											   .addItem(Mip(BindingSetItem::Texture_UAV(0, buffers.Distances), mip))),
				push, GroupsOf8(size.x >> mip), GroupsOf8(size.y >> mip));
		}
		parts.ComputeOcclusion.Run(commands,
			buffers.ComputeOcclusion.Get(
				parts.ComputeOcclusion, nvrhi::BindingSetDesc()
											.addItem(constants)
											.addItem(pushed)
											.addItem(BindingSetItem::Texture_SRV(1, buffers.Normals))
											.addItem(BindingSetItem::Texture_SRV(2, buffers.Distances))
											.addItem(BindingSetItem::Texture_UAV(1, buffers.NoisyOcclusion))),
			push, groupsX, groupsY);
		parts.BlurOcclusion.Run(commands,
			buffers.BlurOcclusion.Get(
				parts.BlurOcclusion, nvrhi::BindingSetDesc()
										 .addItem(constants)
										 .addItem(BindingSetItem::Texture_SRV(1, buffers.Normals))
										 .addItem(BindingSetItem::Texture_SRV(2, buffers.Distances))
										 .addItem(BindingSetItem::Texture_SRV(3, buffers.NoisyOcclusion))
										 .addItem(BindingSetItem::Texture_UAV(1, buffers.Occlusion))),
			groupsX, groupsY);
		buffers.Timer.End(commands);
	}
	else if (parts.Particles.IsSoft() || rays || hasClouds || hasShafts || hasDecals || hasFocus || hasMotionBlur ||
			 (isAutomatic && frame.FogDensity > 0))
		makeDistances();

	// --- rays ---

	if (rays)
	{
		buffers.Timer.Begin(commands, "ViewRays");
		for (const auto& [number, own] : walkers)
		{
			const Skin& skin = parts.Skins[number];
			const RaySkin& mesh = rays->Skins[own];
			const RenderThing& thing = scene.Things[skin.Thing];
			if (!HasPlaceForRays(*skin.World))
				continue;
			const uint64_t who = HashOf(uvec2(skin.Mesh->Number, skin.Mesh->Version), HashOf(thing.Source, 0));
			const RayShape shape{.Positions = parts.MovedPositions,
				.Attributes = parts.MovedAttributes,
				.Indices = skin.Mesh->Indices,
				.VertexCount = skin.Mesh->VertexCount,
				.FirstVertex = skin.FirstVertex,
				.Parts = skin.Mesh->Parts};
			rays->Scene.AddMoving(
				who, skin.Form, shape, *skin.World, mesh.Surfaces, thing.Renderer->CastsShadows, skin.Box);
		}
		parts.Rays.Finish(commands, *rays, parts.Particles.Emitters() > 0 ? parts.Instances.Get() : nullptr,
			static_cast<uint32_t>(parts.Places.size()));
		parts.Pictures.Draw(commands, parts.Assets);
		if (!walkers.empty()) // Rays read them by their addresses.
		{
			commands->setBufferState(parts.MovedPositions, ResourceStates::ShaderResource);
			commands->setBufferState(parts.MovedAttributes, ResourceStates::ShaderResource);
		}
		buffers.Timer.End(commands);
		m_Statistics.RayThings = rays->Scene.Things();
		m_Statistics.RayCharacters = static_cast<uint32_t>(walkers.size());
		m_Statistics.RayShapesMoved = rays->Scene.ShapesMoved();
	}
	const RayTracer::Seen seenByRays{size, parts.Frame, buffers.Normals, buffers.Distances, &parts.Assets};
	if (hasRayShadows)
	{
		buffers.Timer.Begin(commands, "RayShadows");
		parts.Rays.TraceShadows(commands, *rays, seenByRays,
			{parts.Lights.Get(), parts.Clusters.Get(), parts.ClusterLights.Get(), lightRadii});
		buffers.Timer.End(commands);
	}

	// --- light ---

	Shaders::ExposurePush exposure{};
	exposure.Compensation = isPicture ? std::exp2(effects.Exposure) : 1;
	exposure.Darkest = std::exp2(effects.DarkestExposure);
	exposure.Brightest = std::exp2(effects.BrightestExposure);
	exposure.Adaptation = buffers.IsNew ? 1 : 1 - std::exp(-view.Seconds * effects.AdaptationSpeed);
	exposure.IsAutomatic = isAutomatic ? 1 : 0;
	exposure.Size = size;
	const auto exposurePushed = BindingSetItem::PushConstants(1, sizeof(exposure));
	const auto exposureOut = BindingSetItem::StructuredBuffer_UAV(0, buffers.Exposure);
	const auto countsOut = BindingSetItem::StructuredBuffer_UAV(1, buffers.Counts);
	if (buffers.IsNew)
	{
		const Shaders::ExposureState first{1, 1};
		commands->writeBuffer(buffers.Exposure, &first, sizeof(first));
	}
	parts.BeginExposure.Run(commands,
		buffers.BeginExposure.Get(parts.BeginExposure,
			nvrhi::BindingSetDesc().addItem(exposurePushed).addItem(exposureOut).addItem(countsOut)),
		exposure, 1);

	if (day && isPicture)
	{
		buffers.Timer.Begin(commands, "Haze");
		parts.Air.FillVolume(commands, parts.Frame, buffers.Haze);
		buffers.Timer.End(commands);
	}
	if (hasDecals)
	{
		buffers.Timer.Begin(commands, "Decals");
		buffers.Decals.Clear(commands);
		for (const DecalPainter::Run& run : parts.Decals.Runs())
		{
			nvrhi::GraphicsState state;
			const PipelineKey key{DrawPass::Decal, false, false, false, run.Shader ? run.Shader->Number : 0};
			state.setPipeline(parts.Pipeline(key, buffers.Decals.Target, run.Shader));
			state.setFramebuffer(buffers.Decals.Target).addBindingSet(sceneSet).addBindingSet(parts.Assets.Textures());
			state.addBindingSet(
				parts.Decals.Resources(device, buffers.Decals, buffers.Normals, buffers.Distances, buffers.Exposure));
			state.viewport.addViewportAndScissorRect(buffers.Decals.Target->getFramebufferInfo().getViewport());
			commands->setGraphicsState(state);
			commands->draw(nvrhi::DrawArguments()
					.setVertexCount(DecalPainter::CornerCount)
					.setInstanceCount(run.Count)
					.setStartInstanceLocation(run.First));
			m_Statistics.DrawCalls++;
			m_Statistics.Triangles += uint64_t(DecalPainter::CornerCount) / 3 * run.Count;
		}
		buffers.Timer.End(commands);
	}
	const AirVolume& haze = day && buffers.Haze.Left ? buffers.Haze : parts.Air.NoHaze(commands);
	nvrhi::BindingSetDesc lighting;
	lighting.addItem(BindingSetItem::StructuredBuffer_SRV(3, parts.Lights.Get()))
		.addItem(BindingSetItem::StructuredBuffer_SRV(4, parts.Clusters.Get()))
		.addItem(BindingSetItem::StructuredBuffer_SRV(5, parts.ClusterLights.Get()))
		.addItem(BindingSetItem::StructuredBuffer_SRV(6, parts.ShadowViews.Get()))
		.addItem(BindingSetItem::Texture_SRV(7, parts.SunShadows))
		.addItem(BindingSetItem::Texture_SRV(
			8, parts.LampShadows, Format::UNKNOWN, nvrhi::AllSubresources, nvrhi::TextureDimension::Texture2DArray))
		.addItem(BindingSetItem::Texture_SRV(9, buffers.Occlusion))
		.addItem(BindingSetItem::Texture_SRV(10, parts.Sky.Reflection()))
		.addItem(BindingSetItem::Texture_SRV(11, parts.Sky.Diffuse()))
		.addItem(BindingSetItem::Texture_SRV(12, parts.Sky.Table()))
		.addItem(BindingSetItem::StructuredBuffer_SRV(13, buffers.Exposure))
		.addItem(BindingSetItem::Texture_SRV(14, parts.Sky.Picture()))
		.addItem(BindingSetItem::Texture_SRV(15, haze.Light))
		.addItem(BindingSetItem::Texture_SRV(16, haze.Left))
		.addItem(BindingSetItem::Sampler(18, parts.Compare))
		.addItem(BindingSetItem::Sampler(19, parts.Smooth))
		.addItem(BindingSetItem::Sampler(20, parts.Clouds.Wrap()));
	parts.Clouds.AddShadow(lighting, 3, 42, 43);
	parts.Clouds.AddSeen(lighting, hasClouds ? &buffers.Clouds : nullptr);
	parts.Bounces.AddResources(lighting);
	parts.Rays.AddResources(commands, lighting, rays);
	parts.Decals.AddResources(lighting, hasDecals ? &buffers.Decals : nullptr);
	lightingSet = buffers.Lighting.Get(device, parts.LightingLayout, lighting);
	if (hasMirrors)
		parts.Rays.BeginMirrors(commands, *rays);
	buffers.Timer.Begin(commands, "Surfaces");
	if (!isWireframe)
	{
		clear(buffers.Light, nvrhi::Color(0, 0, 0, 1));
		draw(DrawPass::Surface, buffers.SurfaceTarget, solid);
		drawGround(DrawPass::Terrain, buffers.SurfaceTarget, ground, nullptr, lightingSet);
	}
	buffers.Timer.End(commands);
	if (isPicture && (day || scene.Background.IsVisible))
	{
		buffers.Timer.Begin(commands, "Sky");
		nvrhi::GraphicsState state;
		state.setPipeline(parts.Pipeline(
			{day ? DrawPass::Atmosphere : DrawPass::Background, false, false, false}, buffers.SurfaceTarget));
		state.setFramebuffer(buffers.SurfaceTarget).addBindingSet(sceneSet);
		if (day)
			state.addBindingSet(
				buffers.Atmosphere.Get(device, parts.Air.SkyLayout(), parts.Air.SkyResources(buffers.Exposure)));
		else
			state.addBindingSet(parts.Assets.Textures()).addBindingSet(lightingSet);
		state.viewport.addViewportAndScissorRect(buffers.SurfaceTarget->getFramebufferInfo().getViewport());
		commands->setGraphicsState(state);
		commands->draw(nvrhi::DrawArguments().setVertexCount(3));
		buffers.Timer.End(commands);
	}
	if (hasMirrors)
	{
		buffers.Timer.Begin(commands, "RayMirrors");
		parts.Rays.TraceMirrors(commands, *rays, seenByRays,
			{&scene, suns, eye.Position, &parts.Sky, &parts.Air, &parts.Clouds, day != nullptr, &parts.Bounces,
				buffers.Exposure},
			buffers.SurfaceTarget);
		buffers.Timer.End(commands);
	}
	if (hasClouds)
	{
		buffers.Timer.Begin(commands, "Clouds");
		parts.Clouds.Draw(commands, buffers.Clouds,
			{.Frame = parts.Frame,
				.Exposure = buffers.Exposure,
				.Distances = buffers.Distances,
				.SkyDiffuse = parts.Sky.Diffuse(),
				.EyeHeight = eye.Position.y,
				.HasSky = hasSkyClouds,
				.HasAir = day != nullptr},
			parts.Air, buffers.LightTarget);
		buffers.Timer.End(commands);
	}
	if (hasShafts)
	{
		buffers.Timer.Begin(commands, "LightShafts");
		LightShafts::View seenSoFar{.Frame = parts.Frame,
			.Lights = parts.Lights.Get(),
			.ShadowViews = parts.ShadowViews.Get(),
			.Exposure = buffers.Exposure,
			.SunShadows = parts.SunShadows,
			.LampShadows = parts.LampShadows,
			.Distances = buffers.Distances,
			.Compare = parts.Compare};
		if (hasClouds)
			seenSoFar.Clouds = &buffers.Clouds;
		// Whether or not any of them is in the picture.
		if (day && haveCloudsShadow && (hasSkyClouds || (parts.Clouds.Placed().HasAny() && (*onClouds)->CastsShadows)))
		{
			seenSoFar.ShadowsInHaze = scene.Air->LightShafts;
			seenSoFar.IsMoon = !day->IsSunOnClouds;
		}
		parts.Shafts.Draw(commands, buffers.Shafts, seenSoFar, parts.Air, parts.Clouds, buffers.LightTarget);
		buffers.Timer.End(commands);
	}
	if (isPicture)
	{
		buffers.Timer.Begin(commands, "Transparent");
		for (const FlatPainter::Run& run : parts.Flats.Runs())
		{
			if (run.Other < 0)
			{
				drawFlat(DrawPass::Flat, buffers.SurfaceTarget, run);
				continue;
			}
			const SeeThrough& one = transparent[static_cast<size_t>(run.Other)];
			if (one.Particles)
			{
				drawParticles(*one.Particles);
				continue;
			}
			const Batch& batch = one.Things;
			if (batch.Item->IsTwoSided)
				draw(DrawPass::TransparentBack, buffers.SurfaceTarget, {&batch, 1});
			draw(DrawPass::Transparent, buffers.SurfaceTarget, {&batch, 1});
		}
		buffers.Timer.End(commands);
	}

	// --- from light to a picture ---

	nvrhi::ITexture* light = buffers.Light; // All of it, as it goes on from here.
	if (hasFocus)
	{
		buffers.Timer.Begin(commands, "DepthOfField");
		parts.Focus.Run(commands, lens, buffers.Focus, buffers.Light, buffers.Distances, buffers.LightTarget);
		buffers.Timer.End(commands);
	}
	if (hasMotionBlur)
	{
		buffers.Timer.Begin(commands, "MotionBlur");
		// The camera of this picture may have been moved to whole pixels. The one before it has to go along, or all of
		// what stands still would be smeared.
		RenderCamera eyeBefore = motion->Eye;
		eyeBefore.Position += eye.Position - view.Eye.Position;
		if (view.Eye.Lens.Height > 0)
			eyeBefore.Lens.Height *= eye.Lens.Height / view.Eye.Lens.Height;
		const mat4 clipBefore = ProjectionMatrix(eyeBefore.Lens, aspect, farthest * 1.001f) * ViewMatrix(eyeBefore);
		parts.Blur.Begin(commands, buffers.Motion, clipFromWorld, clipBefore, motion->Seconds, lens.MotionBlur);
		motionSet = parts.Blur.Resources(buffers.Motion, parts.PlacesBefore.Get());
		clear(buffers.Motion.Moved, nvrhi::Color(Shaders::NotMoved));
		draw(DrawPass::Motion, buffers.Motion.Target, moving);
		drawGround(DrawPass::TerrainMotion, buffers.Motion.Target, movingGround, nullptr, motionSet);
		light = parts.Blur.Run(commands, buffers.Motion, buffers.Light, buffers.Distances);
		buffers.Timer.End(commands);
	}
	if (isAutomatic)
	{
		buffers.Timer.Begin(commands, "Exposure");
		parts.CountLight.Run(commands,
			buffers.CountLight.Get(parts.CountLight, nvrhi::BindingSetDesc()
														 .addItem(exposurePushed)
														 .addItem(constants)
														 .addItem(BindingSetItem::Texture_SRV(0, light))
														 .addItem(BindingSetItem::Texture_SRV(1, buffers.Distances))
														 .addItem(exposureOut)
														 .addItem(countsOut)),
			exposure, groupsX, groupsY);
		parts.ChooseExposure.Run(commands,
			buffers.ChooseExposure.Get(parts.ChooseExposure,
				nvrhi::BindingSetDesc().addItem(exposurePushed).addItem(exposureOut).addItem(countsOut)),
			exposure, 1);
		buffers.Timer.End(commands);
	}
	buffers.IsNew = false;

	const bool hasBloom = effects.Bloom > 0 && isPicture;
	const auto smooth = BindingSetItem::Sampler(0, parts.Smooth);
	if (hasBloom)
	{
		buffers.Timer.Begin(commands, "Bloom");
		const auto pushed = BindingSetItem::PushConstants(0, sizeof(Shaders::BloomPush));
		const uvec2 half = glm::max(size / 2u, uvec2(1));
		const auto sizeOf = [&](uint32_t mip) { return glm::max(half >> mip, uvec2(1)); };
		const uint32_t last = buffers.BloomMips - 1;
		for (uint32_t mip = 0; mip <= last; mip++)
		{
			const uvec2 from = mip == 0 ? size : sizeOf(mip - 1), to = sizeOf(mip);
			const Shaders::BloomPush push{1.0f / vec2(from), to, mip == 0 ? 1u : 0u, 0, 0, 0};
			parts.BloomDown.Run(commands,
				buffers.BloomDownSets[mip].Get(parts.BloomDown,
					nvrhi::BindingSetDesc()
						.addItem(pushed)
						.addItem(mip == 0 ? BindingSetItem::Texture_SRV(0, light)
										  : Mip(BindingSetItem::Texture_SRV(0, buffers.BloomDown), mip - 1))
						.addItem(smooth)
						// The smallest is where the way back up begins.
						.addItem(Mip(
							BindingSetItem::Texture_UAV(0, mip == last ? buffers.BloomUp : buffers.BloomDown), mip))),
				push, GroupsOf8(to.x), GroupsOf8(to.y));
		}
		for (uint32_t mip = last; mip-- > 0;)
		{
			const uvec2 from = sizeOf(mip + 1), to = sizeOf(mip);
			const Shaders::BloomPush push{1.0f / vec2(from), to, 0, s_BloomSpread, 0, 0};
			parts.BloomUp.Run(commands,
				buffers.BloomUpSets[mip].Get(
					parts.BloomUp, nvrhi::BindingSetDesc()
									   .addItem(pushed)
									   .addItem(Mip(BindingSetItem::Texture_SRV(0, buffers.BloomUp), mip + 1))
									   .addItem(Mip(BindingSetItem::Texture_SRV(1, buffers.BloomDown), mip))
									   .addItem(smooth)
									   .addItem(Mip(BindingSetItem::Texture_UAV(0, buffers.BloomUp), mip))),
				push, GroupsOf8(to.x), GroupsOf8(to.y));
		}
		buffers.Timer.End(commands);
	}

	if (isWireframe) // In place of all light, and in the screen's own colours.
	{
		buffers.Timer.Begin(commands, "Wires");
		clear(buffers.Wires, nvrhi::Color(33 / 255.0f, 35 / 255.0f, 39 / 255.0f, 1));
		drawGround(DrawPass::TerrainWires, buffers.WireTarget, ground);
		draw(DrawPass::Wires, buffers.WireTarget, solid);
		if (const std::vector<nvrhi::DrawArguments> squares = parts.Flats.Edges(); !squares.empty())
		{
			nvrhi::GraphicsState state;
			state.setPipeline(parts.Pipeline({DrawPass::FlatWires}, buffers.WireTarget));
			state.setFramebuffer(buffers.WireTarget);
			state.addBindingSet(sceneSet).addBindingSet(parts.Assets.Textures());
			state.addBindingSet(parts.Flats.Resources(device, parts.Assets));
			state.viewport.addViewportAndScissorRect(buffers.WireTarget->getFramebufferInfo().getViewport());
			commands->setGraphicsState(state);
			for (const nvrhi::DrawArguments& some : squares)
				commands->draw(some);
			m_Statistics.DrawCalls += static_cast<uint32_t>(squares.size());
		}
		commands->resolveTexture(buffers.Toned, nvrhi::AllSubresources, buffers.Wires, nvrhi::AllSubresources);
		buffers.Timer.End(commands);
	}

	buffers.Timer.Begin(commands, "Finish");
	Shaders::FinishPush finish{};
	finish.PixelSize = frame.PixelSize;
	finish.Bloom = hasBloom ? effects.Bloom : 0;
	finish.Tone = static_cast<uint32_t>(isPicture ? effects.Tone : Tonemapper::None);
	finish.IsTargetSrgb = nvrhi::getFormatInfo(info.colorFormats[0]).isSRGB ? 1 : 0;
	finish.Dither = view.Dither ? 1 : 0;
	finish.Contrast = isPicture ? effects.Contrast : 1;
	finish.Shadows = isPicture ? effects.Shadows : 0;
	finish.Highlights = isPicture ? effects.Highlights : 0;
	finish.Saturation = isPicture ? effects.Saturation : 1;
	const auto finishPushed = BindingSetItem::PushConstants(0, sizeof(finish));
	if (!isWireframe)
		parts.Tone.Run(commands,
			buffers.Tone.Get(parts.Tone, nvrhi::BindingSetDesc()
											 .addItem(finishPushed)
											 .addItem(BindingSetItem::Texture_SRV(0, light))
											 .addItem(Mip(BindingSetItem::Texture_SRV(1, buffers.BloomUp), 0))
											 .addItem(BindingSetItem::StructuredBuffer_SRV(2, buffers.Exposure))
											 .addItem(smooth)),
			buffers.TonedTarget, finish);
	const nvrhi::BindingSetDesc last = nvrhi::BindingSetDesc()
										   .addItem(finishPushed)
										   .addItem(BindingSetItem::Texture_SRV(0, buffers.Toned))
										   .addItem(smooth);
	if (effects.AntiAliasing && isPicture)
		parts.SmoothEdges.Run(commands, buffers.SmoothEdges.Get(parts.SmoothEdges, last), target, finish);
	else
		parts.Copy.Run(commands, buffers.Copy.Get(parts.Copy, last), target, finish);
	buffers.Timer.End(commands);

	if (hasInterface)
	{
		buffers.Timer.Begin(commands, "Interface");
		parts.Interface.Draw(commands, target, parts.Assets, view.Dither);
		buffers.Timer.End(commands);
		m_Statistics.InterfaceItems = parts.Interface.Items();
		m_Statistics.DrawCalls += parts.Interface.DrawCalls();
	}

	const RenderOverlay& overlay = view.Overlay;
	const bool hasOutlines = !outlined.empty() || !parts.Flats.Outlined().empty() || !outlinedGround.empty();
	Shaders::OverlayPush push{};
	push.Outline = overlay.OutlineColor;
	push.MainOutline = overlay.MainOutlineColor;
	push.GridColor = overlay.GridColor;
	push.AxisX = overlay.AxisX;
	push.GridStep = overlay.HasGrid ? overlay.GridStep : 0;
	push.AxisZ = overlay.AxisZ;
	push.OutlineWidth = hasOutlines ? overlay.OutlineWidth : 0;
	push.IsTargetSrgb = finish.IsTargetSrgb;
	push.OutlineRun = overlay.OutlineRun;
	push.OutlineTurn = ShareOf(overlay.OutlineClock, s_OutlineTurn);
	push.GlowWidth = overlay.GlowWidth;
	push.Glow = 0.12f + 0.06f * std::cos(2 * std::numbers::pi_v<float> * ShareOf(overlay.OutlineClock, s_GlowPulse));
	push.CloudPixels = hasClouds ? buffers.Clouds.PixelsWide : 0;
	const vec4 middle = frame.ClipFromWorld * vec4(overlay.OutlineMiddle, 1);
	push.OutlineMiddle = vec2(size) * 0.5f;
	if (middle.w > 1e-4f) // Behind the eye it would be anywhere.
		push.OutlineMiddle *= vec2(1 + middle.x / middle.w, 1 - middle.y / middle.w);
	const auto overlayFrame = BindingSetItem::ConstantBuffer(0, parts.Frame);
	const auto overlayPushed = BindingSetItem::PushConstants(1, sizeof(push));
	if ((overlay.HasGrid || hasOutlines) && buffers.MakeMask(device))
	{
		buffers.Timer.Begin(commands, "Overlay");
		if (hasOutlines)
		{
			clear(buffers.Mask, nvrhi::Color(0));
			drawGround(DrawPass::TerrainMask, buffers.MaskTarget, outlinedGround, nullptr, maskSet());
			draw(DrawPass::Mask, buffers.MaskTarget, outlined);
			for (const FlatPainter::Run& run : parts.Flats.Outlined())
				drawFlat(DrawPass::FlatMask, buffers.MaskTarget, run);
		}
		nvrhi::ITexture* cloudsSeen = hasClouds ? buffers.Clouds.Seen : buffers.Mask;
		nvrhi::ITexture* cloudReaches = hasClouds ? buffers.Clouds.Reaches : buffers.Mask;
		parts.Overlay.Run(commands,
			buffers.Overlay.Get(parts.Overlay, nvrhi::BindingSetDesc()
												   .addItem(overlayFrame)
												   .addItem(overlayPushed)
												   .addItem(BindingSetItem::Texture_SRV(0, buffers.Depth))
												   .addItem(BindingSetItem::Texture_SRV(1, buffers.Mask))
												   .addItem(BindingSetItem::Texture_SRV(2, buffers.Distances))
												   .addItem(BindingSetItem::Texture_SRV(3, cloudsSeen))
												   .addItem(BindingSetItem::Texture_SRV(4, cloudReaches))),
			target, push);
		buffers.Timer.End(commands);
	}
	const auto drawInWorld =
		[&](const char* name, ScreenPass& pass, CachedBindings& bindings, GrowingBuffer& buffer, const auto& data)
	{
		if (data.empty())
			return;
		buffers.Timer.Begin(commands, name);
		buffer.Write(device, commands, data.data(), data.size());
		pass.Run(commands,
			bindings.Get(pass, nvrhi::BindingSetDesc()
								   .addItem(overlayFrame)
								   .addItem(overlayPushed)
								   .addItem(BindingSetItem::Texture_SRV(0, buffers.Depth))
								   .addItem(BindingSetItem::StructuredBuffer_SRV(1, buffer.Get()))),
			target, push, static_cast<uint32_t>(data.size() * 6));
		buffers.Timer.End(commands);
	};
	parts.FaceData.clear();
	for (const RenderFace& face : overlay.Faces)
	{
		const auto& [a, b, c, d] = face.Corners;
		parts.FaceData.push_back({face.Color, {vec4(a, face.Behind), vec4(b, 0), vec4(c, 0), vec4(d, 0)}});
	}
	parts.LineData.clear();
	for (const RenderLine& line : overlay.Lines)
		parts.LineData.push_back(
			{line.Color, line.From, line.Width > 0 ? line.Width : overlay.LineWidth, line.To, line.Behind});
	drawInWorld("Faces", parts.Faces, buffers.Faces, parts.OverlayFaces, parts.FaceData);
	drawInWorld("Lines", parts.Lines, buffers.Lines, parts.OverlayLines, parts.LineData);
	m_Statistics.Passes = buffers.Timer.Passes();
}

Result<Image> SceneRenderer::Picture(const RenderScene& scene, const RenderView& view, uvec2 size)
{
	nvrhi::IDevice* device = m_Device.Nvrhi();
	const nvrhi::TextureHandle picture = device->createTexture(nvrhi::TextureDesc()
			.setDebugName("Picture")
			.setWidth(size.x)
			.setHeight(size.y)
			.setFormat(Format::RGBA8_UNORM)
			.setIsRenderTarget(true)
			.enableAutomaticStateTracking(ResourceStates::RenderTarget));
	const std::shared_ptr<ViewBuffers> buffers = MakeBuffers();
	if (!picture || !buffers->Resize(device, size, view.Show))
		return Error{
			std::format("the graphics card does not have enough memory for an image of {} x {}", size.x, size.y)};
	const nvrhi::FramebufferHandle target =
		device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(picture));
	// How bright a scene is only shows once it was drawn; and how exactly depends on that as well.
	// Light that bounces between very many probes takes several as well, each short enough for a slow card.
	const int rounds = LookFrom(scene, view.Eye.Position).Effects.AutoExposure ? 3 : 1;
	constexpr int Most = 1000;
	for (int i = 0; i < rounds || (m_Statistics.HasUnsettledLight && i < Most); i++)
	{
		const nvrhi::CommandListHandle commands = device->createCommandList();
		commands->open();
		Render(commands, target, scene, view, *buffers);
		commands->close();
		device->executeCommandList(commands);
		if (i % s_PicturesAhead == s_PicturesAhead - 1)
		{
			device->waitForIdle();
			device->runGarbageCollection();
		}
	}
	Result<Image> image = m_Device.ReadBack(picture);
	device->runGarbageCollection();
	return image;
}

} // namespace Engine
