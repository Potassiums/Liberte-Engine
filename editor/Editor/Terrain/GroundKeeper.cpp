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
			std::format("the terrain '{}' {}. Terrain.MakeUnique makes a copy that can be edited", (*entry)->Name,
				(*entry)->Provider.empty() ? "belongs to the engine"
										   : "comes from " + (*entry)->Provider + ", outside the project")};
	if (const Result<void> good = m_Assets.ExpectNotReplaced(id); !good)
		return good.GetError();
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
		return Error{"no longer exists", (*entry)->Path};
	if ((allowed & std::filesystem::perms::owner_write) == std::filesystem::perms::none)
		return Error{"is write-protected, so the terrain cannot be edited", (*entry)->Path};
	return m_Assets.Kept<GroundBook>().Load(id);
}

void GroundKeeper::Set(AssetId id, std::shared_ptr<const Ground> ground)
{
	if (!m_Assets.Find(id))
		return;
	Writer& writer = m_Writers[id];
	const uint64_t hash = m_Assets.HashOf(id);
	if (!writer.Last || writer.Hash != hash)
		writer = {.Last = m_Assets.Kept<GroundBook>().Find(id), .Hash = hash};
	Unwritten& unwritten = m_Unwritten[id] = {.Content = std::move(ground), .Hash = hash};
	Show(id, unwritten);
	m_WriteAt = Clock::now() + s_Quiet;
}

void GroundKeeper::Show(AssetId id, Unwritten& change)
{
	change.Version = m_Assets.Find(id)->Version;
	m_Assets.Kept<GroundBook>().Put(id, change.Content);
}

bool GroundKeeper::IsCurrent(AssetId id, Unwritten& change, bool mayTrustTime)
{
	const AssetEntry* entry = m_Assets.Find(id);
	const std::optional<std::filesystem::path> file = entry ? m_Assets.FileToChange(id) : std::nullopt;
	std::error_code code;
	if (!file || !std::filesystem::exists(*file, code))
	{
		Log::Warning(
			"Terrain", "{} no longer exists, so its last changes were not saved", entry ? entry->Path : id.ToText());
		return false;
	}
	m_Assets.FollowFile(id, mayTrustTime);
	if (m_Assets.HashOf(id) == change.Hash)
	{
		// Else everybody would read the file for the new version, which does not have this yet.
		if (entry->Version != change.Version && !entry->ReplacedBy)
			Show(id, change);
		return true;
	}
	Log::Warning("Terrain",
		"{} was also changed by another program. That version is used, and the last changes made here are lost",
		entry->Path);
	return false;
}

Result<void> GroundKeeper::Write()
{
	Result<void> result;
	for (auto change = m_Unwritten.begin(); change != m_Unwritten.end();)
	{
		auto& [id, unwritten] = *change;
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
				writer.Hash = m_Assets.HashOf(id);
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
		Log::Error("Terrain", "{}. The editor will try again soon", good.GetError().Describe());
	}
}

void GroundKeeper::SetReplacements(const std::vector<AssetReplacement>& replacements)
{
	if (replacements == m_Assets.Replacements())
		return;
	if (const Result<void> good = Write(); !good)
		Log::Error("Terrain", "{}. The editor will try again soon", good.GetError().Describe());
	m_Assets.SetReplacements(replacements);
	// What could not be written stays to be written, and is shown wherever nothing replaces it.
	for (auto& [id, unwritten] : m_Unwritten)
		if (const AssetEntry* const entry = m_Assets.Find(id); entry && !entry->ReplacedBy)
			Show(id, unwritten);
}

void GroundKeeper::Forget()
{
	m_Unwritten.clear();
	m_Writers.clear();
}

} // namespace Engine::Editor
