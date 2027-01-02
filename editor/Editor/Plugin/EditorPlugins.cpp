#include "Editor/Plugin/EditorPlugins.h"

#include "Editor/Session.h"
#include "Engine/Core/Log.h"
#include "Engine/Plugin/WorldPort.h"

#include <algorithm>
#include <format>
#include <optional>

namespace Engine::Editor
{

namespace
{

class EditPort final : public EditAccess
{
public:
	explicit EditPort(EditContext& edit)
		: m_Edit(edit),
		  m_Scene(const_cast<World&>(edit.Scene())) // Given on as a view, which changes nothing.
	{
	}
	const WorldView& Scene() const override { return m_Scene; }
	AssetView& Assets() override { return m_Edit.Assets(); }
	Result<Entity> Find(EntityId id) const override { return m_Edit.Find(id); }
	Result<Entity> Create(const std::string& name, Entity parent, size_t index) override
	{
		return m_Edit.Create(name, m_Scene.CheckedOrNone(parent), index);
	}
	void Delete(Entity entity) override { m_Edit.Delete(m_Scene.Checked(entity)); }
	Result<Entity> Duplicate(Entity entity) override
	{
		const Result<std::vector<Entity>> copies = m_Edit.Duplicate({m_Scene.Checked(entity)});
		return copies ? Result<Entity>(copies->front()) : copies.GetError();
	}
	Result<void> Rename(Entity entity, const std::string& name) override
	{
		return m_Edit.Rename(m_Scene.Checked(entity), name);
	}
	Result<void> Move(Entity entity, Entity parent, size_t index) override
	{
		return m_Edit.Move(m_Scene.Checked(entity), m_Scene.CheckedOrNone(parent), index);
	}
	Result<void> SetFields(Entity entity, const std::string& component, const Json& values) override
	{
		return m_Edit.SetFields(m_Scene.Checked(entity), component, values);
	}
	Result<void> RemoveComponent(Entity entity, const std::string& component) override
	{
		return m_Edit.RemoveComponent(m_Scene.Checked(entity), component);
	}

protected:
	Result<void> SetComponent(Entity entity, uint64_t key, const void* value) override
	{
		const ComponentType* type = m_Edit.Scene().Registry().FindKey(key);
		if (!type)
			return Error{"this component type is not registered"};
		return m_Edit.SetComponent(m_Scene.Checked(entity), *type, value);
	}

private:
	EditContext& m_Edit;
	WorldPort m_Scene;
};

struct EditorPart final : PluginExtra
{
	std::unique_ptr<EditorHost> Host;
	std::unique_ptr<EditorPlugin> Object; // Goes before its host.
	bool IsStarted = false;
};

EditorPart* PartOf(LoadedPlugin& plugin)
{
	return static_cast<EditorPart*>(plugin.Extra.get());
}

// The commands of a plugin and what it adds to the window, besides all that its module for games could register as
// well.
class EditorIntake final : public RegistrarOn<EditorRegistrar>
{
public:
	EditorIntake(PluginTargets& targets, LoadedPlugin& plugin, std::shared_ptr<PluginModule> module, Session& session)
		: RegistrarOn(PluginIntake(targets, plugin, module)),
		  m_Plugin(plugin),
		  m_Module(std::move(module)),
		  m_Session(session)
	{
	}
	Result<void> AddPage(const PageText& text) override { return m_Session.ForWindow().AddPage(m_Plugin.Id, text); }
	Result<void> AddPanel(const PanelText& text, std::unique_ptr<EditorPanel> panel) override
	{
		if (!panel)
			return Error{std::format("the panel {} has no object that draws it", text.Id)};
		const Held<EditorPanel> held{m_Module, m_Plugin.Guard, std::format("the panel {}", text.Id), std::move(panel)};
		return m_Session.ForWindow().AddPanel(
			m_Plugin.Id, text, Host(),
			[held](PanelView& view) { return held.Call([&](EditorPanel& panel) { panel.Draw(view); }); },
			[held](AssetId asset) { return held.Call([&](EditorPanel& panel) { panel.Open(asset); }); },
			[held](const AssetEntry& asset) -> Result<bool>
			{
				bool can = false;
				if (const Result<void> good = held.Call([&](EditorPanel& panel) { can = panel.CanOpen(asset); }); !good)
					return good.GetError();
				return can;
			});
	}
	Result<void> AddViewportPart(const ViewportPartText& text, std::unique_ptr<ViewportPart> part) override
	{
		if (!part)
			return Error{std::format("the viewport part {} has no object that draws it", text.Id)};
		const Held<ViewportPart> held{
			m_Module, m_Plugin.Guard, std::format("the viewport part {}", text.Id), std::move(part)};
		return m_Session.ForWindow().AddViewportPart(m_Plugin.Id, text, Host(),
			[held](ViewportView& view) { return held.Call([&](ViewportPart& part) { part.Draw(view); }); });
	}
	Result<void> AddDetailsPart(const DetailsPartText& text, std::unique_ptr<DetailsPart> part) override
	{
		if (!part)
			return Error{std::format("the Details part {} has no object that draws it", text.Id)};
		// Else nobody would ever see it, or know why.
		if (!text.Component.empty() && !m_Session.Scene().Registry().Find(text.Component))
			return Error{
				std::format("the Details part {} belongs to a component '{}', which does not exist. If another "
							"plugin provides it, add that plugin to Requires, so that it is loaded first",
					text.Id, text.Component)};
		const Held<DetailsPart> held{
			m_Module, m_Plugin.Guard, std::format("the Details part {}", text.Id), std::move(part)};
		return m_Session.ForWindow().AddDetailsPart(m_Plugin.Id, text, Host(),
			[held](PanelView& view, const DetailsSubject& subject)
			{ return held.Call([&](DetailsPart& part) { part.Draw(view, subject); }); });
	}
	Result<void> AddIcon(std::string_view name, ViewIcon icon) override
	{
		return m_Session.ForWindow().AddIcon(m_Plugin.Id, name, icon);
	}

protected:
	Result<void> AddThumbnailOf(
		std::string_view kind, std::function<Result<Image>(const void* asset, uint32_t side)> paint) override
	{
		return m_Session.ForWindow().AddThumbnail(m_Plugin.Id, kind,
			Artist{m_Module, m_Plugin.Guard, std::format("the thumbnail for {}", kind), std::move(paint)});
	}
	Result<void> AddCommand(const CommandText& text, CommandKind kind, const Type& arguments,
		std::function<Result<Json>(EditAccess*, const void*)> run) override
	{
		return m_Session.Commands().AddOf(m_Plugin.Id, text, kind, arguments,
			Runner{m_Module, m_Plugin.Guard, std::format("the command {}", text.Id), std::move(run)});
	}

private:
	struct Runner
	{
		std::shared_ptr<PluginModule> Module; // Has to be there until Run is gone, and the last member goes first.
		std::shared_ptr<PluginGuard> Guard;
		std::string Part;
		std::function<Result<Json>(EditAccess*, const void*)> Run;

