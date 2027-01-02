#pragma once
// Thick clouds: those of an atmosphere, and those that somebody has put somewhere. What the first are looked up in is
// the same for every view and goes along with the wind, so it is made anew only when the clouds themselves or their
// light have changed.
#include <array>
#include <optional>
#include <vector>

#include "Engine/Math/Math.h"
#include "Engine/Render/AtmosphereMaps.h"
#include "Engine/Render/Passes.h"
#include "Engine/Render/PlacedClouds.h"
#include "Engine/Render/Shaders/SharedTypes.hlsli"

namespace Engine
{

class CloudPainter
{
public:
	struct Pictures // Of one view.
	{
		nvrhi::TextureHandle Seen, Reaches; // Reaches: g_ReachOut of Shaders/CloudView.hlsl.
		uint32_t PixelsWide = 2;            // Of the view, for each of these.
		CachedBindings SeeSet, SeeApartSet, SeeAmongSet, SeePlacedSet, LaySet, LayAmongSet;

		// `size`: of the view. False: the card has no room for it.
		bool Make(nvrhi::IDevice* device, uvec2 size, uint32_t pixelsWide);
	};

	struct View // What a picture was drawn with so far.
	{
		nvrhi::IBuffer* Frame; // With Shaders::FrameConstants.
		nvrhi::IBuffer* Exposure;
		nvrhi::ITexture* Distances;
		nvrhi::ITexture* SkyDiffuse; // What shines on clouds without an atmosphere, beside the sun.
		float EyeHeight;
		bool HasSky; // Those of the sky are to be seen as well.
		bool HasAir; // There is an atmosphere.
	};

	Result<void> Create(nvrhi::IDevice* device);
	// `sky`: the clouds of the sky, if there are any, and what shines on all clouds. `eye`: of the view that comes
	// next.
	void Update(nvrhi::ICommandList* commands, const Shaders::CloudSky& sky, const RenderScene& scene, vec3 eye);
	bool HasAny() const { return m_HasAny; } // In the sky.
	const PlacedClouds& Placed() const { return m_Placed; }
	// Whether any of those that somebody has put somewhere is in the picture that comes next.
	bool LookForPlaced(const Shaders::FrameConstants& frame);
	// `sun`: the one of all suns that shines through them. Below 0: none does. Where one casts no shadows, those of the
	// sky still make the day dull, but none that somebody has put somewhere is seen on the ground.
	void ShareShadow(nvrhi::ICommandList* commands, int sun, bool castsShadows);
	// Over the sky as light, in the first mip of a cube.
	void LayOverCube(nvrhi::ICommandList* commands, const AtmosphereMaps& air, nvrhi::ITexture* cube);
	uint64_t Version() const { return m_Version; } // Another number whenever that is another light.
	// Another number whenever those of the sky cast other shadows, or have moved far.
	uint64_t Hash() const;

	// Over what is in `light`.
	void Draw(nvrhi::ICommandList* commands, Pictures& pictures, const View& view, const AtmosphereMaps& air,
		nvrhi::IFramebuffer* light);
	// What Shaders/CloudShadow.hlsli and Shaders/PlacedShadow.hlsli need, with these numbers. The last ones need three.
	void AddShadow(nvrhi::BindingSetDesc& desc, uint32_t constants, uint32_t picture, uint32_t placed) const;
	void AddLayer(nvrhi::BindingSetDesc& desc) const; // Shaders/RayMirrors.hlsl.
	// What was seen of them, for what is drawn after them. Null: nothing was. Shaders/Lighting.hlsli.
	void AddSeen(nvrhi::BindingSetDesc& desc, const Pictures* pictures) const;
	nvrhi::ISampler* Wrap() const { return m_Wrap; }

private:
	bool MakeShapes(nvrhi::ICommandList* commands);
	bool MakeMaps(nvrhi::ICommandList* commands);
	void UpdateSky(nvrhi::ICommandList* commands);
	void SpreadOut(nvrhi::ICommandList* commands, uint32_t layer); // Its clouds over their map.
	nvrhi::BindingSetDesc Look(nvrhi::IBuffer* sky) const;         // What a view looks clouds up in.
	// The layer that every ray from such a height meets before the other one. None: they reach into each other.
	std::optional<uint32_t> NearestFrom(float height) const;

	nvrhi::IDevice* m_Device = nullptr;
	ComputePass m_Count, m_Sum, m_MakeMap, m_MakeShapes, m_MakeCoarse, m_MakeLight, m_MakeShadow, m_MakeCube, m_See,
		m_SeeApart, m_SeeAmong, m_SeePlaced;
	ScreenPass m_Lay, m_LayAmong;
	nvrhi::SamplerHandle m_Wrap, m_WrapAcross;
	nvrhi::BufferHandle m_Sky, m_CalmSky, m_ShadowBuffer, m_Bins;
	nvrhi::TextureHandle m_Maps, m_Shapes, m_Coarse, m_Light, m_Shadows;
	nvrhi::TextureHandle m_NoPicture, m_NoPictures, m_NoVolume; // To bind as long as there are no clouds.
	CachedBindings m_CountSet, m_SumSet, m_MapSet, m_CoarseSet, m_LightSet, m_ShadowSet, m_CubeSet;
	Shaders::CloudSky m_Now{}, m_Calm{};
	bool m_IsWritten = false; // The buffer has what m_Now says.
	bool m_HasAny = false;
	std::array<std::optional<uvec2>, Shaders::CloudLayers>
		m_SpreadAs; // The pattern and the cells that a map is made for.
	std::optional<Shaders::CloudShadow> m_Shared;
	uint64_t m_Version = 0;
	PlacedClouds m_Placed;
	std::vector<uvec4> m_Tiles; // Which of them are seen where in the next picture.
	GrowingBuffer m_TileBuffer{"PlacedTiles", sizeof(uvec4)};
};

} // namespace Engine
