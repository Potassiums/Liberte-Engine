#pragma once
// The scripts of one game: which there are, and when they are called. docs/LUA.md has the order in which everything
// happens in a step.
//
// Nothing in here shows Lua, and nothing asks the clock: with the same seed and the same input the same game comes out.
#include "Engine/Core/Id.h"
#include "Engine/Core/Json.h"
#include "Engine/Script/ScriptError.h"
#include "Engine/Script/ScriptFunction.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Engine
{

class AssetDatabase;
class AudioWorld;
class InputReader;
class PhysicsWorld;
class ScriptGame;
class World;

// Something that went wrong while the game was played. The script it happened in is not called any more until its file
// is changed; everything else goes on.
struct ScriptProblem
{
	ScriptError What;
	AssetId Script;
	std::string Path; // Of the script.
	EntityId Entity;  // The first it happened with. None: the file itself cannot be used.
	std::string EntityName;
	std::string Function; // Which one the engine had called: "Update".
	uint64_t Step = 0;
	uint64_t Times = 1; // How many scripts it has stopped.
};

struct ScriptCounts
{
	size_t Running = 0;
	size_t Stopped = 0;
	size_t Bytes = 0; // All of them together.
};

struct ScriptOptions
{
	uint64_t Seed = 1; // Another one gives other random numbers.
	// The path of the scene that is played, and how to get one. Without a function they are read from the project.
	std::string Scene;
	std::function<Result<std::unique_ptr<World>>(const std::string& path)> OpenScene;
	std::vector<ScriptFunction> Functions; // Of plugins.
	std::filesystem::path Saves;           // Where Game.Save keeps what belongs to the player. Empty: nothing is kept.
};

class ScriptWorld final : public ScriptAccess
{
public:
	ScriptWorld(const ScriptParts& parts, double secondsPerStep, ScriptOptions options);
	~ScriptWorld() override;
	ScriptWorld(const ScriptWorld&) = delete;
	ScriptWorld& operator=(const ScriptWorld&) = delete;

	// Before everything else in a step: the scene that a script has asked for takes the place of this one. What it
	// needs is made in the same step, so that nobody sees it without.
	void BeginStep();
	// The two halves of a step: before characters and bodies are moved, and after. While the game is paused `step` is
	// that of the last one before it again and again.
	void StepBefore(uint64_t step);
	void StepAfter(uint64_t step);

	bool Has(Entity entity, std::string_view function) const override;
	uint64_t Run(Entity entity, std::string_view function) override;
	bool IsRunning(uint64_t run) const override;
	void Stop(uint64_t run) override;

	const std::vector<ScriptProblem>& Problems() const;
	ScriptCounts Counts() const;
	const std::string& Scene() const override;
	uint64_t ScenesBegun() const override;
	bool WantsToQuit() const; // A script said that the game is over.
	// Runs a line of Lua between two steps, and gives back what it returns. `self` is the first script of the entity
	// and `entity` the entity, if one is named.
	struct Answer
	{
		Json Value;
		std::vector<ScriptError> Problem; // One or none.
	};
	Answer Evaluate(const std::string& text, EntityId entity);

private:
	// Made when the first script is needed: a game without any pays nothing.
	ScriptGame& Wake();

	ScriptParts m_Parts;
	double m_SecondsPerStep;
	ScriptOptions m_Options;
	std::unique_ptr<ScriptGame> m_Game;
	uint64_t m_Step = 0;
	uint64_t m_SeenWorld = ~0ull;
};

} // namespace Engine