		Result<Json> operator()(EditContext* edit, const void* arguments) const
		{
			std::optional<EditPort> port;
			if (edit)
				port.emplace(*edit);
			return Guard->Get<Json>(Part, [&] { return Run(port ? &*port : nullptr, arguments); });
		}
	};
	struct Artist
	{
		std::shared_ptr<PluginModule> Module; // As above.
		std::shared_ptr<PluginGuard> Guard;
		std::string Part;
		std::function<Result<Image>(const void*, uint32_t)> Paint;

		Result<Image> operator()(const void* asset, uint32_t side) const
		{
			return Guard->Get<Image>(Part, [&] { return Paint(asset, side); });
		}
	};
	template <class T>
	struct Held // Something of the plugin's that the window calls again and again.
	{
		std::shared_ptr<PluginModule> Module; // As above.
		std::shared_ptr<PluginGuard> Guard;
		std::string Part;
		std::shared_ptr<T> Object;

		Result<void> Call(const std::function<void(T& object)>& call) const
		{
			return Guard->Run(Part,
				[&]() -> Result<void>
				{
					call(*Object);
					return {};
				});
		}
	};
	// It is made when all is registered, and there by the time anything is drawn.
	std::function<EditorHost&()> Host() const
	{
		return [&plugin = m_Plugin]() -> EditorHost& { return *PartOf(plugin)->Host; };
	}

