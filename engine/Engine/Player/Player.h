#pragma once
// Plays an exported game in a window of its own. The program `runtime` is this and a few options.
#include "Engine/Audio/Speakers.h"
#include "Engine/Player/GameWindow.h"
#include "Engine/Player/PackedGame.h"

#include <chrono>

namespace Engine
{

class Player
{
public:
	// The window is not shown before there is something in it. `isShown` = false: never, and nothing is heard. For
	// tests.
	static Result<std::unique_ptr<Player>> Open(std::unique_ptr<PackedGame> game, bool isShown);
	~Player();
	Player(const Player&) = delete;
	Player& operator=(const Player&) = delete;

	// Until the game ends itself or its window is closed.
	Result<void> Run();
	// Takes what was pressed, lets the time pass that has passed, and draws. False: it is over.
	bool Round();

	const Result<void>& Outcome() const { return m_Outcome; } // Why it is over, if the game did not end itself.

	Simulation& Game() { return m_Packed->Game(); }
	Window& Screen() { return m_Window->Screen(); }
	GraphicsDevice& Card() { return *m_Card; }

private:
	using Clock = std::chrono::steady_clock;

	Player(std::unique_ptr<PackedGame> game, bool isShown);
	Result<void> Prepare();
	void Draw(float seconds);

	bool m_IsShown;
	std::unique_ptr<PackedGame> m_Packed;
	std::unique_ptr<GraphicsDevice> m_Card;
	std::unique_ptr<SceneRenderer> m_Renderer;
	std::unique_ptr<GameWindow> m_Window;
	std::unique_ptr<Speakers> m_Speakers;
	Clock::time_point m_Last;
	uint64_t m_Scene = 0;
	Result<void> m_Outcome;
	bool m_IsInRound = false;
	bool m_KeepsAwake = false;
	bool m_HasDrawn = false;
	bool m_GoesOnUnseen = false; // Though its window is put away.
};

} // namespace Engine
