#include "Editor/PluginApi/EditorPlugin.h"
#include "Engine/PluginApi/PluginExport.h"
#include "Fault.h"

#include <format>

namespace Faulty
{

using namespace Engine;
using namespace Engine::Editor;

// Its parts are called the same as those of the example's panel.
class FaultyPanel final : public EditorPanel
{
public:
	void Draw(PanelView& view) override
	{
		if (view.Button("Raise", "Raise"))
			m_Pressed++;
		view.Value("Pressed", std::format("{} times", m_Pressed));
		ThrowIn("Panel");
		if (view.Button("Leave", "Leave"))
			view.Run("example.faulty/Leave");
		if (view.Button("LeaveNow", "Leave Now"))
			static_cast<void>(view.Host().Run("example.faulty/Leave", Json::MakeObject()));
		view.SideBySide(2);
		view.List(
			"Buoys", 3,
			[](size_t) -> ViewEntry
			{
				ThrowIn("PanelEntry");
				return {.Label = "Buoy 1"};
			},
			m_Chosen, 4);
	}

private:
	int m_Pressed = 0;
	std::optional<size_t> m_Chosen;
};

// The same for the viewport part. It has an icon and a handle at two places that stay.
class FaultyPart final : public ViewportPart
{
public:
	void Draw(ViewportView& view) override
	{
		if (view.Marker("Press", {-2, 0, 0}, {.Icon = ViewIcon::Bug, .Label = std::to_string(m_Pressed)}))
			m_Pressed++;
		view.Handle("Pull", m_Pulled);
		view.Line({-2, 0, 0}, m_Pulled);
		ThrowIn("ViewportPart");
		if (IsChosen("EditInViewport"))
			static_cast<void>(view.Host().Run("Entity.Create", Json::MakeObject()));
		if (IsChosen("TooManyLines"))
			for (int i = 0; i < 1'000'000; i++)
				view.Line({}, m_Pulled);
	}

private:
	int m_Pressed = 0;
	vec3 m_Pulled{2, 0, 0};
};

class FaultyRows final : public DetailsPart
{
public:
	void Draw(PanelView& view, const DetailsSubject& subject) override
	{
		view.Value("Selected", std::format("{} in all", subject.Entities.size()));
		ThrowIn("DetailsPart");
		if (IsChosen("EditInDetails"))
			static_cast<void>(view.Host().Run("Entity.Create", Json::MakeObject()));
	}
};

class FaultyEditor final : public EditorPlugin
{
public:
	FaultyEditor() { ThrowIn("EditorConstructor"); }
	Result<void> Register(EditorRegistrar& registrar) override
	{
		Result<void> good =
			registrar.AddEdit<NoArguments>({"Edit", "Fail halfway", "Makes an entity, and may fail then."},
				[](EditAccess& edit, const NoArguments&) -> Result<Json>
				{
					const Result<Entity> entity = edit.Create("Half");
					ThrowIn("Edit");
					edit.Delete(*entity);
					if (IsChosen("DeadEntity"))
						edit.Delete(*entity);
					return Json::MakeObject();
				});
		if (!good)
			return good;
		good = registrar.AddEdit<NoArguments>(
			{"RunInside", "Edit in an edit", "Runs another edit in the middle of this one."},
			[this](EditAccess&, const NoArguments&) { return m_Host->Run("Entity.Create", Json::MakeObject()); });
		if (!good)
			return good;
		good = registrar.AddAction<NoArguments>({"Leave", "Leave", "Has the project do without this plugin."},
			[this](const NoArguments&)
			{ return m_Host->Run("Plugin.Use", Json::MakeObject({{"Plugin", "example.faulty"}, {"IsUsed", false}})); });
		if (!good)
			return good;
		good = registrar.AddSystem({"Stop", [this](PluginStep&)
			{
				if (!IsChosen("StopInStep"))
					return;
				if (const Result<Json> stopped = m_Host->Run("Play.Stop", Json::MakeObject()); !stopped)
					throw std::runtime_error(stopped.GetError().Message);
			}});
		if (!good)
			return good;
		good = registrar.AddPanel({"Buoys", "Faults", "Has parts of the same names"}, std::make_unique<FaultyPanel>());
		if (!good)
			return good;
		good = registrar.AddViewportPart({"Swing", "Faults", ""}, std::make_unique<FaultyPart>());
		if (!good)
			return good;
		good = registrar.AddDetailsPart({.Id = "Swing", .Component = "Transform"}, std::make_unique<FaultyRows>());
		if (!good)
			return good;
		good = registrar.AddThumbnail<Thing>(
			[this](const Thing&, uint32_t side) -> Result<Image>
			{
				ThrowIn("Thumbnail");
				if (IsChosen("EditInThumbnail"))
					static_cast<void>(m_Host->Run("Entity.Create", Json::MakeObject()));
				return Image(side, side / 2);
			});
		if (!good)
			return good;
		good = registrar.AddIcon("example.faulty/Ghost", ViewIcon::Bug); // There is no such thing.
		if (!good)
			return good;
		ThrowIn("EditorRegister");
		return registrar.AddAction<NoArguments>({"Task", "Fail elsewhere", "Begins a task that may fail."},
			[this](const NoArguments&) -> Result<Json>
			{
				m_Host->RunTask("Fail", [](std::stop_token) { ThrowIn("Task"); }, [] { ThrowIn("Done"); });
				return Json::MakeObject();
			});
	}
	Result<void> Start(EditorHost& host) override
	{
		m_Host = &host;
		ThrowIn("EditorStart");
		return {};
	}
	void SettingsChanged() override { ThrowIn("EditorSettingsChanged"); }
	void Stop() override { ThrowIn("EditorStop"); }

private:
	EditorHost* m_Host = nullptr;
};

} // namespace Faulty

ENGINE_EDITOR_PLUGIN(Faulty::FaultyEditor)
