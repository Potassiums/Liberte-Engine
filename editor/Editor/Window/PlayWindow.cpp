#include "Editor/Window/PlayWindow.h"

#include "Engine/Assets/Texture.h"
#include "Engine/Core/Log.h"
#include "Engine/Core/Product.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <utility>

namespace Engine::Editor::Ui
{

PlayWindow::PlayWindow(Session& session, std::unique_ptr<GameWindow> window)
	: m_Session(session),
	  m_Window(std::move(window)),
	  m_Game(session.Game()->Content().Number()),
	  m_LastDrawn(glfwGetTime())
{
}

Result<std::unique_ptr<PlayWindow>> PlayWindow::Open(Session& session, const Window& beside, bool isVisible)
{
	const Result<GraphicsDevice*> card = session.Card();
	if (!card)
		return card.GetError();
	// The editor's own: another one would compile all shaders again, and have every texture on the card twice.
	const Result<SceneRenderer*> renderer = session.Renderer();
	if (!renderer)
		return renderer.GetError();
	GameWindowDesc desc{.Title = ProductName, .IsShown = isVisible, .Beside = &beside};
	if (const ProjectSettings* const project = session.Project())
	{
		desc.Title = project->Name;
		desc.Settings = project->Window;
	}
	desc.Settings.VerticalSync = true; // EditorWindow says which of the two windows waits for the screen.
	Result<std::unique_ptr<GameWindow>> window = GameWindow::Open(desc, **card, **renderer, *session.Game());
	if (!window)
		return window.GetError();
	if (const AssetId icon = desc.Settings.Icon)
	{
		const Result<std::shared_ptr<const Texture>> texture = session.Assets().Load<Texture>(icon);
		if (!texture)
			Log::Warning("Play", "The icon of the game's window could not be set. {}", texture.GetError().Describe());
		else if (!(*texture)->IsHdr()) // Exporting the game says that no icon can show such a one.
			(*window)->Screen().SetIcon((*texture)->Picture);
	}
	(*window)->Show();
	return std::unique_ptr<PlayWindow>(new PlayWindow(session, window.Take()));
}

bool PlayWindow::IsOver() const
{
	return !m_Session.Game() || m_Session.Game()->Content().Number() != m_Game;
}

bool PlayWindow::TakeInput()
{
	if (IsOver())
		return false;
	Simulation& game = *m_Session.Game();
	const bool isPaused = m_Session.IsPaused();
	const auto keeps = [&](const InputEvent& event)
	{
		if (event.Value == 0) // What is let go of during a pause must not be held for ever after it.
			return isPaused && event.Control == InputControl::Count;
		const bool stops = event.Control == InputControl::Escape
							   ? isPaused || !game.TakesEscape()
							   : event.Control == InputControl::P && m_Window->IsAltDown();
		m_WantsToStop |= stops;
		return stops || isPaused;
	};
	const bool wasUsed = m_Window->TakeInput(game, keeps);
	m_WantsToStop |= m_Window->Screen().ShouldClose();
	return wasUsed || m_WantsToStop;
}

Result<bool> PlayWindow::Draw()
{
	if (IsOver())
		return false;
	Simulation& game = *m_Session.Game();
	const bool isPaused = m_Session.IsPaused();
	m_Window->FollowPointer(game, isPaused);
	const double now = glfwGetTime(), seconds = std::min(now - std::exchange(m_LastDrawn, now), 0.25);
	return m_Window->Draw(game, static_cast<float>(seconds), isPaused ? 1 : game.ShareOfStep());
}

} // namespace Engine::Editor::Ui
