// A game that is played in a window of its own, beside the editor's. Both exist here, but are never shown.
#include "Engine/Assets/BuiltIn.h"
#include "Engine/Core/Base64.h"
#include "Engine/Game/EngineTypes.h"
#include "Render/EditorWindowFixture.h"

#ifdef _WIN32
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>
#include <windows.h>
#endif

using namespace Engine;
using namespace Engine::Editor;

namespace
{

struct PlayWindowFixture : EditorWindowFixture
{
	PlayWindowFixture()
		: EditorWindowFixture(Systems())
	{
		Run("Project.Set", R"({"Values": {"Window.Width": 640, "Window.Height": 360,
			"Input": {"Actions": [{"Name": "Move", "Kind": "Vector", "Bindings": [{"Control": "D"}]}]}}})");
		Editor->UserPreferences().Play = PlayMode::Window;
	}
	~PlayWindowFixture()
	{
		if (Window && Window->Play())
			CHECK(glfwGetWindowAttrib(Screen().Native(), GLFW_VISIBLE) == GLFW_FALSE);
	}
	// Scripts and the game's interface need those of the engine.
	static std::vector<System> Systems()
	{
		std::vector<System> systems = MakeEngineSystems();
		systems.push_back(MakeMover());
		return systems;
	}
	std::string Make(std::string_view command, const std::string& arguments, const std::vector<std::string>& ids = {})
	{
		return Run(command, With(arguments, ids)).Find("Entity")->AsString();
	}
	void Play()
	{
		Shared().Actions.Run(Ui::ActionId::Play);
		Rounds();
		REQUIRE_MESSAGE(Window->Play(), Shared().LastRemark.Text);
		Editor->Advance(0.25); // As the program does next, with all the time that opening it took.
	}
	Engine::Window& Screen() const { return Window->Play()->Contents().Screen(); }
	void ExpectEnd() const // Of the game and of its window.
	{
		CHECK_FALSE(Editor->Game());
		CHECK_FALSE(Window->Play());
	}
};

} // namespace

TEST_SUITE_BEGIN("PlayWindow");

TEST_CASE_FIXTURE(PlayWindowFixture, "A game in a window of its own looks there as its camera sees it")
{
	const std::string orange =
		Run("Asset.Create", R"({"Path": "Orange.material", "Values": {"Color": [0.8, 0.3, 0.1, 1]}})")
			.Find("Asset")
			->AsString();
	Run("Entity.Create", With(R"({"Name": "Crate", "Components": {"Transform": {"Rotation": [0, 45, 0]},
		"MeshRenderer": {"Mesh": $1, "Materials": [$2]}}})",
							 {BuiltInMesh("Cube").ToText(), orange}));
	Run("Entity.Create", R"({"Name": "Sun", "Components": {"Transform": {}, "DirectionalLight": {}}})");
	Run("Entity.Create", R"({"Name": "Eye", "Components": {"Transform": {"Position": [0, 0, 3]}, "Camera": {}}})");
	Make("Interface.Create", R"({"Kind": "Button", "Text": "Play", "TopLeft": [100, 900], "Size": [400, 120]})");
	Editor->View().Position = vec3(5, 9, 7);
	Play();
	CHECK_EQ(std::string(glfwGetWindowTitle(Screen().Native())), "Game");
	float scale = 1;
	glfwGetWindowContentScale(Screen().Native(), &scale, nullptr);
	const vec2 size(Screen().PixelSize());
	CHECK_EQ(size.x, doctest::Approx(640 * scale).epsilon(0.005));
	CHECK_EQ(size.y, doctest::Approx(360 * scale).epsilon(0.005));

	Image here;
	Window->Play()->Contents().WhenDrawn(
		[&](nvrhi::ITexture* picture)
		{
			Result<Image> read = (*Editor->Card())->ReadBack(picture);
			REQUIRE_MESSAGE(read.IsOk(), read.GetError().Describe());
			here = read.Take();
		});
	Rounds();
	Window->Play()->Contents().WhenDrawn({});
	const Json answer = Run("Render.Screenshot"); // Of the game, as large as it is seen.
	const Result<Image> there = DecodePng(*DecodeBase64(answer.Find("Picture")->Find("Data")->AsString()));
	REQUIRE_MESSAGE(there.IsOk(), there.GetError().Describe());
	REQUIRE_EQ(uvec2(here.Width, here.Height), uvec2(size));
	CHECK_LT(Compare(here, *there, 6).Share, 0.002);
	const uint8_t* const middle = here.At(here.Width / 2, here.Height / 2);
	CHECK_GT(int(middle[0]), int(middle[2]) + 20); // The crate, which is orange, is there.

	// The viewport looks from where it did, and the game is the one that everything else knows.
	CHECK_EQ(Editor->View().Position, vec3(5, 9, 7));
	CHECK_FALSE(Shared().HasGameInput);
	Run("Play.Step", R"({"Frames": 3})");
	CHECK_EQ(Editor->Game()->StepCount(), 3);
	Rounds();
	CHECK(Window->Play());
}

