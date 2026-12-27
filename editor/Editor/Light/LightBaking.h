#pragma once
// Bakes the light of boxes with a GlobalIllumination into files of the project, one after the other and a little with
// each Poll, so that the editor stays usable meanwhile.
#include "Engine/Render/LightBaker.h"

#include <deque>
#include <future>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace Engine::Editor
{

class Session;

class LightBaking
{
public:
	explicit LightBaking(Session& session);
	~LightBaking();
	LightBaking(const LightBaking&) = delete;
	LightBaking& operator=(const LightBaking&) = delete;

	// Each of the scene as it is when its turn comes: all of them, or none if there is something wrong with one.
	// `path`: of the file, from the project's folder. Empty: the one that the box alone shows already, else a new one
	// beside the scene. Returns which files it will be.
	Result<std::vector<std::string>> Begin(std::span<const EntityId> boxes, const std::string& path = {});
	// Goes on. When a box is done its file is written and the box shows it, which is a step of the history.
	void Poll();
	// Waits until all of them are done, or one has failed.
	Result<void> Finish();
	void Cancel(); // All of them. Files that are written stay.
	void Cancel(EntityId box);
	// With the present one, before plugins are taken out: the baker's copy of the scene may have components of theirs.
	void BeginAnew();

	bool IsRunning() const { return !m_Jobs.empty(); }
	bool IsWaiting() const; // Only for the end of a game, of a group or of a drag: until then there is nothing to do.
	void Hold(bool isHeld) { m_IsHeld = isHeld; } // Something is being dragged, which is to stay a single step.
	size_t Left() const { return m_Jobs.size(); }
	std::optional<float> ShareOf(EntityId box) const; // How much of it is done, 0 to 1. Nothing: it is not to be baked.

private:
	struct Job
	{
		EntityId Box;
		std::filesystem::path File;
		AssetId Shown; // What the file is already. It may get another name meanwhile.
	};
	Result<Job> Plan(EntityId box, const std::string& path, const std::deque<Job>& before) const;
	Result<bool> Step(); // True: the first job is done.
	Result<void> Keep(const std::vector<std::byte>& bytes);

	Session& m_Session;
	std::deque<Job> m_Jobs;
	std::unique_ptr<LightBaker> m_Baker;                          // Of the first one.
	std::future<std::vector<std::byte>> m_Packing;                // Then its light becomes a file, on another thread.
	std::optional<std::vector<std::byte>> m_Packed;               // Which waits here while nothing may be changed.
	std::vector<std::future<std::vector<std::byte>>> m_Abandoned; // Nobody waits for the end of these.
	std::optional<Error> m_Failure;                               // Of the last one that did.
	bool m_IsHeld = false;
};

} // namespace Engine::Editor
