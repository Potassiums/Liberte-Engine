#include "Engine/Player/Player.h"

#include "Engine/Core/Log.h"

#include <algorithm>
#include <utility>

namespace Engine
{

Player::Player(std::unique_ptr<PackedGame> game, bool isShown)
	: m_IsShown(isShown),
	  m_Packed(std::move(game))
{
}

Player::~Player() = default;

Result<std::unique_ptr<Player>> Player::Open(std::unique_ptr<PackedGame> game, bool isShown)
{
	std::unique_ptr<Player> player(new Player(std::move(game), isShown));
	if (const Result<void> good = player->Prepare(); !good)
		return good.GetError();
	return player;
}

Result<void> Player::Prepare()
{
	const WindowSettings& settings = m_Packed->Settings().Window;
	const Result<std::vector<std::string>> extensions = Window::RequiredExtensions();
	if (!extensions)
		return extensions.GetError();
	Result<std::unique_ptr<Window>> window = Window::Create({.Title = m_Packed->Settings().Name,
		.Width = static_cast<uint32_t>(settings.Width),
		.Height = static_cast<uint32_t>(settings.Height),
		.Visible = false,
		.Resizable = settings.IsResizable,
		.IsScaled = true});
	if (!window)
		return window.GetError();
	m_Window = window.Take();
	if (m_IsShown)
		m_Window->PutInMiddle();
	if (m_IsShown && settings.IsFullScreen)
		m_Window->SetFullScreen(true);

#ifdef NDEBUG
	constexpr bool isChecked = false;
#else
	constexpr bool isChecked = true;
#endif
	Result<std::unique_ptr<GraphicsDevice>> card =
		GraphicsDevice::Create({.Adapter = "", .Validation = isChecked, .SurfaceExtensions = *extensions});
	if (!card)
		return card.GetError();
	m_Card = card.Take();
	Result<std::unique_ptr<Swapchain>> swapchain =
		Swapchain::Create(*m_Card, *m_Window, {.VerticalSync = settings.VerticalSync, .TakesLight = false});
	if (!swapchain)
		return swapchain.GetError();
	m_Swapchain = swapchain.Take();
	Result<std::unique_ptr<SceneRenderer>> renderer = SceneRenderer::Create(*m_Card, m_Packed->Assets());
	if (!renderer)
		return renderer.GetError();
	m_Renderer = renderer.Take();
	m_Picture = std::make_unique<GamePicture>(*m_Renderer);
	m_Commands = m_Card->Nvrhi()->createCommandList();

	m_Window->WhenHeldUp([this] { Round(); });
	Game().Interface().SetPixels(vec2(m_Window->PixelSize()));
	// The first picture reads all that is in it, which may take a while. Nobody is to watch an empty window.
	for (int i = 0; i < 2 && m_Outcome; i++)
		m_Outcome = Draw(0);
	return m_Outcome;
}

Result<void> Player::Run()
{
	if (m_IsShown)
	{
		m_Speakers = std::make_unique<Speakers>();
		m_Speakers->Play(Game().Audio().Mixer());
		m_Window->Show();
	}
	m_Last = Clock::now(); // The time before that is not the game's.
	do
	{
		if (m_HasDrawn)
		{
			m_Swapchain->WaitForScreen();
			Window::PollEvents();
		}
		else
			Window::WaitEvents(0.05);
	} while (Round());
	return m_Outcome;
}

bool Player::Round()
{
	Simulation& game = Game();
	const bool isOver = !m_Outcome || game.WantsToQuit() || m_Window->ShouldClose();
	if (m_IsInRound || isOver) // While the system holds the program up it calls this out of a round.
		return !isOver;
	m_IsInRound = true;
	const uvec2 size = m_Window->PixelSize();
	const bool isMinimized = size.x == 0 || size.y == 0;
	TakeInput();
	m_Packed->Poll();
	const Clock::time_point now = Clock::now();
	const double seconds = std::chrono::duration<double>(now - m_Last).count();
	m_Last = now;
	// Nobody sees or hears a game whose window is put away, so it waits.
	game.Audio().Mixer()->SetHeld(isMinimized);
	if (m_IsShown && std::exchange(m_KeepsAwake, !isMinimized) == isMinimized)
		Window::KeepAwake(!isMinimized);
	m_HasDrawn = false;
	if (!isMinimized)
	{
		game.Advance(seconds);
		FollowPointer();
		m_Outcome = Draw(static_cast<float>(std::min(seconds, 0.25)));
	}
	if (m_Speakers)
		m_Speakers->Update();
	m_IsInRound = false;
	return m_Outcome && !game.WantsToQuit() && !m_Window->ShouldClose();
}

void Player::TakeInput()
{
	Simulation& game = Game();
	const std::vector<InputEvent> events = m_Window->TakeEvents();
	if (m_IsShown) // One that is never shown never has the focus, and a test may have connected some that are made up.
		game.SetGamepads(m_Window->Gamepads());
	const bool hasFocus = m_Window->IsFocused();
	if (std::exchange(m_HadFocus, hasFocus) && !hasFocus)
		game.ReleaseInput();
	if (const uvec2 size = m_Window->PixelSize(); size.x > 0 && size.y > 0)
		game.Interface().SetPixels(vec2(size));
	for (const InputEvent& event : events)
	{
		if (event.Control == InputControl::LeftAlt || event.Control == InputControl::RightAlt)
			m_IsAltDown = event.Value > 0;
		// As in most games. It never reaches the game, which may have something else for Enter.
		if (event.Control == InputControl::Enter && (event.Value > 0 ? m_IsAltDown : m_IsEnterTaken))
		{
			m_IsEnterTaken = event.Value > 0;
			if (m_IsEnterTaken)
				m_Window->SetFullScreen(!m_Window->IsFullScreen());
			continue;
		}
		game.Push(event);
	}
}

void Player::FollowPointer()
{
	const bool isHeld = m_IsShown && m_Window->IsFocused() && Game().HoldsPointer();
	if (std::exchange(m_IsPointerHeld, isHeld) == isHeld)
		return;
	m_Window->HoldPointer(isHeld);
	if (!isHeld) // It appears somewhere else than where the game has seen it last.
		Game().Push({.Control = InputControl::Count, .Value = 0, .Pointer = m_Window->Pointer()});
}

Result<void> Player::Draw(float seconds)
{
	nvrhi::IFramebuffer* const target = m_Swapchain->Begin();
	if (!target && m_Swapchain->IsLost())
		return Error{"The graphics driver has stopped"};
	if (!target)
		return {};
	m_Commands->open();
	m_Picture->Draw(m_Commands, target, Game(), seconds, Game().ShareOfStep());
	m_Commands->close();
	m_Card->Nvrhi()->executeCommandList(m_Commands);
	m_Swapchain->Present();
	m_HasDrawn = true;
	// What a new scene needs is read while it is drawn first. The game is not to make up for that time.
	if (std::exchange(m_Scene, Game().Scripts().ScenesBegun()) != Game().Scripts().ScenesBegun())
		m_Last = Clock::now();
	return {};
}

} // namespace Engine
