#include "Engine/Plugin/PluginLoader.h"

#include "Engine/Core/File.h"
#include "Engine/Core/Log.h"
#include "Engine/Core/Text.h"
#include "Engine/Interface/GameInterface.h"
#include "Engine/Platform/Processes.h"
#include "Engine/Plugin/WorldPort.h"
#include "Engine/Reflect/Value.h"
#include "Engine/Terrain/GameTerrains.h"

#include <algorithm>
#include <format>
#include <set>

namespace Engine
{

namespace
{

constexpr int s_SettingsFormat = 1;

constexpr std::string_view s_EngineKinds[] = {"Mesh", "Material", "Texture", "Shader", "Model", "Skeleton", "Animation",
	"Sound", "Script", "Prefab", "BakedLight", "ParticleEffect", "Font"};

// "system Wind": for the guard's messages.
std::string PartName(std::string_view what, std::string_view name)
{
	return std::format("the {} {}", what, name);
}

// Keeps a module in memory for as long as somebody holds data that it made.
std::shared_ptr<const void> Hold(std::shared_ptr<PluginModule> module, std::shared_ptr<const void> data)
{
	struct Held
	{
		std::shared_ptr<PluginModule> Module;
		std::shared_ptr<const void> Data; // Goes first.
	};
	const auto held = std::make_shared<Held>(std::move(module), std::move(data));
	return {held, held->Data.get()};
}

// Everything of a plugin that the engine calls later has the same three things around it.
struct FromPlugin
{
	std::shared_ptr<PluginModule> Module; // Has to be there until all else is gone.
	std::shared_ptr<PluginGuard> Guard;
	std::string Part;
};

struct GuardedSystem
{
	FromPlugin From;
	std::function<void(PluginStep&)> Run;
	bool HasFailed = false; // In this game: what it would do without the step that failed nobody knows.

	void operator()(StepContext& context)
	{
		if (HasFailed)
			return;
		WorldPort world(context.Content, &context.Prefabs, context.Step);
		GameTerrains terrains(context.Content, context.Assets);
		GameInterface screen(context.Content, context.Interface);
		PluginStep step{world, context.Assets, context.Input, context.Physics, context.Audio, context.Network, terrains,
			context.Scripts, screen, context.Seconds, context.Step};
		HasFailed = !From.Guard->Run(From.Part,
			[&]() -> Result<void>
			{
				Run(step);
				return {};
			});
	}
};

class GuardedFile final : public AssetFile
{
public:
	GuardedFile(FromPlugin from, std::unique_ptr<AssetFile> file)
		: m_From(std::move(from)),
		  m_File(std::move(file))
	{
	}
	std::vector<AssetPart> Parts() const override
	{
		Result<std::vector<AssetPart>> parts =
			m_From.Guard->Get<std::vector<AssetPart>>(m_From.Part, [&] { return Result(m_File->Parts()); });
		return parts ? parts.Take() : std::vector<AssetPart>();
	}
	Result<std::shared_ptr<const void>> Read(const AssetPart* part) override
	{
		Result<std::shared_ptr<const void>> data =
			m_From.Guard->Get<std::shared_ptr<const void>>(m_From.Part, [&] { return m_File->Read(part); });
		return data ? Result(Hold(m_From.Module, data.Take())) : data;
	}

private:
	FromPlugin m_From;
	std::unique_ptr<AssetFile> m_File;
};

class GuardedProvider final : public AssetProvider
{
public:
	GuardedProvider(
		FromPlugin from, std::string plugin, std::string name, bool mayExport, std::unique_ptr<AssetProvider> provider)
		: m_From(std::move(from)),
		  m_Plugin(std::move(plugin)),
		  m_Name(std::move(name)),
		  m_MayExport(mayExport),
		  m_Provider(std::move(provider))
	{
	}
	std::string Name() const override { return m_Name; }
	bool MayExport() const override { return m_MayExport; }
	Result<std::vector<ProvidedAsset>> List() override
	{
		Result<std::vector<ProvidedAsset>> all =
			m_From.Guard->Get<std::vector<ProvidedAsset>>(m_From.Part, [&] { return m_Provider->List(); });
		if (all)
			for (const ProvidedAsset& asset : *all)
			{
				if (asset.Key.empty() || asset.Path.empty() || asset.Path.ends_with('/') ||
					!IsKind(asset.Kind, m_Plugin))
					return Error{std::format("'{}' of the type '{}' at '{}': an asset needs a key, a path that ends in "
											 "its name, and a type that is one of the engine's or starts with '{}/'",
						asset.Key, asset.Kind, asset.Path, m_Plugin)};
				for (const ProvidedAsset& part : asset.Parts)
					if (part.Key.empty() || part.Path.empty() || part.Path.find('/') != std::string::npos ||
						!IsKind(part.Kind, m_Plugin) || !part.Parts.empty())
						return Error{std::format("'{}' of type '{}', a part of '{}' named '{}': a part needs a key, "
												 "a name without slashes, and a type that is one of the engine's or "
												 "starts with '{}/', and cannot have parts itself",
							part.Key, part.Kind, asset.Path, part.Path, m_Plugin)};
			}
		return all;
	}
	Result<std::shared_ptr<const void>> Read(const ProvidedAsset& asset) override
	{
		return Get(asset, [&] { return m_Provider->Read(asset); });
	}
	Result<std::shared_ptr<const void>> Read(const ProvidedAsset& asset, AssetView& assets) override
	{
		return Get(asset, [&] { return m_Provider->Read(asset, assets); });
	}
	static bool IsKind(std::string_view kind, const std::string& plugin)
	{
		return std::ranges::find(s_EngineKinds, kind) != std::end(s_EngineKinds) ||
			   (kind.starts_with(plugin + "/") && IsGoodName(kind.substr(plugin.size() + 1)));
	}

private:
	template <class Reader>
	Result<std::shared_ptr<const void>> Get(const ProvidedAsset& asset, const Reader& read)
	{
		Result<std::shared_ptr<const void>> data = m_From.Guard->Get<std::shared_ptr<const void>>(m_From.Part, read);
		if (data && !*data)
			return Error{std::format("{} returned nothing for '{}'", m_From.Part, asset.Key)};
		return data ? Result(Hold(m_From.Module, data.Take())) : data;
	}

