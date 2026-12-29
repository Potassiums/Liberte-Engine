#pragma once
// Blurs what moves while a picture is taken: everything, when the camera does, and whatever moves by itself.
#include "Engine/Math/Math.h"
#include "Engine/Render/Passes.h"
#include "Engine/Render/Shaders/SharedTypes.hlsli"

namespace Engine
{

class MotionBlur
{
public:
	struct Pictures // Of one view. There are none as long as its camera blurs nothing.
	{
		uint32_t TileSize = 0;
		nvrhi::TextureHandle Depth, Moved, Ways, Tiles, Longest, Blurred;
		nvrhi::FramebufferHandle Target; // Moved, over the depth of the view.
		CachedBindings DrawSet, WaySet, TileSet, SpreadSet, BlurSet;

		// For a view with this depth. False: the card has no room for them.
		bool Make(nvrhi::IDevice* device, const nvrhi::TextureHandle& depth);
	};

	Result<void> Create(nvrhi::IDevice* device);
	// `clipBefore`: from the world to the picture as it was `seconds` earlier.
	void Begin(nvrhi::ICommandList* commands, Pictures& pictures, const mat4& clipFromWorld, const mat4& clipBefore,
		double seconds, float amount);
	// What draws into Moved needs, beside the scene. `before`: where each instance was, as JointMatrix.
	nvrhi::IBindingLayout* Layout() const { return m_Layout; }
	nvrhi::IBindingSet* Resources(Pictures& pictures, nvrhi::IBuffer* before);
	// Gives what `light` has become. That itself stays as it is.
	nvrhi::ITexture* Run(
		nvrhi::ICommandList* commands, Pictures& pictures, nvrhi::ITexture* light, nvrhi::ITexture* distances);

private:
	nvrhi::IDevice* m_Device = nullptr;
	ComputePass m_Way, m_Tile, m_Spread, m_Blur;
	nvrhi::BindingLayoutHandle m_Layout;
	nvrhi::BufferHandle m_Constants;
};

} // namespace Engine
