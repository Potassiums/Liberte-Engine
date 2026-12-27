#include "Editor/Terrain/GroundKeeper.h"

#include "Engine/Core/Log.h"

#include <format>

namespace Engine::Editor
{

Result<std::shared_ptr<const Ground>> GroundKeeper::Read(AssetId id)
{
	const Result<const AssetEntry*> entry = m_Assets.Expect(id, Ground::s_AssetKind);
	if (!entry)
		return entry.GetError();
	const std::optional<std::filesystem::path> file = m_Assets.FileToChange(id);
	if (!file)
		return Error{
			std::format("the terrain '{}' {}. Terrain.MakeOwn makes a copy that can be changed", (*entry)->Name,
				(*entry)->Provider.empty() ? "belongs to the engine"
										   : "comes from " + (*entry)->Provider + ", outside of the project")};
	// Each dab of a brush asks for it, and a large one takes long to read. Write looks more closely.
	constexpr bool MayTrustTime = true;
	const auto unwritten = m_Unwritten.find(id);
	if (unwritten != m_Unwritten.end())
	{
		if (IsCurrent(id, unwritten->second, MayTrustTime))
			return unwritten->second.Content;
		m_Unwritten.erase(unwritten);
	}
	else
		m_Assets.FollowFile(id, MayTrustTime);
	std::error_code code;
	const std::filesystem::perms allowed = std::filesystem::status(*file, code).permissions();
	if (code)
		return Error{"is not there any more", (*entry)->Path};
	if ((allowed & std::filesystem::perms::owner_write) == std::filesystem::perms::none)
		return Error{"is write-protected, so the terrain cannot be changed", (*entry)->Path};
	return m_Assets.Kept<GroundBook>().Load(id);
}

void GroundKeeper::Set(AssetId id, std::shared_ptr<const Ground> ground)
{
	const AssetEntry* entry = m_Assets.Find(id);
	if (!entry)
		return;
	Writer& writer = m_Writers[id];
	if (!writer.Last || writer.Version != entry->Version)
		writer = {.Last = m_Assets.Kept<GroundBook>().Find(id), .Version = entry->Version};
	m_Assets.Kept<GroundBook>().Put(id, ground);
	m_Unwritten[id] = {std::move(ground), entry->Version};
	m_WriteAt = Clock::now() + s_Quiet;
}

bool GroundKeeper::IsCurrent(AssetId id, const Unwritten& change, bool mayTrustTime)
{
	const AssetEntry* entry = m_Assets.Find(id);
	const std::optional<std::filesystem::path> file = entry ? m_Assets.FileToChange(id) : std::nullopt;
	std::error_code code;
	if (!file || !std::filesystem::exists(*file, code))
	{
		Log::Warning("Terrain", "{} is not there any more, so its last changes were not written",
			entry ? entry->Path : id.ToText());
		return false;
	}
	m_Assets.FollowFile(id, mayTrustTime);
	if (entry->Version == change.Version)
		return true;
	Log::Warning("Terrain",
		"{} was changed by another program too. What that has saved counts, and the last changes made here are gone",
		entry->Path);
	return false;
}

Result<void> GroundKeeper::Write()
{
	Result<void> result;
	for (auto change = m_Unwritten.begin(); change != m_Unwritten.end();)
	{
		const auto& [id, unwritten] = *change;
		if (IsCurrent(id, unwritten, false))
		{
			Writer& writer = m_Writers[id];
			const std::shared_ptr<const Ground> content = unwritten.Content;
			if (!writer.Last || !writer.Last->HasSameBlocks(*content))
			{
				if (const Result<void> good = m_Assets.Rewrite(id, writer.Packer.Pack(*content)); !good)
				{
					result = good;
					++change;
					continue;
				}
				writer.Last = content;
			}
		}
		change = m_Unwritten.erase(change);
	}
	return result;
}

void GroundKeeper::WriteWhenQuiet(Clock::time_point now)
{
	if (m_Unwritten.empty() || now < m_WriteAt)
		return;
	if (const Result<void> good = Write(); !good)
	{
		m_WriteAt = now + s_NextAttempt;
		Log::Error("Terrain", "{}. It is tried again soon", good.GetError().Describe());
	}
}

void GroundKeeper::Forget()
{
	m_Unwritten.clear();
	m_Writers.clear();
}

} // namespace Engine::Editor
