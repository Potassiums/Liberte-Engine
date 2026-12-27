#pragma once
// Computes the light of one box for a file, a little with each step, so that nobody has to wait for it.
#include "Engine/Render/BakedLight.h"
#include "Engine/Render/ProbeLight.h"
#include "Engine/Render/SceneRenderer.h"
#include "Engine/World/World.h"

namespace Engine
{

class LightBaker
{
public:
	// From the world as it is now: what becomes of it afterwards changes nothing. But when a material, a texture or a
	// mesh changes it begins again. `volume` has a GlobalIllumination.
	static Result<std::unique_ptr<LightBaker>> Begin(
		GraphicsDevice& device, SceneRenderer& renderer, const World& world, EntityId volume);

	// Does the next step, once the card is done with the last one. True: that was all.
	Result<bool> Step();
	float Share() const { return m_Bake.Share(); } // Of what there is to do, 0 to 1.
	BakedLight Take() { return std::move(m_Light); }

private:
	LightBaker(GraphicsDevice& device, SceneRenderer& renderer, const World& world, EntityId volume);

	GraphicsDevice& m_Device;
	SceneRenderer& m_Renderer;
	std::unique_ptr<World> m_World;
	RenderScene m_Scene;
	std::shared_ptr<ViewBuffers> m_Buffers;
	nvrhi::TextureHandle m_Picture;
	nvrhi::FramebufferHandle m_Target;
	nvrhi::EventQueryHandle m_Done;
	bool m_IsWaiting = false;
	ProbeBake m_Bake;
	BakedLight m_Light;
};

} // namespace Engine
