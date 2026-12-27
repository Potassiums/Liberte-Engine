#pragma once
// The whole window with plugins of the tests in it, and words for where their panels are.
#include "Editor/PluginFault.h"
#include "Editor/WindowFixture.h"
#include "Engine/Plugin/PluginGuard.h"

#include <doctest/doctest.h>

namespace Engine::Editor
{

inline const std::string s_Buoys = "example.buoys/Buoys", s_Faulty = "example.faulty/Buoys";

struct UserFolder
{
	Tests::TemporaryFolder User;
	PluginFolders Plugins() const { return {.Places = {PathFromUtf8(TEST_PLUGINS)}, .User = User / "User"}; }
};

inline const ImGuiWindow* WindowOf(const std::string& panel) // "Details", or "example.buoys/Buoys".
{
	return ImGui::FindWindowByName(("###" + panel).c_str());
}
inline bool IsThere(const std::string& panel)
{
	const ImGuiWindow* window = WindowOf(panel);
	return window && window->WasActive;
}
inline bool IsSeen(const std::string& panel) // In front in its place.
{
	return IsThere(panel) && !WindowOf(panel)->Hidden;
}

struct PanelWindow : UserFolder, WindowFixture
{
	PanelWindow()
		: WindowFixture(false, {1600, 900}, 1, MakeEngineSystems(), Plugins())
	{
		Tests::SetFault("");
		MakeProject();
	}
	~PanelWindow() { Tests::SetFault(""); }

	void Use(const std::string& plugin, bool isUsed = true)
	{
		Run("Plugin.Use", WriteJson(Json::MakeObject({{"Plugin", plugin}, {"IsUsed", isUsed}})));
		Rest();
	}
	void Reload(const std::string& plugin)
	{
		Run("Plugin.Reload", WriteJson(Json::MakeObject({{"Plugin", plugin}})));
		Rest();
	}
	void Show(const std::string& panel)
	{
		ClickTab(panel.c_str());
		Rest();
	}
	void ClickOn(const std::string& panel, const std::string& part)
	{
		Click(panel + "/" + part);
		Rest();
	}
	void PickInMenu(const char* name)
	{
		Click("Window");
		Click(name);
		Rest();
	}
	// Moves it to where the Content Browser is, so that it can be seen beside another one.
	void PutBelow(const std::string& panel)
	{
		Interface.MakeCurrent();
		ImGui::DockBuilderDockWindow(("###" + panel).c_str(), WindowOf("Content Browser")->DockId);
		Rest();
		Show(panel);
	}
	// "Rows" is "test/Rows" then, and in front.
	void Add(const std::string& name, std::function<void(PanelView& view)> draw)
	{
		const auto guarded = [guard = std::make_shared<PluginGuard>("test"), draw = std::move(draw)](PanelView& view)
		{
			return guard->Run("its panel",
				[&]() -> Result<void>
				{
					draw(view);
					return {};
				});
		};
		REQUIRE(Editor->ForWindow().AddPanel("test", {.Id = name, .Label = name}, {}, guarded));
		Rest();
		Show("test/" + name);
	}

	size_t CountSteps() const { return Editor->GetHistory().Position(); } // Without those that were undone.
	float HeightOf(size_t index) const                                    // Of one at the top of the scene.
	{
		const World& scene = Editor->Scene();
		return scene.TryGet<Transform>(scene.ChildrenOf(Entity::None).at(index))->Position.y;
	}
};

} // namespace Engine::Editor