TEST_CASE_FIXTURE(
	PlayWindowFixture, "The window of a game goes when the game ends, and the game when its window is closed")
{
	SUBCASE("The window is closed")
	{
		Play();
		glfwSetWindowShouldClose(Screen().Native(), GLFW_TRUE);
		Rounds(1);
	}
	SUBCASE("Somebody stops the game")
	{
		Play();
		Run("Play.Stop");
		Rounds(1);
	}
	SUBCASE("The game ends itself")
	{
		const std::string rules = Create("Rules");
		constexpr const char* text =
			"local Rules = {}\nfunction Rules:Update()\n\tif Game.Step() == 3 then Game.Quit() end\nend\nreturn Rules";
		Run("Script.Create", WriteJson(Json::MakeObject({{"Path", "Scripts/Rules.lua"}, {"Text", text}})));
		Run("Script.Attach", With(R"({"Entities": [$1], "Script": "Scripts/Rules.lua"})", {rules}));
		Play();
		Editor->Advance(0.2);
		Rounds(1);
	}
	ExpectEnd();

	// Who begins a game without the editor's window, as an agent does, finds it in the viewport.
	Run("Play.Start");
	Rounds();
	CHECK_FALSE(Window->Play());
	CHECK(Shared().Played == PlayMode::Viewport);
	Run("Play.Stop");
	Play();
	Window.reset(); // It takes the other one along.
	CHECK(Editor->Game());
}

TEST_CASE_FIXTURE(PlayWindowFixture, "What it takes to open the window of a game is not the game's time")
{
	Play();
	CHECK_EQ(Editor->Game()->StepCount(), 0);
	Editor->Advance(0.1);
	CHECK_GT(Editor->Game()->StepCount(), 0);
}

TEST_CASE_FIXTURE(PlayWindowFixture, "A window without any height, as a minimized one, is not drawn")
{
	Play();
	const uvec2 before = Window->Play()->Contents().Pictures().Size();
	REQUIRE_GT(before.y, 0);
	int width = 0, height = 0;
	glfwGetWindowSize(Screen().Native(), &width, &height);
	glfwSetWindowSize(Screen().Native(), width, 0);
	REQUIRE(Window->Play()->Contents().IsMinimized());
	Rounds();
	// Else it would make its pictures anew in every round, and wait for the card each time.
	CHECK_EQ(Window->Play()->Contents().Pictures().Size(), before);
	glfwSetWindowSize(Screen().Native(), width, height);
	bool wasDrawn = false;
	Window->Play()->Contents().WhenDrawn([&](nvrhi::ITexture*) { wasDrawn = true; });
	Rounds(2);
	CHECK(wasDrawn);
}

TEST_CASE_FIXTURE(PlayWindowFixture, "The window of a game is never larger than the screen")
{
	Run("Project.Set", R"({"Values": {"Window.Width": 16384, "Window.Height": 16384}})");
	Play();
	int count = 0;
	ivec2 most(0);
	GLFWmonitor** const screens = glfwGetMonitors(&count);
	for (int i = 0; i < count; i++)
		if (const GLFWvidmode* const mode = glfwGetVideoMode(screens[i]))
			most = glm::max(most, ivec2(mode->width, mode->height));
	const ivec2 size(Screen().PixelSize());
	CHECK_GT(size.x, 0);
	CHECK_LE(size.x, most.x);
	CHECK_LE(size.y, most.y);
}

TEST_CASE_FIXTURE(PlayWindowFixture, "A window that cannot be opened leaves no game behind")
{
	int& width = const_cast<ProjectSettings*>(Editor->Project())->Window.Width;
	width = 0; // No command takes that. The system may refuse a window for other reasons.
	Shared().Actions.Run(Ui::ActionId::Play);
	Rounds();
	ExpectEnd();
	CHECK(Shared().LastRemark.Level == LogLevel::Error);
	CHECK_NE(Shared().LastRemark.Text.find("the window could not be opened"), std::string::npos);
	CHECK(Shared().IsEditing());

	width = 640;
	Play();
}

