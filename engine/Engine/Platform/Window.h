#pragma once
// A window of the desktop, through GLFW. Only the main thread may use it.
#include "Engine/Core/Image.h"
#include "Engine/Core/Result.h"
#include "Engine/Input/Clipboard.h"
#include "Engine/Input/InputEvent.h"
#include "Engine/Math/Math.h"

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

struct GLFWwindow;

namespace Engine
{

struct WindowDesc
{
	std::string Title;
	uint32_t Width = 1280, Height = 720; // Of the picture in it, in screen units.
	bool Visible = true;                 // False: it exists, but is never shown (tests).
	bool Resizable = true;               // By the user.
	bool IsScaled = false; // As much larger as the user's screen shows everything larger. Otherwise that is left alone.
};

class Window
{
public:
	static Result<std::unique_ptr<Window>> Create(const WindowDesc& desc);
	~Window();
	Window(const Window&) = delete;
	Window& operator=(const Window&) = delete;

	// Takes in what the system and the user did since the last call.
	static void PollEvents();
	static void WaitEvents(double mostSeconds); // The same, but waits until something happens.
	// While the user moves the edge of the window, the system holds the program up in PollEvents and calls this.
	void WhenHeldUp(std::function<void()> goOn);
	void HoldPointer(bool isHeld);
	void ShowTextPointer(bool isText); // The line that says that text can be selected, in place of the arrow.
	static Clipboard& SystemClipboard();
	bool ShouldClose() const;
	uvec2 PixelSize() const; // Zero while it is minimized.
	vec2 Pointer() const;    // Where the mouse is, in pixels from the upper left corner of the picture.

	void Show(); // In front of all others.
	bool IsFocused() const;
	// Of its screen, or of the one that another window is on, and smaller if there is not room for all of it.
	void PutInMiddle(const Window* beside = nullptr);
	void SetIcon(const Image& picture); // A square one. Without it that of the program is shown.
	// All of the screen it is on, without a frame. The screen stays as it is, so that others can be used meanwhile.
	void SetFullScreen(bool isFull);
	bool IsFullScreen() const { return m_IsFullScreen; }
	static void KeepAwake(bool isKept); // The screen does not go dark because nobody uses the mouse.

	// What was pressed, let go and moved since the last call, in the order it happened. When the window loses the focus
	// everything that was held is let go. Gamepads gives the mapped devices as of the same poll.
	std::vector<InputEvent> TakeEvents();
	const std::vector<GamepadInfo>& Gamepads() const { return m_Gamepads; }

	// What GraphicsDeviceDesc::SurfaceExtensions has to be to draw into windows.
	static Result<std::vector<std::string>> RequiredExtensions();
	GLFWwindow* Native() const { return m_Window; }

private:
	explicit Window(GLFWwindow* window);
	vec2 PixelsPerUnit() const;
	void KeyChanged(int key, int place, int action);
	void ButtonChanged(InputControl control, int action, char32_t character = 0);
	void ResetPointerPosition();
	void PointerMoved(vec2 pointer);
	void ReadGamepad();

	GLFWwindow* m_Window = nullptr;
	std::vector<InputEvent> m_Events;
	vec2 m_Pointer{0.0f};
	std::map<int, std::array<float, s_InputControlCount>> m_LastPads;
	std::vector<GamepadInfo> m_Gamepads;
	std::function<void()> m_GoOn;
	bool m_IsFullScreen = false;
	bool m_HasTextPointer = false;
	ivec2 m_PlaceBefore{0}, m_SizeBefore{0}; // As it was before it was on the whole screen.
};

} // namespace Engine
