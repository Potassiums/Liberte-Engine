#pragma once
// The grounds of terrains while they are worked on. A change is seen at once by all that show or use a terrain. Its
// file follows when nobody has changed anything for a moment, because a brush changes it many times a second.
#include "Engine/Assets/AssetDatabase.h"
#include "Engine/Terrain/GroundFile.h"
#include "Engine/Terrain/Terrain.h"

#include <chrono>
#include <map>

namespace Engine::Editor
{

class GroundKeeper
{
public:
	using Clock = std::chrono::steady_clock;
	static constexpr std::chrono::milliseconds s_Quiet{1000};         // So long after the last change it is written.
	static constexpr std::chrono::milliseconds s_NextAttempt{10'000}; // After it could not be.

	explicit GroundKeeper(AssetDatabase& assets)
		: m_Assets(assets)
	{
	}

	// As it is now, for whoever wants to change it: what another program has saved meanwhile is taken over first. An
	// error if it cannot be changed.
	Result<std::shared_ptr<const Ground>> Read(AssetId id);
	void Set(AssetId id, std::shared_ptr<const Ground> ground);

	bool HasUnwritten() const { return !m_Unwritten.empty(); }
	// At once. What another program has changed or taken away meanwhile stays as that has left it, which the log says.
	Result<void> Write();
	void WriteWhenQuiet(Clock::time_point now = Clock::now());
	void Forget(); // Without writing anything.

private:
	struct Unwritten
	{
		std::shared_ptr<const Ground> Content;
		uint32_t Version = 0; // Of the asset when it was changed.
	};
	struct Writer
	{
		GroundPacker Packer;
		std::shared_ptr<const Ground> Last; // What is in the file
		uint32_t Version = 0;               // while the asset has this one.
	};
	// Whether what is unwritten may still be written over its file. `mayTrustTime`: see AssetDatabase::FollowFile.
	bool IsCurrent(AssetId id, const Unwritten& change, bool mayTrustTime);

	AssetDatabase& m_Assets;
	std::map<AssetId, Unwritten> m_Unwritten;
	std::map<AssetId, Writer> m_Writers;
	Clock::time_point m_WriteAt{};
};

} // namespace Engine::Editor
