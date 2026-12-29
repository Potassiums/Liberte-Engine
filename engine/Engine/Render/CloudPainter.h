#pragma once
// The thick clouds of an atmosphere. What they are looked up in is the same for every view and goes along with the
// wind, so it is made anew only when the clouds themselves or their light have changed.
#include <array>
#include <optional>

#include "Engine/Math/Math.h"
#include "Engine/Render/AtmosphereMaps.h"
#include "Engine/Render/Passes.h"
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
		CachedBindings SeeSet, SeeApartSet, LaySet;

		// `size`: of the view. False: the card has no room for it.
		bool Make(nvrhi::IDevice* device, uvec2 size, uint32_t pixelsWide);
	};

	Result<void> Create(nvrhi::IDevice* device);
	void Update(nvrhi::ICommandList* commands, const Shaders::CloudSky& clouds);
	bool HasAny() const { return m_HasAny; }
	// `sun`: the one of all suns that shines through them. Below 0: none does.
	void ShareShadow(nvrhi::ICommandList* commands, int sun);
	// Over the sky as light, in the first mip of a cube.
	void LayOverCube(nvrhi::ICommandList* commands, const AtmosphereMaps& air, nvrhi::ITexture* cube);
	uint64_t Version() const { return m_Version; } // Another number whenever that is another light.
	uint64_t Hash() const; // Another number whenever they cast other shadows, or have moved far.

	// Over what is in `light`. `frame`: a buffer with Shaders::FrameConstants.
	void Draw(nvrhi::ICommandList* commands, Pictures& pictures, const AtmosphereMaps& air, float eyeHeight,
		nvrhi::IBuffer* frame, nvrhi::ITexture* distances, nvrhi::IBuffer* exposure, nvrhi::IFramebuffer* light);
	// What Shaders/CloudShadow.hlsli needs, with these numbers.
	void AddShadow(nvrhi::BindingSetDesc& desc, uint32_t constants, uint32_t picture) const;
	void AddLayer(nvrhi::BindingSetDesc& desc) const; // Shaders/RayMirrors.hlsl.
	nvrhi::ISampler* Wrap() const { return m_Wrap; }

private:
	bool MakeMaps(nvrhi::ICommandList* commands);
	void SpreadOut(nvrhi::ICommandList* commands, uint32_t layer); // Its clouds over their map.
	nvrhi::BindingSetDesc Look(nvrhi::IBuffer* sky) const;         // What a view looks clouds up in.
	// The layer that every ray from such a height meets before the other one. None: they reach into each other.
	std::optional<uint32_t> NearestFrom(float height) const;

	nvrhi::IDevice* m_Device = nullptr;
	ComputePass m_Count, m_Sum, m_MakeMap, m_MakeShapes, m_MakeCoarse, m_MakeLight, m_MakeShadow, m_MakeCube, m_See,
		m_SeeApart;
	ScreenPass m_Lay;
	nvrhi::SamplerHandle m_Wrap, m_WrapAcross;
	nvrhi::BufferHandle m_Sky, m_CalmSky, m_ShadowBuffer, m_Bins;
	nvrhi::TextureHandle m_Maps, m_Shapes, m_Coarse, m_Light, m_Shadows;
	nvrhi::TextureHandle m_NoPictures, m_NoVolume; // To bind as long as there are no clouds.
	CachedBindings m_CountSet, m_SumSet, m_MapSet, m_CoarseSet, m_LightSet, m_ShadowSet, m_CubeSet;
	Shaders::CloudSky m_Now{}, m_Calm{};
	bool m_IsWritten = false; // The buffer has what m_Now says.
	bool m_HasAny = false;
	std::array<std::optional<uvec2>, Shaders::CloudLayers>
		m_SpreadAs; // The pattern and the cells that a map is made for.
	std::optional<Shaders::CloudShadow> m_Shared;
	uint64_t m_Version = 0;
};

} // namespace Engine