TEST_CASE_FIXTURE(
	PlayWindowFixture, "A window that nobody sees leaves the mouse alone, also in a game that turns with it")
{
	Run("Project.Set",
		R"({"Values": {"Input": {"Actions": [{"Name": "Look", "Kind": "Vector", "Bindings": [{"Control": "MouseX"}]}]}}})");
	Play();
	CHECK(Editor->Game()->HoldsPointer());
	CHECK_EQ(glfwGetInputMode(Screen().Native(), GLFW_CURSOR), GLFW_CURSOR_NORMAL);
	CHECK_EQ(glfwGetInputMode(Window->Native(), GLFW_CURSOR), GLFW_CURSOR_NORMAL);
}

#ifdef _WIN32

namespace
{

// The messages are put into the window's own queue, where the system would put them.
struct PlayInputFixture : PlayWindowFixture
{
	HWND Native() const { return glfwGetWin32Window(Screen().Native()); }
	void Key(WPARAM code, bool isDown) const
	{
		const LPARAM place = MapVirtualKeyW(static_cast<UINT>(code), MAPVK_VK_TO_VSC) << 16;
		PostMessageW(Native(), isDown ? WM_KEYDOWN : WM_KEYUP, code, isDown ? place | 1 : place | 0xC0000001);
	}
	void Press(WPARAM code) const
	{
		Key(code, true);
		Key(code, false);
		Rounds(1);
	}
	float Place(const std::string& id) const
	{
		return Editor->Shown().TryGet<Transform>(Editor->Shown().Find(*EntityId::Parse(id)))->Position.x;
	}
};

} // namespace

TEST_CASE_FIXTURE(PlayInputFixture, "Keys that are pressed in the window of a game are the game's")
{
	const std::string player = Create("Player");
	Play();
	Key('D', true);
	Rounds(1);
	Editor->Advance(0.2);
	const float moved = Place(player);
	CHECK_GT(moved, 0.4f);

	// While it is paused it hears of nothing but what is let go of, so nothing is held for ever.
	Run("Play.Pause");
	Key('D', false);
	Rounds(1);
	Run("Play.Resume");
	Editor->Advance(0.2);
	const float stood = Place(player);
	Editor->Advance(0.2);
	CHECK_EQ(Place(player), stood);
	Run("Play.Pause");
	Key('D', true);
	Rounds(1);
	Run("Play.Resume");
	Editor->Advance(0.2);
	CHECK_EQ(Place(player), stood);

	Press(VK_ESCAPE);
	ExpectEnd();
	Play();
	Key(VK_MENU, true);
	Press('P');
	ExpectEnd();
}

TEST_CASE_FIXTURE(PlayInputFixture, "AltGr is for letters while somebody types into a field of the game")
{
	const std::string field = Make("Interface.Create", R"({"Kind": "InputField", "Name": "Name"})");
	Play();
	const auto altGr = [&](bool isDown)
	{
		const LPARAM place = static_cast<LPARAM>(MapVirtualKeyW(VK_MENU, MAPVK_VK_TO_VSC) | KF_EXTENDED) << 16;
		PostMessageW(Native(), isDown ? WM_KEYDOWN : WM_KEYUP, VK_MENU, isDown ? place | 1 : place | 0xC0000001);
	};
	const uvec2 before = Screen().PixelSize();
	Run("Play.Type", With(R"({"Text": "a", "Entity": $1})", {field}));
	altGr(true);
	Press('P');
	REQUIRE(Editor->Game());
	Press(VK_RETURN);
	CHECK_EQ(Screen().PixelSize(), before);
	CHECK_EQ(Editor->Game()->Interface().Focused(), Entity::None); // It was submitted.
	Press('P');                                                    // Alt was pressed before that.
	REQUIRE(Editor->Game());
	altGr(false);
	altGr(true);
	Press('P');
	ExpectEnd();
}

