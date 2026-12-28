#include "Engine/Platform/Window.h"

#include "Engine/Core/Text.h"
#include "Engine/Platform/Gamepad.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <utility>
#ifdef _WIN32
#include <windows.h>
#endif

namespace Engine
{
namespace
{

std::string LastProblem()
{
	const char* text = nullptr;
	glfwGetError(&text);
	return text ? text : "unknown reason";
}

// GLFW runs from the first use to the end of the program: starting it again and again is slow on some systems.
Result<void> StartGlfw()
{
	struct Session
	{
		bool Started = glfwInit() == GLFW_TRUE;
		std::string Problem = Started ? "" : LastProblem();
		~Session()
		{
			if (Started)
				glfwTerminate();
		}
	};
	static Session s_Session;
	if (!s_Session.Started)
		return Error{"the window system could not be started: " + s_Session.Problem};
	return {};
}

InputControl ControlOfKey(int key)
{
	const auto inRow = [&](int first, InputControl control)
	{ return static_cast<InputControl>(static_cast<int>(control) + key - first); };
	if (key >= GLFW_KEY_A && key <= GLFW_KEY_Z)
		return inRow(GLFW_KEY_A, InputControl::A);
	if (key >= GLFW_KEY_0 && key <= GLFW_KEY_9)
		return inRow(GLFW_KEY_0, InputControl::Digit0);
	if (key >= GLFW_KEY_F1 && key <= GLFW_KEY_F12)
		return inRow(GLFW_KEY_F1, InputControl::F1);
	if (key >= GLFW_KEY_KP_0 && key <= GLFW_KEY_KP_9)
		return inRow(GLFW_KEY_KP_0, InputControl::Keypad0);
	switch (key)
	{
	case GLFW_KEY_ESCAPE:
		return InputControl::Escape;
	case GLFW_KEY_ENTER:
		return InputControl::Enter;
	case GLFW_KEY_TAB:
		return InputControl::Tab;
	case GLFW_KEY_SPACE:
		return InputControl::Space;
	case GLFW_KEY_BACKSPACE:
		return InputControl::Backspace;
	case GLFW_KEY_INSERT:
		return InputControl::Insert;
	case GLFW_KEY_DELETE:
		return InputControl::Delete;
	case GLFW_KEY_HOME:
		return InputControl::Home;
	case GLFW_KEY_END:
		return InputControl::End;
	case GLFW_KEY_PAGE_UP:
		return InputControl::PageUp;
	case GLFW_KEY_PAGE_DOWN:
		return InputControl::PageDown;
	case GLFW_KEY_LEFT:
		return InputControl::Left;
	case GLFW_KEY_RIGHT:
		return InputControl::Right;
	case GLFW_KEY_UP:
		return InputControl::Up;
	case GLFW_KEY_DOWN:
		return InputControl::Down;
	case GLFW_KEY_CAPS_LOCK:
		return InputControl::CapsLock;
	case GLFW_KEY_SCROLL_LOCK:
		return InputControl::ScrollLock;
	case GLFW_KEY_NUM_LOCK:
		return InputControl::NumLock;
	case GLFW_KEY_PRINT_SCREEN:
		return InputControl::PrintScreen;
	case GLFW_KEY_PAUSE:
		return InputControl::Pause;
	case GLFW_KEY_MENU:
		return InputControl::Menu;
	case GLFW_KEY_LEFT_SHIFT:
		return InputControl::LeftShift;
	case GLFW_KEY_LEFT_CONTROL:
		return InputControl::LeftControl;
	case GLFW_KEY_LEFT_ALT:
		return InputControl::LeftAlt;
	case GLFW_KEY_LEFT_SUPER:
		return InputControl::LeftSuper;
	case GLFW_KEY_RIGHT_SHIFT:
		return InputControl::RightShift;
	case GLFW_KEY_RIGHT_CONTROL:
		return InputControl::RightControl;
	case GLFW_KEY_RIGHT_ALT:
		return InputControl::RightAlt;
	case GLFW_KEY_RIGHT_SUPER:
		return InputControl::RightSuper;
	case GLFW_KEY_APOSTROPHE:
		return InputControl::Apostrophe;
	case GLFW_KEY_COMMA:
		return InputControl::Comma;
	case GLFW_KEY_MINUS:
		return InputControl::Minus;
	case GLFW_KEY_PERIOD:
		return InputControl::Period;
	case GLFW_KEY_SLASH:
		return InputControl::Slash;
	case GLFW_KEY_SEMICOLON:
		return InputControl::Semicolon;
	case GLFW_KEY_EQUAL:
		return InputControl::Equal;
	case GLFW_KEY_LEFT_BRACKET:
		return InputControl::LeftBracket;
	case GLFW_KEY_BACKSLASH:
		return InputControl::Backslash;
	case GLFW_KEY_RIGHT_BRACKET:
		return InputControl::RightBracket;
	case GLFW_KEY_GRAVE_ACCENT:
		return InputControl::Backquote;
	case GLFW_KEY_WORLD_1:
	case GLFW_KEY_WORLD_2: // Which of the two the extra key left of Z is depends on the system.
		return InputControl::IntlBackslash;
	case GLFW_KEY_KP_DECIMAL:
		return InputControl::KeypadDecimal;
	case GLFW_KEY_KP_DIVIDE:
		return InputControl::KeypadDivide;
	case GLFW_KEY_KP_MULTIPLY:
		return InputControl::KeypadMultiply;
	case GLFW_KEY_KP_SUBTRACT:
		return InputControl::KeypadSubtract;
	case GLFW_KEY_KP_ADD:
		return InputControl::KeypadAdd;
	case GLFW_KEY_KP_ENTER:
		return InputControl::KeypadEnter;
	case GLFW_KEY_KP_EQUAL:
		return InputControl::KeypadEqual;
	default:
		return InputControl::Count;
	}
}

InputControl ControlOfMouseButton(int button)
{
	switch (button)
	{
	case GLFW_MOUSE_BUTTON_LEFT:
		return InputControl::MouseLeft;
	case GLFW_MOUSE_BUTTON_RIGHT:
		return InputControl::MouseRight;
	case GLFW_MOUSE_BUTTON_MIDDLE:
		return InputControl::MouseMiddle;
	case GLFW_MOUSE_BUTTON_4:
		return InputControl::MouseBack;
	case GLFW_MOUSE_BUTTON_5:
		return InputControl::MouseForward;
	default:
		return InputControl::Count;
	}
}

} // namespace

Window::Window(GLFWwindow* window)
	: m_Window(window)
{
	ResetPointerPosition();
	glfwSetWindowUserPointer(window, this);
	glfwSetKeyCallback(window, [](GLFWwindow* native, int key, int place, int action, int)
		{ static_cast<Window*>(glfwGetWindowUserPointer(native))->KeyChanged(key, place, action); });
	glfwSetCharCallback(window, [](GLFWwindow* native, unsigned character)
		{ static_cast<Window*>(glfwGetWindowUserPointer(native))->m_Events.push_back({.Character = character}); });
	glfwSetMouseButtonCallback(window,
		[](GLFWwindow* native, int button, int action, int)
		{
			static_cast<Window*>(glfwGetWindowUserPointer(native))->ButtonChanged(ControlOfMouseButton(button), action);
		});
	glfwSetCursorPosCallback(window, [](GLFWwindow* native, double toX, double toY)
		{ static_cast<Window*>(glfwGetWindowUserPointer(native))->PointerMoved(vec2(toX, toY)); });
	glfwSetScrollCallback(window,
		[](GLFWwindow* native, double right, double away)
		{
			std::vector<InputEvent>& events = static_cast<Window*>(glfwGetWindowUserPointer(native))->m_Events;
			if (right != 0)
				events.push_back({InputControl::WheelX, static_cast<float>(right)});
			if (away != 0)
				events.push_back({InputControl::WheelY, static_cast<float>(away)});
		});
}

void Window::HoldPointer(bool isHeld)
{
	// Raw motion ignores queued cursor positions from centering and restoring the pointer between drags.
	if (glfwRawMouseMotionSupported())
		glfwSetInputMode(m_Window, GLFW_RAW_MOUSE_MOTION, isHeld ? GLFW_TRUE : GLFW_FALSE);
	glfwSetInputMode(m_Window, GLFW_CURSOR, isHeld ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
	// GLFW switches between real and virtual coordinates without necessarily sending a move.
	ResetPointerPosition();
}

void Window::ResetPointerPosition()
{
	double x = 0, y = 0;
	glfwGetCursorPos(m_Window, &x, &y);
	m_Pointer = vec2(x, y);
}

void Window::ShowTextPointer(bool isText)
{
	if (std::exchange(m_HasTextPointer, isText) == isText)
		return;
	static GLFWcursor* const line = glfwCreateStandardCursor(GLFW_IBEAM_CURSOR); // Until the program ends.
	glfwSetCursor(m_Window, isText ? line : nullptr);
}

Clipboard& Window::SystemClipboard()
{
	struct System : Clipboard
	{
		std::string Read() override
		{
			const char* const text = glfwGetClipboardString(nullptr);
			return text ? text : "";
		}
		void Write(const std::string& text) override { glfwSetClipboardString(nullptr, text.c_str()); }
	};
	static System system;
	return system;
}

void Window::KeyChanged(int key, int place, int action)
{
	const char* const name = action == GLFW_PRESS ? glfwGetKeyName(key, place) : nullptr;
	size_t first = 0;
	ButtonChanged(ControlOfKey(key), action, name && *name ? NextCharacter(name, first) : U'\0');
}

void Window::ButtonChanged(InputControl control, int action, char32_t character)
{
	if (control != InputControl::Count && action != GLFW_REPEAT)
		m_Events.push_back({control, action == GLFW_PRESS ? 1.0f : 0.0f, vec2(0), 0, character});
}

// GLFW counts in screen units, which on some systems are larger than pixels.
vec2 Window::PixelsPerUnit() const
{
	int width = 0, height = 0;
	glfwGetWindowSize(m_Window, &width, &height);
	return width > 0 && height > 0 ? vec2(PixelSize()) / vec2(width, height) : vec2(1.0f);
}

vec2 Window::Pointer() const
{
	return m_Pointer * PixelsPerUnit();
}

void Window::PointerMoved(vec2 pointer)
{
	const vec2 pixels = PixelsPerUnit();
	AppendPointerEvents(m_Pointer * pixels, pointer * pixels, m_Events);
	m_Pointer = pointer;
}

void Window::ReadGamepad()
{
	// Like a keyboard, it belongs to the window that has the focus.
	const bool active = glfwGetWindowAttrib(m_Window, GLFW_FOCUSED) == GLFW_TRUE;
	m_Gamepads.clear();
	for (int pad = GLFW_JOYSTICK_1; pad <= GLFW_JOYSTICK_LAST; ++pad)
	{
		GLFWgamepadstate state{};
		const int id = FirstGamepadId + pad - GLFW_JOYSTICK_1;
		if (!glfwGetGamepadState(pad, &state))
		{
			m_LastPads.erase(id);
			continue;
		}
		const char* name = glfwGetGamepadName(pad);
		const char* guid = glfwGetJoystickGUID(pad);
		m_Gamepads.push_back({id, name ? name : "Gamepad", guid ? guid : ""});
		AppendGamepadEvents(active ? &state : nullptr, m_LastPads[id], m_Events, id);
	}
}

std::vector<InputEvent> Window::TakeEvents()
{
	ReadGamepad();
	return std::exchange(m_Events, {});
}

Result<std::unique_ptr<Window>> Window::Create(const WindowDesc& desc)
{
	if (Result<void> started = StartGlfw(); !started)
		return started.GetError();
	glfwDefaultWindowHints();
	glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
	glfwWindowHint(GLFW_VISIBLE, desc.Visible ? GLFW_TRUE : GLFW_FALSE);
	glfwWindowHint(GLFW_RESIZABLE, desc.Resizable ? GLFW_TRUE : GLFW_FALSE);
	glfwWindowHint(GLFW_FOCUSED, desc.Visible ? GLFW_TRUE : GLFW_FALSE);
	glfwWindowHint(GLFW_SCALE_TO_MONITOR, desc.IsScaled ? GLFW_TRUE : GLFW_FALSE);
	GLFWwindow* window = glfwCreateWindow(int(desc.Width), int(desc.Height), desc.Title.c_str(), nullptr, nullptr);
	if (!window)
		return Error{"the window could not be opened: " + LastProblem()};
	return std::unique_ptr<Window>(new Window(window));
}

Window::~Window()
{
	glfwDestroyWindow(m_Window);
}

void Window::PollEvents()
{
	glfwPollEvents();
}

void Window::WaitEvents(double mostSeconds)
{
	glfwWaitEventsTimeout(mostSeconds);
}

void Window::WhenHeldUp(std::function<void()> goOn)
{
	m_GoOn = std::move(goOn);
	glfwSetWindowRefreshCallback(m_Window,
		[](GLFWwindow* native)
		{
			if (const Window& self = *static_cast<Window*>(glfwGetWindowUserPointer(native)); self.m_GoOn)
				self.m_GoOn();
		});
}

void Window::Show()
{
	glfwShowWindow(m_Window);
	glfwFocusWindow(m_Window);
}

bool Window::IsFocused() const
{
	return glfwGetWindowAttrib(m_Window, GLFW_FOCUSED) == GLFW_TRUE;
}

namespace
{

// The one that has the middle of the window, or else the first. Null: there is none at all.
GLFWmonitor* ScreenOf(GLFWwindow* window)
{
	int x = 0, y = 0, width = 0, height = 0, count = 0;
	glfwGetWindowPos(window, &x, &y);
	glfwGetWindowSize(window, &width, &height);
	const ivec2 middle(x + width / 2, y + height / 2);
	GLFWmonitor** const screens = glfwGetMonitors(&count);
	for (int i = 0; i < count; i++)
	{
		const GLFWvidmode* const mode = glfwGetVideoMode(screens[i]);
		glfwGetMonitorPos(screens[i], &x, &y);
		if (mode && middle.x >= x && middle.y >= y && middle.x < x + mode->width && middle.y < y + mode->height)
			return screens[i];
	}
	return glfwGetPrimaryMonitor();
}

} // namespace

void Window::PutInMiddle(const Window* beside)
{
	GLFWmonitor* const screen = ScreenOf(beside ? beside->m_Window : m_Window);
	if (!screen)
		return;
	ivec2 corner(0), room(0), size(0);
	int left = 0, top = 0, right = 0, bottom = 0; // Of its frame.
	glfwGetMonitorWorkarea(screen, &corner.x, &corner.y, &room.x, &room.y);
	if (beside) // Where another screen shows everything larger, the window becomes so as well when it comes there.
		glfwSetWindowPos(m_Window, corner.x, corner.y);
	glfwGetWindowFrameSize(m_Window, &left, &top, &right, &bottom);
	glfwGetWindowSize(m_Window, &size.x, &size.y);
	const vec2 most = glm::max(vec2(room - ivec2(left + right, top + bottom)), vec2(1));
	const vec2 wanted = glm::max(vec2(size), vec2(1));
	size = ivec2(wanted * std::min({1.0f, most.x / wanted.x, most.y / wanted.y}));
	const ivec2 place = corner + ivec2(left, top) + (ivec2(most) - size) / 2;
	glfwSetWindowSize(m_Window, size.x, size.y);
	glfwSetWindowPos(m_Window, place.x, place.y);
}

void Window::SetIcon(const Image& picture)
{
	// The system takes the one nearest to the size it needs, and does not make it smaller well.
	std::vector<Image> pictures;
	for (const uint32_t size : {16u, 24u, 32u, 48u, 64u, 256u})
		pictures.push_back(Scaled(picture, size, size));
	std::vector<GLFWimage> icons;
	for (Image& icon : pictures)
		icons.push_back({static_cast<int>(icon.Width), static_cast<int>(icon.Height), icon.Pixels.data()});
	glfwSetWindowIcon(m_Window, static_cast<int>(icons.size()), icons.data());
}

void Window::SetFullScreen(bool isFull)
{
	GLFWmonitor* const screen = ScreenOf(m_Window);
	const GLFWvidmode* const mode = screen ? glfwGetVideoMode(screen) : nullptr;
	if (isFull == m_IsFullScreen || !mode)
		return;
	if (isFull)
	{
		if (glfwGetWindowAttrib(m_Window, GLFW_MAXIMIZED))
			glfwRestoreWindow(m_Window);
		glfwGetWindowPos(m_Window, &m_PlaceBefore.x, &m_PlaceBefore.y);
		glfwGetWindowSize(m_Window, &m_SizeBefore.x, &m_SizeBefore.y);
	}
	m_IsFullScreen = isFull;
	glfwSetWindowAttrib(m_Window, GLFW_DECORATED, isFull ? GLFW_FALSE : GLFW_TRUE);
	ivec2 place = m_PlaceBefore;
	if (isFull)
		glfwGetMonitorPos(screen, &place.x, &place.y);
	const ivec2 size = isFull ? ivec2(mode->width, mode->height) : m_SizeBefore;
	glfwSetWindowPos(m_Window, place.x, place.y);
	glfwSetWindowSize(m_Window, size.x, size.y);
}

void Window::KeepAwake([[maybe_unused]] bool isKept)
{
#ifdef _WIN32
	SetThreadExecutionState(isKept ? ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED : ES_CONTINUOUS);
#endif
}

bool Window::ShouldClose() const
{
	return glfwWindowShouldClose(m_Window) == GLFW_TRUE;
}

uvec2 Window::PixelSize() const
{
	int width = 0, height = 0;
	glfwGetFramebufferSize(m_Window, &width, &height);
	return {uint32_t(width), uint32_t(height)};
}

Result<std::vector<std::string>> Window::RequiredExtensions()
{
	if (Result<void> started = StartGlfw(); !started)
		return started.GetError();
	uint32_t count = 0;
	const char** names = glfwGetRequiredInstanceExtensions(&count);
	if (!names)
		return Error{"Vulkan cannot draw into windows on this computer: " + LastProblem()};
	return std::vector<std::string>(names, names + count);
}

} // namespace Engine
