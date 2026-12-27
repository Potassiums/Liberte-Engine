#include "Engine/PluginApi/PluginExport.h"
#include "SteamClient.h"
#include "SteamSdk.h"

namespace Steam
{

using namespace Engine;

struct ProjectChoices
{
	uint32_t AppId = 480;
};
static void Describe(StructBuilder<ProjectChoices>& type)
{
	type.Name("ProjectChoices")
		.Field("AppId", &ProjectChoices::AppId,
			{.Note = "The number that Steam has given the game. 480 is Valve's example, which everybody may use until "
					 "there is one. A change counts after a restart",
				.Min = 1});
}

class SteamPlugin final : public Plugin
{
public:
	Result<void> Register(PluginRegistrar& registrar) override
	{
		if (const Result<void> good = registrar.AddSettings<ProjectChoices>(SettingsScope::Project); !good)
			return good;
		if (const Result<void> good = registrar.AddTransport({
				.Name = "steam",
				.Note = "To players by their Steam ID, through Valve's relays. It needs Steam running and signed in.",
				.Open = [this] { return SteamClient::Open(m_Client, AppId()); },
			});
			!good)
			return good;
		return registrar.AddLobbyService({
			.Name = "steam",
			.Note = "To everybody on Steam who plays the same, and with the user's friends. It needs Steam running and "
					"signed in.",
			.Open = [this] { return Result(SteamClient::OpenLobbies(m_Client, AppId())); },
			.ConnectsAtStart = true, // Steam's overlay only finds a graphics device that is made later.
		});
	}
	Result<void> Start(PluginHost& host) override
	{
		m_Host = &host;
		// Steam itself starts with the first who wants to use it: it shows the user as playing from then on.
		m_Client = std::make_shared<SteamClient>(
			MakeSteamSdk(), [&host](const std::string& message) { host.Log(PluginHost::Level::Info, message); });
		return {};
	}
	void Update() override { m_Client->Update(); }
	void Stop() override { m_Client->Stop(); }

private:
	uint32_t AppId() const { return m_Host->Settings<ProjectChoices>(SettingsScope::Project).AppId; }

	PluginHost* m_Host = nullptr;
	std::shared_ptr<SteamClient> m_Client;
};

} // namespace Steam

ENGINE_PLUGIN(Steam::SteamPlugin)
