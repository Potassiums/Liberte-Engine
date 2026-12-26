#pragma once
// The window of its own that the session's game is played in, beside the editor's: as an exported game has it, but the
// game is the one that the editor steps, pauses and shows in its panels. EditorWindow opens and closes it.
#include "Editor/Session.h"
#include "Engine/Player/GameWindow.h"

namespace Engine::Editor::Ui
{

class PlayWindow
{
public:
	// The session plays a game, and has to outlive this. It opens on the screen that `beside` is on. `isVisible` false:
	// it is never shown (tests).
	static Result<std::unique_ptr<PlayWindow>> Open(Session& session, const Window& beside, bool isVisible);

	// Its game was stopped or has ended itself, whoever did that. Another one may be played by now.
	bool IsOver() const;
	// Gives the game what was pressed. While it is paused nothing reaches it, as in the viewport. Returns whether there
	// was anything.
	bool TakeInput();
	bool WantsToStop() const { return m_WantsToStop; } // The user has closed it, or pressed Esc or Alt+P.
	// As GameWindow::Draw.
	Result<bool> Draw();

	GameWindow& Contents() { return *m_Window; }

private:
	PlayWindow(Session& session, std::unique_ptr<GameWindow> window);

	Session& m_Session;
	std::unique_ptr<GameWindow> m_Window;
	uint64_t m_Game = 0; // The number of its world.
	double m_LastDrawn = 0;
	bool m_WantsToStop = false;
};

} // namespace Engine::Editor::Ui
