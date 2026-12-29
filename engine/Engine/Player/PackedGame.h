#pragma once
// A game as it is exported (docs/EXPORT.md): opened from the pack beside its program and ready to be played. It knows
// neither a window nor a graphics card.
#include "Engine/Assets/Pack.h"
#include "Engine/Game/Simulation.h"
#include "Engine/Plugin/PluginLoader.h"

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace Engine
{

// Always the same, so that a program that somebody gave another name still finds it.
inline constexpr const char* s_GamePackName = "Game.pack";

// What a pack says besides its files.
struct PackNotes
{
	std::string EngineVersion;
	Json Assets = Json::MakeArray(); // As AssetDatabase::NotesOf gives them.
	// All files that belong to the exported game, from its folder. Whoever exports it again may replace these.
	std::vector<std::string> Files;
	std::string Program; // What is in it, as a hash: its file may have got another name.

	Json ToJson() const;
	static Result<PackNotes> Read(const Json& notes, const std::string& file);
};

class PackedGame
{
public:
	// `user`: where the game writes what belongs to its player. Empty: UserFolder(<its name>). An error says why the
	// game cannot be played at all. What is only a pity goes to the log.
	static Result<std::unique_ptr<PackedGame>> Open(
		const std::filesystem::path& folder, const std::filesystem::path& user = {});
	~PackedGame();
	PackedGame(const PackedGame&) = delete;
	PackedGame& operator=(const PackedGame&) = delete;

	const ProjectSettings& Settings() const { return m_Settings; }
	const std::filesystem::path& User() const { return m_User; }
	AssetDatabase& Assets() { return m_Assets; }

	// Begins the start scene. `seed`: of all that is random in scripts. 0: another one each time. Without a player the
	// keys are those of the project, whatever somebody here has chosen, and nothing is written. Such a game has no
	// network either unless it `reachesOthers`: friends of whoever sits here would see it.
	Result<void> Begin(uint64_t seed = 0, bool hasPlayer = true, bool reachesOthers = false);
	Simulation& Game() { return *m_Game; } // After Begin.
	void Poll() { m_Plugins->Poll(); }     // Again and again, between steps.

	// Opens every scene and every asset once, and says what is wrong with them.
	std::vector<Error> Check();

private:
	PackedGame();
	Result<void> Read(const std::filesystem::path& folder, const std::filesystem::path& user);

	ProjectSettings m_Settings;
	std::filesystem::path m_User;
	std::shared_ptr<const Pack> m_Pack;
	// Where plugins put what they bring, which has to be there until they are gone.
	ComponentRegistry m_Components;
	std::vector<System> m_Systems;
	std::vector<ScriptFunction> m_Functions;
	std::vector<PluginAction> m_Actions;
	std::vector<TransportKind> m_Transports;
	std::vector<LobbyKind> m_Lobbies;
	AssetDatabase m_Assets;
	// What may have something of theirs in it stands below, so that it goes away before they do.
	std::unique_ptr<PluginLoader> m_Plugins;
	PrefabBook m_Prefabs;
	std::unique_ptr<Simulation> m_Game;
};

} // namespace Engine