TEST_CASE_FIXTURE(PlayInputFixture, "Esc in the window of a game is for the game's own menu first")
{
	const std::string menu = Make("Interface.Create", R"({"Kind": "Canvas", "Name": "Pause"})");
	Run("Interface.SetPurpose", With(R"({"Canvases": [$1], "For": "PauseMenu"})", {menu}));
	Play();
	for (const bool isOpen : {true, false})
	{
		Press(VK_ESCAPE);
		REQUIRE(Editor->Game());
		Editor->Advance(0.1);
		CHECK_EQ(Editor->Game()->Interface().IsPaused(), isOpen);
	}
	Run("Play.Pause"); // By the editor: nothing reaches the game's menu now.
	Press(VK_ESCAPE);
	ExpectEnd();
}

TEST_CASE_FIXTURE(PlayInputFixture, "The mouse reaches the interface of a game, which is laid out for the window")
{
	const std::string menu = Make("Interface.Create", R"({"Kind": "Canvas", "Name": "Main"})"),
					  options = Make("Interface.Create", R"({"Kind": "Canvas", "Name": "Options"})"),
					  button = Make("Interface.Create",
						  R"({"Kind": "Button", "Parent": $1, "TopLeft": [1500, 900], "Size": [300, 100]})", {menu});
	Run("Interface.Link", With(R"({"From": $1, "To": $2, "By": $3})", {menu, options, button}));
	Play();
	const vec2 size(Screen().PixelSize());
	CHECK_EQ(Editor->Game()->Interface().Pixels(), size);
	const auto isShown = [&](const std::string& id)
	{ return Editor->Shown().TryGet<Canvas>(Editor->Shown().Find(*EntityId::Parse(id)))->IsShown; };
	REQUIRE(isShown(menu));
	REQUIRE_FALSE(isShown(options));
	const vec2 at = vec2(1650, 950) * size.x / 1920.0f; // The Canvas is 1920 units wide, as the window is all of it.
	const LPARAM place = MAKELPARAM(int(at.x), int(at.y));
	const auto click = [&]
	{
		PostMessageW(Native(), WM_MOUSEMOVE, 0, place);
		PostMessageW(Native(), WM_LBUTTONDOWN, MK_LBUTTON, place);
		Rounds(1);
		Editor->Advance(0.1);
		PostMessageW(Native(), WM_LBUTTONUP, 0, place);
		Rounds(1);
		Editor->Advance(0.1);
	};
	Editor->Game()->Interface().HidePointer(
		true); // As while the game's window holds it: the editor's own does not know.
	click();
	CHECK_FALSE(isShown(options));
	Editor->Game()->Interface().HidePointer(false);
	click();
	CHECK(isShown(options));
	CHECK_FALSE(isShown(menu));
}

TEST_CASE_FIXTURE(PlayInputFixture, "Alt and Enter put a game on the whole screen and back")
{
	Play();
	const uvec2 before = Screen().PixelSize();
	for (const bool isFull : {true, false})
	{
		Key(VK_MENU, true);
		Press(VK_RETURN);
		Key(VK_MENU, false);
		Rounds();
		CHECK_EQ(Screen().IsFullScreen(), isFull);
		CHECK_EQ(Screen().PixelSize().x > before.x, isFull);
		CHECK_EQ(Editor->Game()->Interface().Pixels(), vec2(Screen().PixelSize()));
	}
	CHECK_EQ(Screen().PixelSize(), before);
}

TEST_CASE_FIXTURE(PlayInputFixture, "The picture that the project names is the icon of the window")
{
	Play();
	CHECK_EQ(SendMessageW(Native(), WM_GETICON, ICON_BIG, 0), 0);
	Run("Play.Stop");
	const std::string icon =
		Run("Sheet.Draw", R"({"Path": "Icon.png", "Frames": [{"Rows": ["rr", "rr"]}], "Colors": {"r": "#c04020"}})")
			.Find("Asset")
			->AsString();
	Run("Project.Set", With(R"({"Values": {"Window.Icon": $1}})", {icon}));
	Play();
	CHECK_NE(SendMessageW(Native(), WM_GETICON, ICON_BIG, 0), 0);
}

TEST_CASE_FIXTURE(PlayInputFixture, "A window that holds the program up is closed after that")
{
	Play();
	glfwSetWindowShouldClose(Screen().Native(), GLFW_TRUE);
	SendMessageW(Native(), WM_PAINT, 0, 0); // So the system calls while somebody pulls at its edge.
	CHECK_FALSE(Editor->Game());
	CHECK(Window->Play());
	Rounds(1);
	ExpectEnd();
}

#endif

TEST_SUITE_END();