	FromPlugin m_From;
	std::string m_Plugin, m_Name;
	bool m_MayExport;
	std::unique_ptr<AssetProvider> m_Provider;
};

// Whoever uses it relies on what every transport promises. So once the plugin's code has failed, it is not called any
// more, and all connections are closed.
class GuardedTransport final : public Transport
{
public:
	GuardedTransport(FromPlugin from, std::unique_ptr<Transport> transport)
		: m_From(std::move(from)),
		  m_Transport(std::move(transport))
	{
	}
	Result<void> Listen(const std::string& address) override
	{
		Result<void> good = Failure();
		Try([&] { good = m_Transport->Listen(address); });
		return good;
	}
	std::string Address() const override
	{
		std::string address;
		Try([&] { address = m_Transport->Address(); });
		return address;
	}
	void StopListening() override
	{
		Try([&] { m_Transport->StopListening(); });
	}
	Result<ConnectionId> Connect(const std::string& address) override
	{
		Result<ConnectionId> connection = Failure();
		Try([&] { connection = m_Transport->Connect(address); });
		if (connection)
			m_Open.insert(*connection);
		return connection;
	}
	void Close(ConnectionId connection) override
	{
		m_Open.erase(connection);
		Try([&] { m_Transport->Close(connection); });
	}
	Result<void> Send(ConnectionId connection, uint8_t channel, Delivery way, std::span<const std::byte> bytes) override
	{
		// That it has failed is told as the end of the connection, by Update.
		Result<void> good;
		Try([&] { good = m_Transport->Send(connection, channel, way, bytes); });
		return good;
	}
	void Flush() override
	{
		Try([&] { m_Transport->Flush(); });
	}
	void Update(double seconds, std::vector<TransportEvent>& events) override
	{
		const size_t before = events.size();
		Try([&] { m_Transport->Update(seconds, events); });
		if (m_HasFailed)
		{
			events.resize(before);
			for (const ConnectionId connection : std::exchange(m_Open, {}))
				events.push_back(
					{.What = TransportEvent::Kind::Closed, .Connection = connection, .Reason = Failure().Message});
			return;
		}
		for (size_t i = before; i < events.size(); i++)
			if (events[i].What == TransportEvent::Kind::Connected)
				m_Open.insert(events[i].Connection);
			else if (events[i].What == TransportEvent::Kind::Closed)
				m_Open.erase(events[i].Connection);
	}
	ConnectionNumbers Numbers(ConnectionId connection) const override
	{
		ConnectionNumbers numbers;
		Try([&] { numbers = m_Transport->Numbers(connection); });
		return numbers;
	}

private:
	Error Failure() const { return Error{m_From.Part + " failed because of an error in its code"}; }
	void Try(const std::function<void()>& call) const
	{
		if (!m_HasFailed)
			m_HasFailed = !m_From.Guard->Run(m_From.Part,
				[&]() -> Result<void>
				{
					call();
					return {};
				});
	}

	FromPlugin m_From;
	std::unique_ptr<Transport> m_Transport;
	std::set<ConnectionId> m_Open;
	mutable bool m_HasFailed = false;
};

// Once the plugin's code has failed, it is not called any more, and whoever waits for an answer gets one.
class GuardedLobbies final : public LobbyService
{
public:
	GuardedLobbies(FromPlugin from, std::unique_ptr<LobbyService> service)
		: m_From(std::move(from)),
		  m_Service(std::move(service))
	{
	}
	Result<void> Open(const LobbyGame& game, const Lobby& lobby) override
	{
		return Ask<Result<void>>(Failure(), [&] { return m_Service->Open(game, lobby); });
	}
	void Close() override
	{
		Ask<bool>(false,
			[&]
			{
				m_Service->Close();
				return true;
			});
	}
	Result<void> Find(const LobbyGame& game, const LobbyData& where) override
	{
		const Result<void> good = Ask<Result<void>>(Failure(), [&] { return m_Service->Find(game, where); });
		m_IsLooking = good.IsOk();
		return good;
	}
	std::optional<LobbyAnswer> Update(double seconds) override
	{
		std::optional<LobbyAnswer> answer =
			Ask<std::optional<LobbyAnswer>>({}, [&] { return m_Service->Update(seconds); });
		if (m_HasFailed && m_IsLooking)
			answer = LobbyAnswer{.Lobbies = {}, .Problem = Failure().Message};
		if (answer)
			m_IsLooking = false;
		return answer;
	}
	Result<void> Connect() override
	{
		return Ask<Result<void>>(Failure(), [&] { return m_Service->Connect(); });
	}
	std::string MyName() override
	{
		return Ask<std::string>({}, [&] { return m_Service->MyName(); });
	}
	std::vector<LobbyFriend> Friends() override
	{
		return Ask<std::vector<LobbyFriend>>({}, [&] { return m_Service->Friends(); });
	}
	Result<void> Invite(const std::string& id) override
	{
		return Ask<Result<void>>(Failure(), [&] { return m_Service->Invite(id); });
	}
	std::optional<Lobby> TakeInvitation(const LobbyGame& game) override
	{
		return Ask<std::optional<Lobby>>({}, [&] { return m_Service->TakeInvitation(game); });
	}
	void TakeArguments(const std::vector<std::string>& arguments) override
	{
		Ask<bool>(false,
			[&]
			{
				m_Service->TakeArguments(arguments);
				return true;
			});
	}

private:
	Error Failure() const { return Error{m_From.Part + " failed because of an error in its code"}; }
	template <class T, class Call>
	T Ask(T otherwise, Call&& call)
	{
		T answer = otherwise;
		if (m_HasFailed)
			return answer;
		m_HasFailed = !m_From.Guard->Run(m_From.Part,
			[&]() -> Result<void>
			{
				answer = call();
				return {};
			});
		return answer;
	}

