#pragma once
// The editor's window as the system has it. It exists, but is never shown.
#include "Editor/SessionFixture.h"
#include "Editor/Window/EditorWindow.h"
#include "Engine/Core/File.h"
#include "Engine/Render/GraphicsDevice.h"
#include "TemporaryFolder.h"

#include <GLFW/glfw3.h>
#include <doctest/doctest.h>

namespace Engine::Editor
{

struct EditorWindowFixture : SessionFixture
{
	explicit EditorWindowFixture(std::vector<System> systems = {MakeMover()})
		: SessionFixture(std::move(systems))
	{
		Editor->LoadPreferencesFrom(Folder / "Editor.json");
		Result<std::unique_ptr<Ui::EditorWindow>> window = Ui::EditorWindow::Open(*Editor, false);
		REQUIRE_MESSAGE(window.IsOk(), window.GetError().Describe());
		Window = window.Take();
		Run("Project.Create", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(Folder / "Game")}})));
		Rounds();
	}
	~EditorWindowFixture()
	{
		CHECK(Editor->Card().Take()->ErrorCount() == 0);
		if (Window)
			CHECK(glfwGetWindowAttrib(Window->Native(), GLFW_VISIBLE) == GLFW_FALSE);
	}
	void Rounds(int count = 8) const
	{
		for (int i = 0; i < count; i++)
		{
			Engine::Window::PollEvents();
			Window->Round();
		}
	}
	Ui::Workspace& Shared() const { return Window->Contents().Shared(); }
	Ui::WindowFrame& Frame() const { return Shared().Frame; }

	Tests::TemporaryFolder Folder;
	std::unique_ptr<Ui::EditorWindow> Window;
};

} // namespace Engine::Editor
