#pragma once
// Beams of light in the air: of the sun through windows and between trees, of lamps, and of what thick clouds let
// through.
#include "Engine/Render/AtmosphereMaps.h"
#include "Engine/Render/CloudPainter.h"
#include "Engine/Render/Passes.h"
#include "Engine/Render/Shaders/SharedTypes.hlsli"

#include <vector>

namespace Engine
{

class LightShafts
{
public:
	// The nearest lamps come first, and no more of them than this have beams.
	static constexpr size_t MostLights = 32;
	struct Pictures // Of one view, in half its size. There are none as long as nothing in it has beams.
	{
		nvrhi::TextureHandle Seen, Even, Reaches;
		CachedBindings SeeSet, BlurSet, LaySet;

		// For a view of this size. False: the card has no room for them.
		bool Make(nvrhi::IDevice* device, uvec2 viewSize);
	};
	struct View // What a picture was drawn with so far.
	{
		nvrhi::IBuffer* Frame;
		nvrhi::IBuffer* Lights;
		nvrhi::IBuffer* ShadowViews;
		nvrhi::IBuffer* Exposure;
		nvrhi::ITexture* SunShadows;
		nvrhi::ITexture* LampShadows;
		nvrhi::ITexture* Distances;
		nvrhi::ISampler* Compare; // For its shadows.
		const CloudPainter::Pictures* Clouds = nullptr;
		float ShadowsInHaze = 0; // How clearly those of thick clouds are to be seen. Needs Clouds.
		bool IsMoon = false;     // It is the moon that shines through them.
	};

	Result<void> Create(nvrhi::IDevice* device);
	// Which lights have beams in the picture that is drawn next.
	void Begin() { m_Lights.clear(); }
	// `light`: which one it is of all that the card is given. `strength`: how clearly it is to be seen in the air.
	// `reach`: how far away along the view there are shadows of a sun; 0: it is a lamp.
	void Add(uint32_t light, float strength, float reach = 0);
	bool HasAny() const { return !m_Lights.empty(); }
	void Draw(nvrhi::ICommandList* commands, Pictures& pictures, const View& view, const AtmosphereMaps& air,
		const CloudPainter& clouds, nvrhi::IFramebuffer* target); // Over what is in `target`.

private:
	nvrhi::IDevice* m_Device = nullptr;
	ComputePass m_See, m_Blur;
	ScreenPass m_Lay;
	nvrhi::TextureHandle m_NoPicture;
	std::vector<Shaders::ShaftLight> m_Lights;
	GrowingBuffer m_LightBuffer{"ShaftLights", sizeof(Shaders::ShaftLight)};
};

} // namespace Engine
