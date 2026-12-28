#include "Engine/Player/GameWindow.h"

#include <utility>

namespace Engine
{

GameWindow::GameWindow(std::unique_ptr<Window> window, GraphicsDevice& card, SceneRenderer& renderer, bool isShown)
	: m_Card(card),
	  m_IsShown(isShown),
	  m_Window(std::move(window)),
	  m_Picture(renderer),
	  m_Commands(card.Nvrhi()->createCommandList())
{
}

Result<std::unique_ptr<GameWindow>> GameWindow::Open(
	const GameWindowDesc& desc, GraphicsDevice& card, SceneRenderer& renderer, Simulation& game)
{
	const WindowSettings& settings = desc.Settings;
	Result<std::unique_ptr<Window>> window = Window::Create({.Title = desc.Title,
		.Width = static_cast<uint32_t>(settings.Width),
		.Height = static_cast<uint32_t>(settings.Height),
		.Visible = false,
		.Resizable = settings.IsResizable,
		.IsScaled = true});
	if (!window)
		return window.GetError();
	std::unique_ptr<GameWindow> made(new GameWindow(window.Take(), card, renderer, desc.IsShown));
	if (desc.IsShown || desc.Beside)
		made->m_Window->PutInMiddle(desc.Beside);
	if (desc.IsShown && settings.IsFullScreen)
		made->m_Window->SetFullScreen(true);
	Result<std::unique_ptr<Swapchain>> swapchain =
		Swapchain::Create(card, *made->m_Window, {.VerticalSync = settings.VerticalSync, .TakesLight = false});
	if (!swapchain)
		return swapchain.GetError();
	made->m_Swapchain = swapchain.Take();
	game.Interface().SetPixels(vec2(made->m_Window->PixelSize()));
	// The first picture reads all that is in it, which may take a while. Nobody is to watch an empty window.
	for (int i = 0; i < 2; i++)
		if (const Result<bool> drawn = made->Draw(game, 0, 1); !drawn)
			return drawn.GetError();
	return made;
}

void GameWindow::Show()
{
	if (m_IsShown)
		m_Window->Show();
}

bool GameWindow::IsMinimized() const
{
	const uvec2 size = m_Window->PixelSize();
	return size.x == 0 || size.y == 0;
}

bool GameWindow::TakeInput(Simulation& game, const std::function<bool(const InputEvent& event)>& keeps)
{
	const std::vector<InputEvent> events = m_Window->TakeEvents();
	if (m_IsShown) // One that is never shown never has the focus, and a test may have connected some that are made up.
	{
		game.SetGamepads(m_Window->Gamepads());
		game.Interface().UseClipboard(Window::SystemClipboard());
	}
	const bool hasFocus = m_Window->IsFocused(), hadFocus = std::exchange(m_HadFocus, hasFocus);
	if (hadFocus && !hasFocus)
		game.ReleaseInput();
	if (!IsMinimized())
		game.Interface().SetPixels(vec2(m_Window->PixelSize()));
	for (const InputEvent& event : events)
	{
		// The right one is AltGr on many keyboards, which writes letters.
		if (event.Control == InputControl::LeftAlt || event.Control == InputControl::RightAlt)
			m_IsAltDown = event.Value > 0 &&
						  (event.Control == InputControl::LeftAlt || game.Interface().Focused() == Entity::None);
		// As in most games. It never reaches the game, which may have something else for Enter.
		if (event.Control == InputControl::Enter && (event.Value > 0 ? m_IsAltDown : m_IsEnterTaken))
		{
			m_IsEnterTaken = event.Value > 0;
			if (m_IsEnterTaken)
				m_Window->SetFullScreen(!m_Window->IsFullScreen());
		}
		else if (!keeps || !keeps(event))
			game.Push(event);
	}
	return !events.empty() || hadFocus != hasFocus;
}

void GameWindow::FollowPointer(Simulation& game, bool isWaiting)
{
	// The system moves the pointer of a window that holds it, also of one that nobody sees.
	const bool isHeld = m_IsShown && !isWaiting && m_Window->IsFocused() && game.HoldsPointer();
	m_Window->ShowTextPointer(m_IsShown && !isHeld && !isWaiting && game.Interface().IsOverText());
	if (std::exchange(m_IsPointerHeld, isHeld) == isHeld)
		return;
	m_Window->HoldPointer(isHeld);
	game.Interface().HidePointer(isHeld);
	if (!isHeld) // It appears somewhere else than where the game has seen it last.
		game.Push({.Control = InputControl::Count, .Value = 0, .Pointer = m_Window->Pointer()});
}

Result<bool> GameWindow::Draw(Simulation& game, float seconds, double share)
{
	if (IsMinimized()) // The swapchain would wait for the card each time it finds that out.
		return false;
	nvrhi::IFramebuffer* const target = m_Swapchain->Begin();
	if (!target && m_Swapchain->IsLost())
		return Error{"The graphics driver has stopped"};
	if (!target)
		return false;
	m_Commands->open();
	m_Picture.Draw(m_Commands, target, game, seconds, share);
	m_Commands->close();
	m_Card.Nvrhi()->executeCommandList(m_Commands);
	if (m_Look)
		m_Look(target->getDesc().colorAttachments[0].texture);
	m_Swapchain->Present();
	return true;
}

} // namespace Engine