	FromPlugin m_From;
	std::unique_ptr<LobbyService> m_Service;
	bool m_IsLooking = false;
	bool m_HasFailed = false;
};

// What a plugin makes when it is asked for it: something, a reason why not, or by mistake nothing at all.
template <class T>
Result<std::unique_ptr<T>> OpenGuarded(const FromPlugin& from, const std::function<Result<std::unique_ptr<T>>()>& open)
{
	std::unique_ptr<T> made;
	const Result<void> good = from.Guard->Run(from.Part,
		[&]() -> Result<void>
		{
			Result<std::unique_ptr<T>> opened = open();
			if (!opened)
				return opened.GetError();
			made = opened.Take();
			return {};
		});
	if (!good)
		return good.GetError();
	if (!made)
		return Error{from.Part + " opened nothing"};
	return made;
}

// Letters as they stand in an address and in what games write.
bool IsSmallName(const std::string& name)
{
	return IsGoodName(name) && std::ranges::none_of(name, [](char c) { return c >= 'A' && c <= 'Z'; });
}

// Values that were saved, or the defaults and what is wrong with the saved ones.
PluginSettings ReadSaved(const Type& type, int version, const Json& saved, const std::string& name)
{
	PluginSettings settings{AnyValue(type), {}};
	if (saved.IsNull())
		return settings;
	const Result<void> good = FromVersionedJson(type, settings.Value.Data(), version, saved, name);
	if (!good)
	{
		settings.Problem = good.GetError().Describe();
		Log::Error("Plugin", "Saved settings cannot be read, so the defaults are used. {}", settings.Problem);
	}
	return settings;
}

PluginSettings ReadUserSettings(const Type& type, const std::filesystem::path& path)
{
	std::error_code code;
	if (!std::filesystem::exists(path, code))
		return {AnyValue(type), {}};
	const Result<Json> json = ReadJsonFile(path);
	const Json* version = json ? json->Find("version") : nullptr;
	const Json* saved = json ? json->Find("settings") : nullptr;
	if (version && version->IsInteger() && version->AsInteger() > 0 && version->AsInteger() < 1'000'000 && saved)
		return ReadSaved(type, static_cast<int>(version->AsInteger()), *saved, PathToUtf8(path));
	PluginSettings settings{
		AnyValue(type), json ? PathToUtf8(path) + " contains no settings" : json.GetError().Describe()};
	Log::Error("Plugin", "Saved settings cannot be read, so the defaults are used. {}", settings.Problem);
	return settings;
}

} // namespace

// --- what plugins register -------------------------------------------------------------------------------------------

Result<void> PluginIntake::AddComponent(const Type& type)
{
	const Result<const ComponentType*> added = m_Targets.Components.Add(type, m_Plugin.Id);
	return added ? Result<void>() : added.GetError();
}

Result<void> PluginIntake::AddSystem(PluginSystem system)
{
	if (!IsGoodName(system.Name) || !system.Run)
		return Error{std::format("'{}' is not a valid system: it needs a function to run, and a name of letters and "
								 "digits that starts with a letter",
			system.Name)};
	const auto nameOf = [](const System& other)
	{ return other.Owner.empty() ? other.Name : other.Owner + "/" + other.Name; };
	std::vector<System>& all = m_Targets.Systems;
	const std::string name = m_Plugin.Id + "/" + system.Name;
	std::vector<std::string> names;
	std::ranges::transform(all, std::back_inserter(names), nameOf);
	const auto find = [&](const std::string& wanted) { return std::ranges::find(names, wanted) - names.begin(); };
	const auto count = std::ssize(names);
	if (find(name) != count)
		return Error{std::format("there is already a system '{}'", name)};
	for (const std::string& wanted : {system.After, system.Before})
		if (!wanted.empty() && find(wanted) == count)
			return Error{
				std::format("the system {} is to come before or after '{}', which does not exist. The systems are {}",
					system.Name, wanted, JoinWords(names))};
	auto place = system.Before.empty() ? count : find(system.Before);
	if (!system.After.empty())
	{
		const auto after = find(system.After);
		if (after >= place)
			return Error{std::format("the system {} cannot be both after {} and before {}: they run in that order",
				system.Name, system.After, system.Before)};
		if (system.Before.empty())
			// Those of one plugin stay in the order in which they were added.
			for (place = after + 1; place < count && all[static_cast<size_t>(place)].Owner == m_Plugin.Id;)
				place++;
	}
	all.insert(all.begin() + place,
		System{system.Name, m_Plugin.Id,
			GuardedSystem{{m_Module, m_Plugin.Guard, PartName("system", system.Name)}, std::move(system.Run)}});
	return {};
}

Result<void> PluginIntake::AddInputAction(InputAction action)
{
	// The checks are those of the project's own.
	InputMap alone;
	alone.Actions.push_back(action);
	if (const Result<void> good = TypeOf<InputMap>().Check(&alone); !good)
		return good;
	if (action.Bindings.empty())
		return Error{std::format("the action {} has no default controls", action.Name)};
	if (std::ranges::any_of(m_Targets.Actions,
			[&](const PluginAction& other) { return other.Owner == m_Plugin.Id && other.Action.Name == action.Name; }))
		return Error{std::format("the plugin {} already has an action {}", m_Plugin.Id, action.Name)};
	m_Targets.Actions.push_back({m_Plugin.Id, std::move(action)});
	return {};
}

Result<void> PluginIntake::AddFunction(PluginFunction function)
{
	if (!IsGoodName(function.Name) || !function.Run)
		return Error{std::format("'{}' is not a valid function for scripts: it needs a function to run, and a name of "
								 "letters and digits that starts with a letter",
			function.Name)};
	for (const Type* type : {function.Arguments, function.Answer})
		if (type && type->Kind != TypeKind::Struct)
			return Error{std::format(
				"the function {} takes or returns {}, but only a described struct has names that scripts can use",
				function.Name, type->Name)};
	if (function.Waits)
		function.Note += std::format("{}Only in a function started with self:Run, which waits until it is over.",
			function.Note.empty() ? "" : " ");
	if (std::ranges::any_of(m_Targets.Functions,
			[&](const ScriptFunction& other) { return other.Owner == m_Plugin.Id && other.Name == function.Name; }))
		return Error{std::format("the plugin {} already has a function {}", m_Plugin.Id, function.Name)};
	m_Targets.Functions.push_back({
		.Name = function.Name,
		.Owner = m_Plugin.Id,
		.Note = std::move(function.Note),
		.Arguments = function.Arguments,
		.Answer = function.Answer,
		.Run =
			[from = FromPlugin{m_Module, m_Plugin.Guard, PartName("function", function.Name)},
				run = std::move(function.Run), waits = function.Waits](
				const ScriptParts& parts, float seconds, uint64_t number, const void* arguments, void* answer)
		{
			WorldPort world(parts.Content, &parts.Prefabs, number);
			GameTerrains terrains(parts.Content, parts.Assets);
			GameInterface screen(parts.Content, parts.Interface);
			PluginStep step{world, parts.Assets, parts.Input, parts.Physics, parts.Audio, parts.Network, terrains,
				*parts.Scripts, screen, seconds, number};
			if (!waits)
				return from.Guard->Run(from.Part, [&] { return run(step, arguments, answer); });
			ScriptWait wait;
			const Result<void> good = from.Guard->Run(from.Part, [&] { return run(step, arguments, &wait); });
			if (good && wait)
				*static_cast<ScriptWait*>(answer) = [from, wait = std::move(wait)]
				{
					bool isOver = true; // Also if it throws.
					(void)from.Guard->Run(from.Part,
						[&]() -> Result<void>
						{
							isOver = wait();
							return {};
						});
					return isOver;
				};
			return good;
		},
		.Waits = function.Waits,
	});
	return {};
}

Result<void> PluginIntake::AddImporter(AssetImporter importer)
{
	if (!importer.Open || importer.Extensions.empty() || !GuardedProvider::IsKind(importer.Kind, m_Plugin.Id))
		return Error{std::format(
			"an importer needs Open, Extensions and a Kind that is one of the engine's or starts with '{}/', not '{}'",
			m_Plugin.Id, importer.Kind)};
	if (importer.Content && (!importer.ReadContent || !importer.WriteContent))
		return Error{std::format(
			"the importer of {} has a Content, so it needs ReadContent and WriteContent as well", importer.Kind)};
	for (const std::string& extension : importer.Extensions)
	{
		if (extension.size() < 2 || extension[0] != '.' ||
			std::ranges::any_of(extension, [](char c) { return c >= 'A' && c <= 'Z'; }))
			return Error{std::format("'{}' is not a valid extension: write it in lower case with its dot", extension)};
		if (const AssetImporter* other = m_Targets.Assets.ImporterFor(PathFromUtf8("a" + extension)))
			return Error{std::format("{} files are already read by {}", extension,
				other->Owner.empty() ? "the engine" : "the plugin " + other->Owner)};
	}
	const FromPlugin from{m_Module, m_Plugin.Guard, PartName("importer of", importer.Kind)};
	AssetImporter guarded;
	guarded.Kind = importer.Kind;
	guarded.Extensions = importer.Extensions;
	guarded.Settings = importer.Settings;
	guarded.Content = importer.Content;
	guarded.Owner = m_Plugin.Id;
	guarded.Open = [from, open = importer.Open](const AssetSource& source) -> Result<std::unique_ptr<AssetFile>>
	{
		// Get would need to copy it.
		std::unique_ptr<AssetFile> file;
		const Result<void> good = from.Guard->Run(from.Part,
			[&]() -> Result<void>
			{
				Result<std::unique_ptr<AssetFile>> opened = open(source);
				if (!opened)
					return opened.GetError();
				file = opened.Take();
				return {};
			});
		if (!good)
			return good.GetError();
		if (!file)
			return Error{from.Part + " opened nothing", PathToUtf8(source.Path)};
		return std::unique_ptr<AssetFile>(std::make_unique<GuardedFile>(from, std::move(file)));
	};
	if (importer.ListCompanions)
		guarded.ListCompanions = [from, list = importer.ListCompanions](const std::filesystem::path& path)
		{ return from.Guard->Get<std::vector<std::string>>(from.Part, [&] { return list(path); }); };
	if (importer.ReadContent)
		guarded.ReadContent = [from, read = importer.ReadContent](const std::filesystem::path& path, void* content)
		{ return from.Guard->Run(from.Part, [&] { return read(path, content); }); };
	if (importer.WriteContent)
		guarded.WriteContent = [from, write = importer.WriteContent](
								   const std::filesystem::path& path, const void* content)
		{ return from.Guard->Run(from.Part, [&] { return write(path, content); }); };
	if (importer.MakeContent)
		guarded.MakeContent = [from, make = importer.MakeContent](const void* loaded, void* content)
		{
			static_cast<void>(from.Guard->Run(from.Part,
				[&]() -> Result<void>
				{
					make(loaded, content);
					return {};
				}));
		};
	m_Targets.Assets.AddImporter(std::move(guarded));
	return {};
}

Result<void> PluginIntake::AddProvider(std::unique_ptr<AssetProvider> provider)
{
	const std::string name = provider ? provider->Name() : "";
	if (!IsGoodName(name))
		return Error{std::format(
			"'{}' is not a valid name for an asset provider: use letters and digits, starting with a letter", name)};
	if (m_Targets.Assets.HasProvider(m_Plugin.Id, name))
		return Error{std::format("there is already an asset provider '{}' in this plugin", name)};
	const bool mayExport = provider->MayExport();
	m_Targets.Assets.AddProvider(
		std::make_shared<GuardedProvider>(FromPlugin{m_Module, m_Plugin.Guard, PartName("provider", name)}, m_Plugin.Id,
			name, mayExport, std::move(provider)),
		m_Plugin.Id);
	m_Plugin.HasProvider = true;
	return {};
}

Result<void> PluginIntake::AddTransport(PluginTransport transport)
{
	const std::string& name = transport.Name;
	if (!IsSmallName(name) || !transport.Open)
		return Error{std::format("'{}' is not a valid transport: it needs Open, and a name of lower-case letters and "
								 "digits that starts with a letter",
			name)};
	for (const char* own : {"memory", "udp"})
		if (name == own)
			return Error{std::format("addresses that start with '{}:' belong to the engine", name)};
	const auto other = std::ranges::find(m_Targets.Transports, name, &TransportKind::Name);
	if (other != m_Targets.Transports.end())
		return Error{std::format("addresses that start with '{}:' are already handled by {}", name, other->Owner)};
	m_Targets.Transports.push_back({.Name = name,
		.Owner = m_Plugin.Id,
		.Note = std::move(transport.Note),
		.Open = [from = FromPlugin{m_Module, m_Plugin.Guard, PartName("transport", name)},
					open = std::move(transport.Open)](uint16_t) -> Result<std::unique_ptr<Transport>>
		{
			Result<std::unique_ptr<Transport>> made = OpenGuarded<Transport>(from, open);
			if (!made)
				return made.GetError();
			return std::unique_ptr<Transport>(std::make_unique<GuardedTransport>(from, made.Take()));
		}});
	return {};
}

Result<void> PluginIntake::AddLobbyService(PluginLobbies lobbies)
{
	const std::string& name = lobbies.Name;
	if (!IsSmallName(name) || !lobbies.Open)
		return Error{std::format("'{}' is not a valid lobby service: it needs Open, and a name of lower-case letters "
								 "and digits that starts with a letter",
			name)};
	const auto other = std::ranges::find(m_Targets.Lobbies, name, &LobbyKind::Name);
	if (other != m_Targets.Lobbies.end())
		return Error{std::format("the lobby service '{}' is already provided by {}", name,
			other->Owner.empty() ? "the engine" : other->Owner)};
	m_Targets.Lobbies.push_back({.Name = name,
		.Owner = m_Plugin.Id,
		.Note = std::move(lobbies.Note),
		.Open = [from = FromPlugin{m_Module, m_Plugin.Guard, PartName("lobby service", name)},
					open = std::move(lobbies.Open)]() -> Result<std::unique_ptr<LobbyService>>
		{
			Result<std::unique_ptr<LobbyService>> made = OpenGuarded<LobbyService>(from, open);
			if (!made)
				return made.GetError();
			return std::unique_ptr<LobbyService>(std::make_unique<GuardedLobbies>(from, made.Take()));
		},
		.ConnectsAtStart = lobbies.ConnectsAtStart});
	return {};
}

Result<void> PluginIntake::AddSettings(const Type& type, SettingsScope scope)
{
	if (const Result<void> good = CheckType(type); !good)
		return good;
	const bool isProject = scope == SettingsScope::Project;
	if (type.Kind != TypeKind::Struct || m_Plugin.Settings.contains(scope))
		return Error{std::format("{} cannot be the plugin's settings for a {}: they have to be a single struct",
			type.Name, isProject ? "project" : "user")};
	m_Plugin.Settings.emplace(
		scope, isProject ? ReadSaved(type, m_Plugin.Use.SettingsVersion, m_Plugin.Use.Settings, m_Plugin.Id)
						 : ReadUserSettings(type, m_Plugin.UserSettings));
	return {};
}

void LogForPlugin(const LoadedPlugin& plugin, PluginHost::Level level, std::string_view message)
{
	const auto levels = {LogLevel::Debug, LogLevel::Info, LogLevel::Warning, LogLevel::Error};
	Log::Write(levels.begin()[static_cast<size_t>(level)], plugin.Id, message);
}

// --- the loader ------------------------------------------------------------------------------------------------------

InputMap WithActions(InputMap map, std::span<const PluginAction> actions)
{
	for (const PluginAction& each : actions)
		if (std::ranges::find(map.Actions, each.Action.Name, &InputAction::Name) == map.Actions.end())
			map.Actions.push_back(each.Action);
	return map;
}

PluginLoader::PluginLoader(PluginTargets targets, PluginFolders folders)
	: m_Targets(std::move(targets)),
	  m_Folders(std::move(folders))
{
}

PluginLoader::~PluginLoader()
{
	UnloadAll();
}

std::vector<std::filesystem::path> PluginLoader::Places(const std::filesystem::path& project) const
{
	std::vector<std::filesystem::path> places = m_Folders.Places;
	if (!project.empty())
		places.insert(places.begin(), project / s_PluginsFolder);
	return places;
}

void PluginLoader::Look(const std::filesystem::path& project)
{
	std::vector<Error> problems;
	std::vector<FoundPlugin> found = FindPlugins(Places(project), problems);
	for (const Error& problem : problems)
		Log::Warning("Plugin", "{}", problem.Describe());
	for (auto& [id, known] : m_Known)
		known.Found.reset();
	for (FoundPlugin& plugin : found)
		m_Known[plugin.Manifest.Id].Found = std::move(plugin);
	std::erase_if(m_Known, [](const auto& known) { return !known.second.Found && !known.second.IsUsed; });
}

std::vector<Error> PluginLoader::Sync(const std::filesystem::path& project, const std::vector<PluginUse>& uses)
{
	for (auto& [id, known] : m_Known)
		known.IsUsed = false;
	for (const PluginUse& use : uses)
		m_Known[use.Id].IsUsed = true;
	Look(project);
	m_Uses = uses;

	// Out with what is not used any more, or lies elsewhere now.
	bool hasChanged = false;
	for (size_t i = 0; i < m_Loaded.size(); i++)
	{
		const Known& known = m_Known[m_Loaded[i]->Id];
		std::error_code code;
		if (known.IsUsed && known.Found && std::filesystem::equivalent(known.Found->Folder, m_Loaded[i]->Folder, code))
			continue;
		UnloadFrom(i);
		hasChanged = true;
	}

	std::vector<Error> problems;
	const size_t before = m_Loaded.size();
	size_t done = 0;
	for (const PluginUse& use : uses)
	{
		if (m_Follower)
			m_Follower(done++, uses.size());
		if (LoadedPlugin* loaded = FindLoaded(use.Id))
		{
			const bool isSame =
				loaded->Use.Settings == use.Settings && loaded->Use.SettingsVersion == use.SettingsVersion;
			loaded->Use = use;
			const auto settings = loaded->Settings.find(SettingsScope::Project);
			if (isSame || settings == loaded->Settings.end())
				continue;
			settings->second = ReadSaved(settings->second.Value.GetType(), use.SettingsVersion, use.Settings, use.Id);
			SettingsHaveChanged(*loaded);
			continue;
		}
		std::vector<std::string> path;
		Known& known = m_Known[use.Id];
		known.Problem.clear();
		if (const Result<void> good = LoadWithNeeds(use.Id, path); !good)
		{
			Error problem = good.GetError();
			known.Problem = problem.Describe();
			problem.Message = std::format("the plugin {} is not loaded: {}", use.Id, problem.Message);
			Log::Error("Plugin", "{}", problem.Describe());
			problems.push_back(std::move(problem));
		}
	}
	if (hasChanged || m_Loaded.size() != before)
	{
		m_Targets.EachWorld(
			[&](World& world)
			{
				const std::vector<Error> kept = world.ReadKept();
				problems.insert(problems.end(), kept.begin(), kept.end());
			});
		const std::vector<Error> files = m_Targets.Assets.Refresh();
		problems.insert(problems.end(), files.begin(), files.end());
	}
	return problems;
}

// What it needs comes first. `path` are those that led here.
Result<void> PluginLoader::LoadWithNeeds(const std::string& id, std::vector<std::string>& path)
{
	if (FindLoaded(id))
		return {};
	const auto use = std::ranges::find(m_Uses, id, &PluginUse::Id);
	if (use == m_Uses.end())
		return Error{std::format("the project does not use {}. Plugin.Use adds it", id)};
	const Known& known = m_Known[id];
	if (!known.Found)
	{
		std::vector<std::string> places;
		for (const std::filesystem::path& place : m_Folders.Places)
			places.push_back(PathToUtf8(place));
		return Error{std::format("{} was not found. Plugins are searched for in the project's folder {}{}{}", id,
			s_PluginsFolder, places.empty() ? "" : " and in ", JoinWords(places))};
	}
	if (std::ranges::find(path, id) != path.end())
	{
		path.push_back(id);
		return Error{std::format("plugins depend on each other in a loop: {}", JoinWords(path, "and then"))};
	}
	path.push_back(id);
	const FoundPlugin found = *known.Found;
	for (const PluginNeed& need : found.Manifest.Requires)
	{
		// A game does without those that are only for the editor. All others were there when it was exported.
		if (m_Folders.IsForPlayers && std::ranges::find(m_Uses, need.Id, &PluginUse::Id) == m_Uses.end())
			continue;
		if (const Result<void> good = LoadWithNeeds(need.Id, path); !good)
			return Error{std::format("it needs {}: {}", need.Id, good.GetError().Describe())};
		const std::string& there = FindLoaded(need.Id)->Version;
		if (MajorVersion(there) != MajorVersion(need.Version) || CompareVersions(there, need.Version) < 0)
			return Error{std::format("it needs version {} of {}, or a later one that starts with {}, but {} was found",
				need.Version, need.Id, MajorVersion(need.Version), there)};
	}
	path.pop_back();
	return Load(found, *use);
}

Result<void> PluginLoader::Check(const FoundPlugin& found, const PluginUse& use) const
{
	const PluginManifest& manifest = found.Manifest;
	const std::string api = std::format("{}.{}", s_PluginApiMajor, s_PluginApiMinor);
	if (MajorVersion(manifest.EngineApi) != s_PluginApiMajor || CompareVersions(manifest.EngineApi, api) > 0)
		return Error{std::format(
			"it was made for version {} of the plugin interface, but this program has {}", manifest.EngineApi, api)};
	if (CompareVersions(manifest.Version, use.Version) < 0)
		return Error{std::format("the project was last used with its version {}, and this is the older {}, which may "
								 "not be able to read what was saved",
			use.Version, manifest.Version)};
	const Result<std::string> marker = ReadTextFile(MarkerOf(manifest.Id));
	if (!m_Folders.IsForPlayers && marker && !IsRunning(std::atoi(marker->c_str())))
		return Error{
			"the program crashed last time while it was loading it, so it is skipped. Plugin.Reload tries again"};
	return {};
}

Result<void> PluginLoader::Load(const FoundPlugin& found, const PluginUse& use)
{
	const PluginManifest& manifest = found.Manifest;
	if (const Result<void> good = Check(found, use); !good)
		return good;
	if (!m_Folders.IsForPlayers)
		RemoveOldCopies(CopyFolder());
	auto made = std::make_unique<LoadedPlugin>();
	made->Id = manifest.Id;
	made->Version = manifest.Version;
	made->Folder = found.Folder;
	made->Use = use;
	made->UserSettings = m_Folders.User / "PluginSettings" / (manifest.Id + ".json");
	made->Guard = std::make_shared<PluginGuard>(manifest.Id);
	made->Tasks = std::make_unique<PluginTasks>(manifest.Id, made->Guard);
	for (const PluginNeed& need : manifest.Requires)
		made->Needs.push_back(need.Id);
	LoadedPlugin& plugin = *m_Loaded.emplace_back(std::move(made));

	std::error_code ignored;
	const std::filesystem::path marker = MarkerOf(plugin.Id);
	if (!m_Folders.IsForPlayers)
		static_cast<void>(WriteTextFile(marker, std::to_string(ThisProcess())));
	Result<void> good = LoadParts(plugin, manifest);
	if (good)
		good = LoadMore(plugin, manifest);
	if (good)
		Log::Info("Plugin", "Loaded {} {}", plugin.Id, plugin.Version);
	else
		UnloadLast();
	std::filesystem::remove(marker, ignored);
	return good;
}

Result<void> PluginLoader::LoadParts(LoadedPlugin& plugin, const PluginManifest& manifest)
{
	if (manifest.Runtime.empty())
		return {};
	Result<std::shared_ptr<PluginModule>> module = PluginModule::Open(plugin.Folder, manifest.Runtime, CopyFolder());
	if (!module)
		return module.GetError();
	plugin.Modules.push_back(*module);
	const auto create = (*module)->Find<Plugin* (*)()>(s_PluginCreateFunction);
	if (!create)
		return Error{"its module for games contains no ENGINE_PLUGIN"};
	RegistrarOn<PluginRegistrar> registrar(PluginIntake(m_Targets, plugin, *module));
	Result<void> good = plugin.Guard->Run("the beginning",
		[&]() -> Result<void>
		{
			plugin.Object.reset(create());
			return plugin.Object->Register(registrar);
		});
	if (!good)
		return good;
	plugin.Host = std::make_unique<HostOn<PluginHost>>(m_Targets, plugin, CacheOf(plugin));
	good = plugin.Guard->Run("the start", [&] { return plugin.Object->Start(*plugin.Host); });
	plugin.IsStarted = good.IsOk();
	return good;
}

void PluginLoader::UnloadLast()
{
	std::unique_ptr<LoadedPlugin> plugin = std::move(m_Loaded.back());
	m_Loaded.pop_back();
	StopMore(*plugin);
	if (plugin->IsStarted)
		static_cast<void>(plugin->Guard->Run("the end",
			[&]() -> Result<void>
			{
				plugin->Object->Stop();
				return {};
			}));
	plugin->Tasks->StopAll();

	RemoveMore(*plugin);
	std::erase_if(m_Targets.Systems, [&](const System& system) { return system.Owner == plugin->Id; });
	std::erase_if(m_Targets.Functions, [&](const ScriptFunction& function) { return function.Owner == plugin->Id; });
	std::erase_if(m_Targets.Actions, [&](const PluginAction& action) { return action.Owner == plugin->Id; });
	std::erase_if(m_Targets.Transports, [&](const TransportKind& kind) { return kind.Owner == plugin->Id; });
	std::erase_if(m_Targets.Lobbies, [&](const LobbyKind& kind) { return kind.Owner == plugin->Id; });
	for (const ComponentType* type : m_Targets.Components.All())
		if (type->Owner == plugin->Id)
		{
			m_Targets.EachWorld(
				[&](World& world) { world.KeepAll(*type, std::format("the plugin {} is not loaded", plugin->Id)); });
			m_Targets.Components.Remove(*type);
		}
	m_Targets.Assets.RemoveOwner(plugin->Id);

	const std::string id = plugin->Id;
	const std::vector<std::weak_ptr<PluginModule>> modules(plugin->Modules.begin(), plugin->Modules.end());
	plugin.reset();
	if (std::ranges::any_of(modules, [](const auto& module) { return !module.expired(); }))
		Log::Info("Plugin", "{} was unloaded. Its code stays in memory until its last asset is released", id);
}

void PluginLoader::UnloadFrom(size_t first)
{
	while (m_Loaded.size() > first)
		UnloadLast();
}

void PluginLoader::UnloadAll()
{
	UnloadFrom(0);
	m_Known.clear();
	m_Uses.clear();
}

void PluginLoader::Forget(const std::string& id)
{
	std::error_code ignored;
	std::filesystem::remove(MarkerOf(id), ignored);
	const auto found = std::ranges::find(m_Loaded, id, &LoadedPlugin::Id);
	if (found != m_Loaded.end())
		UnloadFrom(static_cast<size_t>(found - m_Loaded.begin()));
}

LoadedPlugin* PluginLoader::FindLoaded(std::string_view id) const
{
	const auto found = std::ranges::find(m_Loaded, id, &LoadedPlugin::Id);
	return found == m_Loaded.end() ? nullptr : found->get();
}

const LoadedPlugin* PluginLoader::Find(std::string_view id) const
{
	return FindLoaded(id);
}

std::vector<PluginStatus> PluginLoader::List() const
{
	std::vector<PluginStatus> all;
	for (const auto& [id, known] : m_Known)
	{
		PluginStatus status{.Id = id, .IsUsed = known.IsUsed, .Problem = known.IsUsed ? known.Problem : ""};
		if (known.Found)
		{
			status.Manifest = known.Found->Manifest;
			status.Folder = known.Found->Folder;
		}
		if (const LoadedPlugin* loaded = Find(id))
		{
			status.IsActive = true;
			status.Failures = loaded->Guard->Failures();
		}
		all.push_back(std::move(status));
	}
	return all;
}

Result<void> PluginLoader::SetUserSettings(const std::string& id, const Json& values)
{
	LoadedPlugin* plugin = FindLoaded(id);
	const auto found =
		plugin ? plugin->Settings.find(SettingsScope::User) : std::map<SettingsScope, PluginSettings>::iterator();
	if (!plugin || found == plugin->Settings.end())
		return Error{std::format("the plugin {} {}", id, plugin ? "has no settings for the user" : "is not loaded")};
	PluginSettings& settings = found->second;
	if (!settings.Problem.empty())
		return Error{std::format("the saved settings cannot be read and would be lost. Repair or delete {}: {}",
			PathToUtf8(plugin->UserSettings), settings.Problem)};
	const Type& type = settings.Value.GetType();
	AnyValue changed(type, settings.Value.Data());
	if (const Result<void> good = SetFields(type, changed.Data(), values, id); !good)
		return good;
	const Result<void> good = WriteJsonFile(
		plugin->UserSettings, Json::MakeObject({{"format", s_SettingsFormat}, {"kind", "PluginSettings"},
								  {"version", type.Version}, {"settings", ToJson(type, changed.Data())}}));
	if (!good)
		return good;
	settings.Value = std::move(changed);
	SettingsHaveChanged(*plugin);
	return {};
}

void PluginLoader::SettingsHaveChanged(LoadedPlugin& plugin)
{
	if (plugin.IsStarted)
		static_cast<void>(plugin.Guard->Run("the change of settings",
			[&]() -> Result<void>
			{
				plugin.Object->SettingsChanged();
				return {};
			}));
	TellSettingsChanged(plugin);
	if (const Result<void> good = m_Targets.Assets.RenewProviders(plugin.Id); !good)
		Log::Error("Plugin", "The assets of {} cannot be listed: {}", plugin.Id, good.GetError().Describe());
}

void PluginLoader::Poll()
{
	for (const auto& plugin : m_Loaded)
	{
		plugin->Tasks->Poll();
		if (plugin->IsStarted && !plugin->HasFailedToUpdate)
			plugin->HasFailedToUpdate = !plugin->Guard->Run("the update",
				[&]() -> Result<void>
				{
					plugin->Object->Update();
					return {};
				});
	}
}

bool PluginLoader::HasTasks() const
{
	return std::ranges::any_of(m_Loaded, [](const auto& plugin) { return !plugin->Tasks->IsEmpty(); });
}

} // namespace Engine