	LoadedPlugin& m_Plugin;
	std::shared_ptr<PluginModule> m_Module;
	Session& m_Session;
};

class EditorHostPort final : public HostOn<EditorHost>
{
public:
	EditorHostPort(PluginTargets& targets, LoadedPlugin& plugin, std::filesystem::path cache, Session& session)
		: HostOn(targets, plugin, std::move(cache)),
		  m_Session(session)
	{
	}
	const WorldView& Scene() const override
	{
		// Another one when another scene was opened. Given on as a view, which changes nothing.
		m_Scene.emplace(const_cast<World&>(m_Session.Scene()));
		return *m_Scene;
	}
	std::vector<EntityId> Selected() const override { return m_Session.Selected(); }
	Result<Json> Run(std::string_view command, const Json& arguments) override
	{
		return m_Session.RunForPlugin(command, arguments);
	}

private:
	Session& m_Session;
	mutable std::optional<WorldPort> m_Scene;
};

} // namespace

EditorPlugins::EditorPlugins(Session& session, PluginTargets targets, PluginFolders folders)
	: PluginLoader(std::move(targets), std::move(folders)),
	  m_Session(session)
{
}

Result<void> EditorPlugins::LoadMore(LoadedPlugin& plugin, const PluginManifest& manifest)
{
	if (manifest.Editor.empty())
		return {};
	Result<std::shared_ptr<PluginModule>> module = PluginModule::Open(plugin.Folder, manifest.Editor, CopyFolder());
	if (!module)
		return module.GetError();
	plugin.Modules.push_back(*module);
	const auto create = (*module)->Find<EditorPlugin* (*)()>(s_EditorPluginCreateFunction);
	if (!create)
		return Error{"its module for the editor contains no ENGINE_EDITOR_PLUGIN"};
	plugin.Extra = std::make_unique<EditorPart>();
	EditorPart& part = *PartOf(plugin);
	EditorIntake registrar(Targets(), plugin, *module, m_Session);
	Result<void> good = plugin.Guard->Run("the registration of the editor module",
		[&]() -> Result<void>
		{
			part.Object.reset(create());
			return part.Object->Register(registrar);
		});
	if (!good)
		return good;
	WarnOfIdleIcons(plugin);
	part.Host = std::make_unique<EditorHostPort>(Targets(), plugin, CacheOf(plugin), m_Session);
	good = plugin.Guard->Run("the start of the editor module", [&] { return part.Object->Start(*part.Host); });
	part.IsStarted = good.IsOk();
	return good;
}

// Not an error: the kinds of assets that a provider brings are only known later, and then nothing can be said. Nor can
// it about what belongs to another plugin, which may come later.
void EditorPlugins::WarnOfIdleIcons(const LoadedPlugin& plugin) const
{
	if (plugin.HasProvider)
		return;
	const std::list<AssetImporter>& importers = m_Session.Assets().Importers();
	for (const PluginIcon& icon : m_Session.ForWindow().Icons())
		if (icon.Owner == plugin.Id && icon.Name.starts_with(plugin.Id + "/") &&
			!m_Session.Scene().Registry().Find(icon.Name) &&
			std::ranges::find(importers, icon.Name, &AssetImporter::Kind) == importers.end())
			Log::Warning("Plugin",
				"{} gives an icon to '{}', which is neither a component nor the asset kind of one of its importers. "
				"The icon is never shown, unless its files contain parts of this kind",
				plugin.Id, icon.Name);
}

void EditorPlugins::StopMore(LoadedPlugin& plugin)
{
	EditorPart* part = PartOf(plugin);
	if (part && std::exchange(part->IsStarted, false))
		static_cast<void>(plugin.Guard->Run("the shutdown of the editor module",
			[&]() -> Result<void>
			{
				part->Object->Stop();
				return {};
			}));
}

void EditorPlugins::RemoveMore(LoadedPlugin& plugin)
{
	m_Session.TellPluginGoes();
	m_Session.Commands().RemoveOwner(plugin.Id);
	m_Session.ForWindow().RemoveOwner(plugin.Id);
}

void EditorPlugins::TellSettingsChanged(LoadedPlugin& plugin)
{
	EditorPart* part = PartOf(plugin);
	if (part && part->IsStarted)
		static_cast<void>(plugin.Guard->Run("the settings change in the editor module",
			[&]() -> Result<void>
			{
				part->Object->SettingsChanged();
				return {};
			}));
}

} // namespace Engine::Editor
