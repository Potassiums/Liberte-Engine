#pragma once
// The editor's window on the desktop: brings what the user does to the interface and to the game, and puts the
// interface on the screen. It draws only when there may be something new to see. A game that is played in a window of
// its own gets that from here, and is drawn in the same rounds.
#include "Editor/Window/Interface.h"
#include "Editor/Window/PlayWindow.h"
#include "Editor/Window/Shell.h"
#include "Editor/Window/TitleRow.h"
#include "Editor/Window/WindowPainter.h"

namespace Engine::Editor::Ui
{

class EditorWindow
{
public:
	// The session has to outlive it. If it has opened its graphics card, that was after AllowWindows. `isVisible`
	// false: it exists, but is never shown (tests).
	static Result<std::unique_ptr<EditorWindow>> Open(Session& session, bool isVisible = true);
	~EditorWindow();
	EditorWindow(const EditorWindow&) = delete;
	EditorWindow& operator=(const EditorWindow&) = delete;

	// Until the user or somebody else has the editor quit. `work` is what the program does besides, many times a
	// second, also while the window is being moved. It returns whether it did anything that may be seen.
	void Run(std::function<bool()> work);
	// One time through all of it, without waiting for the user.
	void Round();
	bool HasEnded() const { return m_Shell.HasEnded() || m_Session.WantsToQuit(); }

	Shell& Contents() { return m_Shell; }
	PlayWindow* Play() { return m_Play.get(); } // Null: no game is played in a window of its own.
	GLFWwindow* Native() const { return m_Window->Native(); }

private:
	EditorWindow(Session& session, std::unique_ptr<Window> window);
	Result<void> Prepare();
	void GoOn();
	void TakeInput();
	void TakePlayInput();
	bool Draw();
	bool DrawPlay();
	void ChooseWhoWaits();
	void FollowPlay();
	void FollowWishes();
	void HoldPointer(bool isHeld);
	void SavePreferences();

	Session& m_Session;
	std::unique_ptr<Window> m_Window;
	Interface m_Interface;
	Shell m_Shell;
	std::unique_ptr<WindowPainter> m_Painter;
	std::unique_ptr<TitleRow> m_Title;
	std::unique_ptr<PlayWindow> m_Play;

	std::function<bool()> m_Work;
	void (*m_PointerMoved)(GLFWwindow*, double, double) = nullptr; // What the Window does then.
	void (*m_PointerMovedOverInterface)(GLFWwindow*, double, double) = nullptr;
	std::string m_TitleText;
	bool m_IsVisible = false;
	bool m_IsInRound = false;
	bool m_IsHeldUp = false;     // By the system, which has called this round out of its own work.
	bool m_DoesPlayWait = false; // For the screen, and not the editor's own window.
	bool m_IsStirred = true;     // Something happened that may change what is seen.
	bool m_HasDrawn = false;     // In the last round, which then has waited for the screen.
	bool m_IsPointerHeld = false;
	double m_DrawUntil = 0, m_LastDrawn = -1, m_LastSaved = 0;
	bool m_CanSave = true; // The user's settings, the last time it was tried.
};

} // namespace Engine::Editor::Ui
