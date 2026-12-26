#pragma once
// Draws a game as its player sees it: what its camera sees, and its interface over that.
#include "Engine/Game/Simulation.h"
#include "Engine/Render/BetweenSteps.h"
#include "Engine/Render/SceneRenderer.h"

namespace Engine
{

class GamePicture
{
public:
	explicit GamePicture(SceneRenderer& renderer);

	// Over the whole target. `seconds`: since the last picture. `share`: as Simulation::ShareOfStep, or 1 for the game
	// just as it is after its last step. Without a camera the interface stands on black.
	void Draw(
		nvrhi::ICommandList* commands, nvrhi::IFramebuffer* target, Simulation& game, float seconds, double share);
	// A single one, for a file, mostly of the game as it is.
	Result<Image> Take(GraphicsDevice& card, Simulation& game, uvec2 size, double share = 1);

private:
	SceneRenderer& m_Renderer;
	std::shared_ptr<ViewBuffers> m_Buffers;
	RenderScene m_Scene; // Used again for every picture.
	BetweenSteps m_Steps;
	uint64_t m_SceneNumber = ~0ull;
	int m_FreshPictures = 0; // How many have been drawn of this scene, as far as it matters.
	bool m_HasWarned = false;
};

} // namespace Engine
