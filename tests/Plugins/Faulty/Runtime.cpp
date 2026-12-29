// Has one of everything that the program calls, and each of them can throw.
#include "Engine/Network/MemoryTransport.h"
#include "Engine/PluginApi/PluginExport.h"
#include "Fault.h"

#include <utility>

namespace Faulty
{

using namespace Engine;

struct Part
{
	int Number = 0;
};
static void Describe(StructBuilder<Part>& type)
{
	type.Name("Part").Version(2).Field("Number", &Part::Number);
	type.Upgrade(1, [](Json&) { ThrowIn("Upgrade"); });
	type.Check(
		[](const Part&) -> Result<void>
		{
			ThrowIn("Check");
			return {};
		});
}

class ThingFile final : public AssetFile
{
public:
	std::vector<AssetPart> Parts() const override
	{
		ThrowIn("Parts");
		return {};
	}
	Result<std::shared_ptr<const void>> Read(const AssetPart*) override
	{
		ThrowIn("ReadFile");
		return std::shared_ptr<const void>(std::make_shared<Thing>());
	}
};

class Things final : public AssetProvider
{
public:
	std::string Name() const override
	{
		ThrowIn("ProviderName");
		return "Things";
	}
	Result<std::vector<ProvidedAsset>> List() override
	{
		ThrowIn("List");
		return std::vector<ProvidedAsset>{{"one", Thing::s_AssetKind, "One"}};
	}
	Result<std::shared_ptr<const void>> Read(const ProvidedAsset&) override
	{
		ThrowIn("ReadProvided");
		return std::shared_ptr<const void>(std::make_shared<Thing>());
	}
};

// Reaches itself, and throws in each of its functions.
class Way final : public Transport
{
public:
	Result<void> Listen(const std::string& address) override
	{
		ThrowIn("Listen");
		return m_Way.Listen(address);
	}
	std::string Address() const override
	{
		ThrowIn("Address");
		return m_Way.Address();
	}
	void StopListening() override
	{
		ThrowIn("StopListening");
		m_Way.StopListening();
	}
	Result<ConnectionId> Connect(const std::string& address) override
	{
		ThrowIn("Connect");
		return m_Way.Connect(address);
	}
	void Close(ConnectionId connection) override
	{
		ThrowIn("Close");
		m_Way.Close(connection);
	}
	Result<void> Send(ConnectionId connection, uint8_t channel, Delivery way, std::span<const std::byte> bytes) override
	{
		ThrowIn("Send");
		return m_Way.Send(connection, channel, way, bytes);
	}
	void Flush() override
	{
		ThrowIn("Flush");
		m_Way.Flush();
	}
	void Update(double seconds, std::vector<TransportEvent>& events) override
	{
		m_Way.Update(seconds, events);
		ThrowIn("UpdateTransport"); // With what has arrived in its hands.
	}
	ConnectionNumbers Numbers(ConnectionId connection) const override
	{
		ThrowIn("Numbers");
		return m_Way.Numbers(connection);
	}

private:
	MemoryTransport m_Way{std::make_shared<MemoryNetwork>(), "faulty"};
};

// Finds itself, knows itself, invites itself, and throws in each of its functions.
class Lobbies final : public LobbyService
{
public:
	Result<void> Open(const LobbyGame&, const Lobby& lobby) override
	{
		ThrowIn("OpenLobby");
		m_Own = lobby;
		return {};
	}
	void Close() override
	{
		ThrowIn("CloseLobby");
		m_Own.reset();
	}
	Result<void> Find(const LobbyGame&, const LobbyData&) override
	{
		ThrowIn("FindLobbies");
		m_IsLooking = true;
		return {};
	}
	std::optional<LobbyAnswer> Update(double) override
	{
		ThrowIn("UpdateLobbies");
		if (!std::exchange(m_IsLooking, false))
			return {};
		return LobbyAnswer{.Lobbies = m_Own ? std::vector{*m_Own} : std::vector<Lobby>()};
	}
	Result<void> Connect() override
	{
		ThrowIn("ConnectLobbies");
		return {};
	}
	std::string MyName() override
	{
		ThrowIn("MyName");
		return "Faulty";
	}
	std::vector<LobbyFriend> Friends() override
	{
		ThrowIn("Friends");
		return {{.Id = "1", .Name = "Faulty", .IsOnline = true}};
	}
	Result<void> Invite(const std::string&) override
	{
		ThrowIn("Invite");
		m_IsInvited = true;
		return {};
	}
	std::optional<Lobby> TakeInvitation(const LobbyGame&) override
	{
		ThrowIn("TakeInvitation");
		return std::exchange(m_IsInvited, false) ? m_Own : std::nullopt;
	}

private:
	std::optional<Lobby> m_Own;
	bool m_IsLooking = false;
	bool m_IsInvited = false;
};

class FaultyPlugin final : public Plugin
{
public:
	FaultyPlugin() { ThrowIn("Constructor"); }
	Result<void> Register(PluginRegistrar& registrar) override
	{
		if (const Result<void> good = registrar.AddComponent<Part>(); !good)
			return good;
		if (const Result<void> good = registrar.AddSettings<Part>(SettingsScope::User); !good)
			return good;
		if (const Result<void> good = registrar.AddSystem({"Fail", [](PluginStep&) { ThrowIn("System"); }}); !good)
			return good;
		InputAction action{.Name = "Break", .Bindings = {{.Control = InputControl::Pause}}};
		if (IsChosen("NoControls"))
			action.Bindings.clear();
		if (const Result<void> good = registrar.AddInputAction(action); !good)
			return good;
		if (IsChosen("SameAction"))
			if (const Result<void> good = registrar.AddInputAction(action); !good)
				return good;
		if (!IsChosen("NoProvider"))
			if (const Result<void> good = registrar.AddProvider(std::make_unique<Things>()); !good)
				return good;
		if (IsChosen("SameProvider"))
			if (const Result<void> good = registrar.AddProvider(std::make_unique<Things>()); !good)
				return good;
		if (const Result<void> good = registrar.AddFunction<void, void>("Fail", "Throws.",
				[](PluginStep&) -> Result<void>
				{
					ThrowIn("Function");
					return {};
				});
			!good)
			return good;
		if (const Result<void> good = registrar.AddTransport({.Name = IsChosen("TransportName") ? "udp" : "faulty",
				.Note = "",
				.Open = []() -> Result<std::unique_ptr<Transport>>
				{
					ThrowIn("OpenTransport");
					return std::unique_ptr<Transport>(IsChosen("NoTransport") ? nullptr : std::make_unique<Way>());
				}});
			!good)
			return good;
		if (const Result<void> good = registrar.AddLobbyService({.Name = IsChosen("LobbyName") ? "local" : "faulty",
				.Note = "",
				.Open = []() -> Result<std::unique_ptr<LobbyService>>
				{
					ThrowIn("OpenLobbies");
					return std::unique_ptr<LobbyService>(IsChosen("NoLobbies") ? nullptr : std::make_unique<Lobbies>());
				}});
			!good)
			return good;
		// After all the others, which then have to be taken out again.
		ThrowIn("Register");
		return registrar.AddImporter({
			.Kind = Thing::s_AssetKind,
			.Extensions = {".thing"},
			.Open = [](const AssetSource&) -> Result<std::unique_ptr<AssetFile>>
			{
				ThrowIn("Open");
				return std::unique_ptr<AssetFile>(std::make_unique<ThingFile>());
			},
			.ListCompanions = [](const std::filesystem::path&) -> Result<std::vector<std::string>>
			{
				ThrowIn("ListCompanions");
				return std::vector<std::string>();
			},
		});
	}
	Result<void> Start(PluginHost&) override
	{
		ThrowIn("Start");
		return {};
	}
	void SettingsChanged() override { ThrowIn("SettingsChanged"); }
	void Update() override { ThrowIn("Update"); }
	void Stop() override { ThrowIn("Stop"); }
};

} // namespace Faulty

ENGINE_PLUGIN(Faulty::FaultyPlugin)
