#pragma once
// The window that a game is played in: it shows the game's picture, and gives the game the keys, the mouse and the
// gamepads. The player of exported games has one, and so has the editor while it plays a game in a window of its own.
#include "Engine/Platform/Window.h"
#include "Engine/Player/GamePicture.h"
#include "Engine/Render/GraphicsDevice.h"
#include "Engine/Render/Swapchain.h"

#include <functional>

namespace Engine
{

struct GameWindowDesc
{
	std::string Title;
	WindowSettings Settings;
	bool IsShown = true;            // False: it is never shown, and then never holds the mouse either (tests).
	const Window* Beside = nullptr; // It opens on the screen that this one is on, and never larger than that.
};

class GameWindow
{
public:
	// It has its first pictures then, but is not shown before Show. The card and the renderer have to outlive it. The
	// icon is not set: a program has its own.
	static Result<std::unique_ptr<GameWindow>> Open(
		const GameWindowDesc& desc, GraphicsDevice& card, SceneRenderer& renderer, Simulation& game);
	GameWindow(const GameWindow&) = delete;
	GameWindow& operator=(const GameWindow&) = delete;

	void Show();
	// Gives the game what was pressed since the last call, but not what `keeps` returns true for: that is for whoever
	// shows the game. Alt and Enter change to the whole screen and back. Returns whether there was anything.
	bool TakeInput(Simulation& game, const std::function<bool(const InputEvent& event)>& keeps = {});
	bool IsAltDown() const { return m_IsAltDown; }
	// Hides the mouse and keeps it in the window while the game turns the view with it. `isWaiting`: the game does not
	// go on, so the mouse is free.
	void FollowPointer(Simulation& game, bool isWaiting = false);
	// `seconds` and `share`: as in GamePicture::Draw. False: there was nothing to draw into, because the window is
	// minimized. An error: nothing can be drawn any more.
	Result<bool> Draw(Simulation& game, float seconds, double share);

	bool IsMinimized() const;
	Window& Screen() { return *m_Window; }
	const Window& Screen() const { return *m_Window; }
	Swapchain& Pictures() { return *m_Swapchain; }
	// Gets each picture just before it goes to the screen. For tests.
	void WhenDrawn(std::function<void(nvrhi::ITexture* picture)> look) { m_Look = std::move(look); }

private:
	GameWindow(std::unique_ptr<Window> window, GraphicsDevice& card, SceneRenderer& renderer, bool isShown);

	GraphicsDevice& m_Card;
	const bool m_IsShown;
	std::unique_ptr<Window> m_Window;
	std::unique_ptr<Swapchain> m_Swapchain;
	GamePicture m_Picture;
	nvrhi::CommandListHandle m_Commands;
	std::function<void(nvrhi::ITexture* picture)> m_Look;
	bool m_HadFocus = false;
	bool m_IsPointerHeld = false;
	bool m_IsAltDown = false;
	bool m_IsEnterTaken = false;
};

} // namespace Engine
