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
	const Result<std::vector<std::string>> extensions = Window::RequiredExtensions();
	if (!extensions)
		return extensions.GetError();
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
	Result<std::unique_ptr<SceneRenderer>> renderer = SceneRenderer::Create(*m_Card, m_Packed->Assets());
	if (!renderer)
		return renderer.GetError();
	m_Renderer = renderer.Take();
	const ProjectSettings& settings = m_Packed->Settings();
	Result<std::unique_ptr<GameWindow>> window = GameWindow::Open(
		{.Title = settings.Name, .Settings = settings.Window, .IsShown = m_IsShown}, *m_Card, *m_Renderer, Game());
	if (!window)
		return window.GetError();
	m_Window = window.Take();
	Screen().WhenHeldUp([this] { Round(); });
	m_Scene = Game().Scripts().ScenesBegun();
	m_Last = Clock::now();
	return {};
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
			m_Window->Pictures().WaitForScreen();
			Window::PollEvents();
		}
		else
			Window::WaitEvents(m_GoesOnUnseen ? 0.01 : 0.05);
	} while (Round());
	return m_Outcome;
}

bool Player::Round()
{
	Simulation& game = Game();
	const bool isOver = !m_Outcome || game.WantsToQuit() || Screen().ShouldClose();
	if (m_IsInRound || isOver) // While the system holds the program up it calls this out of a round.
		return !isOver;
	m_IsInRound = true;
	const bool isMinimized = m_Window->IsMinimized();
	m_Window->TakeInput(game);
	m_Packed->Poll();
	const Clock::time_point now = Clock::now();
	const double seconds = std::chrono::duration<double>(now - m_Last).count();
	m_Last = now;
	// Nobody sees or hears a game whose window is put away, so it waits. One that others play in cannot: everybody
	// would wait with it, and take it for lost.
	m_GoesOnUnseen = isMinimized && game.Network().IsUsed();
	const bool isWaiting = isMinimized && !m_GoesOnUnseen;
	game.Audio().Mixer()->SetHeld(isWaiting);
	if (m_IsShown && std::exchange(m_KeepsAwake, !isMinimized) == isMinimized)
		Window::KeepAwake(!isMinimized);
	m_HasDrawn = false;
	if (!isWaiting)
		game.Advance(seconds);
	if (!isMinimized)
	{
		m_Window->FollowPointer(game);
		Draw(static_cast<float>(std::min(seconds, 0.25)));
	}
	if (m_Speakers)
		m_Speakers->Update();
	m_IsInRound = false;
	return m_Outcome && !game.WantsToQuit() && !Screen().ShouldClose();
}

void Player::Draw(float seconds)
{
	const Result<bool> drawn = m_Window->Draw(Game(), seconds, Game().ShareOfStep());
	if (!drawn)
		m_Outcome = drawn.GetError();
	m_HasDrawn = drawn && *drawn;
	if (!m_HasDrawn)
		return;
	// What a new scene needs is read while it is drawn first. The game is not to make up for that time.
	if (std::exchange(m_Scene, Game().Scripts().ScenesBegun()) != Game().Scripts().ScenesBegun())
		m_Last = Clock::now();
}

} // namespace Engine
