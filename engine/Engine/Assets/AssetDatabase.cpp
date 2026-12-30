#include "Engine/Assets/AssetDatabase.h"

#include "Engine/Animation/AnimationCurves.h"
#include "Engine/Animation/AnimationGraph.h"
#include "Engine/Assets/BuiltIn.h"
#include "Engine/Assets/Gltf.h"
#include "Engine/Assets/Material.h"
#include "Engine/Assets/Texture.h"
#include "Engine/Audio/Sound.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Log.h"
#include "Engine/Interface/Font.h"
#include "Engine/Particles/ParticleEffect.h"
#include "Engine/Render/BakedLight.h"
#include "Engine/Script/Script.h"
#include "Engine/ShaderGraph/ShaderGraph.h"
#include "Engine/Terrain/GroundFile.h"
#include "Engine/World/Prefab.h"

#include <algorithm>
#include <chrono>
#include <format>
#include <set>
#include <system_error>
#include <unordered_set>
#include <utility>

namespace Engine
{

static constexpr const char* s_LabelExtension = ".asset";
static constexpr int s_LabelFormat = 1;

static std::string NoImporterFor(const std::string& path)
{
	return path + ", which cannot be read. The plugin for it may not be loaded";
}

namespace
{

// One that is opened by whoever first reads it.
class LateFile final : public AssetFile
{
public:
	LateFile(const AssetImporter& importer, AssetSource source, const std::optional<AnyValue>& settings)
		: m_Open(importer.Open),
		  m_Source(std::move(source))
	{
		if (settings)
			m_Source.Settings = m_Settings.emplace(settings->GetType(), settings->Data()).Data();
	}
	Result<std::shared_ptr<const void>> Read(const AssetPart* part) override
	{
		if (!m_File)
		{
			Result<std::unique_ptr<AssetFile>> opened = m_Open(m_Source);
			if (!opened)
				return opened.GetError();
			m_File = opened.Take();
		}
		return m_File->Read(part);
	}

private:
	decltype(AssetImporter::Open) m_Open;
	std::optional<AnyValue> m_Settings; // Its own, since those of the asset can be changed at any time.
	AssetSource m_Source;
	std::unique_ptr<AssetFile> m_File;
};

} // namespace

struct AssetDatabase::Label
{
	AssetId Id;
	uintmax_t Size = 0;
	uint64_t Hash = 0;
	std::optional<AnyValue> Settings;
	std::optional<Origin> CopiedFrom;
};

std::filesystem::path AssetDatabase::LabelOf(std::filesystem::path path)
{
	path += s_LabelExtension;
	return path;
}

AssetDatabase::AssetDatabase()
	: m_BuiltIn(OpenBuiltIn())
{
	AddImporter(MakeGltfImporter());
	AddImporter(MakeMaterialImporter());
	AddImporter(MakePictureImporter());
	AddImporter(MakeAnimationImporter());
	AddImporter(MakeAnimationGraphImporter());
	AddImporter(MakeShaderGraphImporter());
	AddImporter(MakeSoundImporter());
	AddImporter(MakeFontImporter());
	AddImporter(MakeScriptImporter());
	AddImporter(MakePrefabImporter());
	AddImporter(MakeParticleEffectImporter());
	AddImporter(MakeGroundImporter());
	AddImporter(MakeBakedLightImporter());
	ListBuiltIn();
}

void AssetDatabase::AddImporter(AssetImporter importer)
{
	m_Importers.push_back(std::move(importer));
}

bool AssetDatabase::HasProvider(std::string_view owner, std::string_view name) const
{
	return std::ranges::find(m_Providers, std::format("{}/{}", owner, name), &Provided::Name) != m_Providers.end();
}

void AssetDatabase::AddProvider(std::shared_ptr<AssetProvider> provider, std::string owner)
{
	assert(!HasProvider(owner, provider->Name())); // Their assets would have the same ids.
	std::string name = owner + "/" + provider->Name();
	m_Providers.push_back(
		{std::move(owner), std::move(provider), std::move(name), {}, {}, static_cast<uint32_t>(++m_Revision)});
}

void AssetDatabase::RemoveOwner(std::string_view owner)
{
	m_Revision++;
	m_OpenFiles.clear();
	const auto forget = [&](AssetId id)
	{
		m_Entries.erase(id);
		m_Loaded.erase(id);
	};
	m_MadeFromReplaced.reset();
	std::erase_if(m_Providers,
		[&](const Provided& provided)
		{
			if (provided.Owner != owner)
				return false;
			std::ranges::for_each(provided.Order, forget);
			return true;
		});
	std::erase_if(m_Files,
		[&](const auto& file)
		{
			if (file.second.Importer->Owner != owner)
				return false;
			forget(file.second.Id);
			if (const auto parts = m_Parts.find(file.second.Id); parts != m_Parts.end())
			{
				std::ranges::for_each(parts->second, forget);
				m_Parts.erase(parts);
			}
			m_Missing[file.second.Id] = NoImporterFor(file.first);
			return true;
		});
	std::erase_if(m_Importers, [&](const AssetImporter& importer) { return importer.Owner == owner; });
	ApplyReplacements();
}

Result<void> AssetDatabase::RenewProviders(std::string_view owner)
{
	Result<void> all;
	if (m_Folder.empty() && !m_Pack)
		return all;
	m_Revision++;
	for (Provided& provided : m_Providers)
		if (provided.Owner == owner)
		{
			provided.Version = static_cast<uint32_t>(m_Revision);
			if (const Result<void> good = ListProvided(provided); !good)
				all = good;
		}
	ApplyReplacements();
	return all;
}

const AssetImporter* AssetDatabase::ImporterFor(const std::filesystem::path& path) const
{
	std::string extension = PathToUtf8(path.extension());
	std::ranges::transform(
		extension, extension.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c; });
	for (const AssetImporter& importer : m_Importers)
		if (std::ranges::find(importer.Extensions, extension) != importer.Extensions.end())
			return &importer;
	return nullptr;
}

// ---------------------------------------------------------------------------------------------------------------------

Result<AssetDatabase::Label> AssetDatabase::ReadLabel(const std::filesystem::path& path, const Type* settings)
{
	const Result<Json> json = ReadJsonFile(path);
	if (!json)
		return json.GetError();
	const std::string file = PathToUtf8(path);
	const auto member = [&](const char* name) { return json->Find(name) ? *json->Find(name) : Json(); };
	const Json id = member("id"), size = member("size"), hash = member("hash"), version = member("version");
	if (member("kind") != Json("Asset") || member("format") != Json(s_LabelFormat))
		return json->ErrorHere("this .asset file is not valid: \"kind\" has to be \"Asset\" and \"format\" 1", file);
	Label label;
	const std::optional<AssetId> readId = id.IsString() ? AssetId::Parse(id.AsString()) : std::nullopt;
	if (!readId || !*readId)
		return json->ErrorHere("\"id\" has to be 16 hexadecimal digits", file);
	label.Id = *readId;
	// Only needed to find the file again: without them it still works.
	label.Size = size.IsInteger() && size.AsInteger() >= 0 ? static_cast<uintmax_t>(size.AsInteger()) : 0;
	label.Hash = hash.IsString() ? ParseId(hash.AsString()).value_or(0) : 0;
	if (const Json copied = member("copiedFrom"); copied.IsObject())
	{
		const Json *const from = copied.Find("asset"), *const provider = copied.Find("provider");
		const std::optional<AssetId> asset = from && from->IsString() ? AssetId::Parse(from->AsString()) : std::nullopt;
		if (!asset || !provider || !provider->IsString())
			return copied.ErrorHere("\"copiedFrom\" needs an \"asset\" and its \"provider\"", file);
		label.CopiedFrom = {*asset, provider->AsString()};
	}
	if (!settings)
		return label;
	label.Settings.emplace(*settings);
	if (const Json values = member("settings"); !values.IsNull())
	{
		const int written = version.IsInteger() && version.AsInteger() > 0 && version.AsInteger() < 1'000'000
								? static_cast<int>(version.AsInteger())
								: 1;
		if (const Result<void> good = FromVersionedJson(*settings, label.Settings->Data(), written, values, "settings");
			!good)
		{
			Error error = good.GetError();
			error.File = file;
			return error;
		}
	}
	return label;
}

Result<void> AssetDatabase::WriteLabel(const File& file)
{
	Json json = Json::MakeObject({{"format", s_LabelFormat}, {"kind", "Asset"}, {"id", file.Id.ToText()},
		{"size", static_cast<int64_t>(file.Size)}, {"hash", IdToText(file.Hash)}});
	if (file.CopiedFrom)
		json.Set("copiedFrom",
			Json::MakeObject({{"asset", file.CopiedFrom->Asset.ToText()}, {"provider", file.CopiedFrom->Provider}}));
	if (file.Settings)
	{
		json.Set("version", file.Settings->GetType().Version);
		json.Set("settings", ToJson(file.Settings->GetType(), file.Settings->Data()));
	}
	return WriteJsonFile(LabelOf(file.Path), json);
}

uint64_t AssetDatabase::StampCompanions(const File& file)
{
	uint64_t stamp = HashText("");
	for (const std::string& companion : file.Companions)
	{
		const std::filesystem::path path = file.Path.parent_path() / PathFromUtf8(companion);
		stamp = HashText(companion, stamp);
		const auto bytes = ReadFile(path);
		if (bytes)
			stamp = HashBytes(*bytes, stamp);
	}
	return stamp;
}

static uint64_t HashFile(const std::filesystem::path& path)
{
	const Result<std::vector<std::byte>> bytes = ReadFile(path);
	return bytes ? HashBytes(*bytes) : 0;
}

uint64_t AssetDatabase::StampOf(AssetId id) const
{
	const AssetEntry* entry = Find(id);
	const File* file = FindWhole(entry && entry->Whole ? entry->Whole : id);
	if (!file)
		return 0;
	const uint64_t hashes[] = {file->Hash, file->CompanionStamp};
	const uint64_t content = HashBytes(std::as_bytes(std::span(hashes)));
	return file->Settings ? HashText(WriteJson(ToJson(file->Settings->GetType(), file->Settings->Data())), content)
						  : content;
}

// ---------------------------------------------------------------------------------------------------------------------

std::vector<Error> AssetDatabase::Open(const std::filesystem::path& folder)
{
	Close();
	// FindInside answers with whole paths, which are compared with this one.
	std::error_code code;
	m_Folder = std::filesystem::weakly_canonical(folder, code);
	if (code)
		m_Folder = folder;
	m_IsOpening = true;
	std::vector<Error> problems = Refresh();
	m_IsOpening = false;
	return problems;
}

void AssetDatabase::Close()
{
	m_Revision++;
	m_Folder.clear();
	m_Loaded.clear();
	m_OpenFiles.clear(); // They may read from the pack.
	m_Pack.reset();
	m_Files.clear();
	m_Entries.clear();
	m_Parts.clear();
	m_Missing.clear();
	m_Replacements.clear();
	m_Replaced.clear();
	m_Made.clear();
	m_MadeFromReplaced.reset();
	m_StandIns.clear();
	for (Provided& provided : m_Providers)
	{
		provided.Assets.clear();
		provided.Order.clear();
	}
	ListBuiltIn();
}

static std::string PathAfter(const AssetDatabase::Moved& moved, const std::string& path)
{
	if (path == moved.From)
		return moved.To;
	const bool isInside = !moved.From.empty() && path.starts_with(moved.From + "/");
	return isInside ? moved.To + path.substr(moved.From.size()) : path;
}

std::vector<Error> AssetDatabase::Refresh(const Moved& moved)
{
	std::vector<Error> problems;
	m_Revision++;
	m_LeftOut.clear();
	if (m_Folder.empty())
		return problems;
	m_OpenFiles.clear();

	// What is there.
	std::map<std::string, File> files;
	std::map<std::string, std::filesystem::path> labels; // By the path of the file they belong to.
	std::set<std::string> unread;                        // What is there but no asset.
	std::error_code code;
	std::filesystem::recursive_directory_iterator at(
		m_Folder, std::filesystem::directory_options::skip_permission_denied, code);
	for (const std::filesystem::recursive_directory_iterator end; !code && at != end; at.increment(code))
	{
		std::error_code ignored;
		if (PathToUtf8(at->path().filename()).starts_with('.')) // .git and the like.
		{
			if (at->is_directory(ignored))
				at.disable_recursion_pending();
			continue;
		}
		if (at.depth() == 0 && at->path().filename() == s_PluginsFolder && at->is_directory(ignored))
		{
			at.disable_recursion_pending(); // What lies there belongs to the plugins.
			continue;
		}
		if (!at->is_regular_file(ignored))
			continue;
		const std::string relative = PathToUtf8(at->path().lexically_relative(m_Folder));
		if (relative.ends_with(s_LabelExtension))
			labels[relative.substr(0, relative.size() - std::string_view(s_LabelExtension).size())] = at->path();
		else if (const AssetImporter* importer = ImporterFor(at->path()))
		{
			File file;
			file.Importer = importer;
			file.Path = at->path();
			file.Relative = relative;
			file.Changed = at->last_write_time(ignored);
			file.IsYoung = file.Changed > std::filesystem::file_time_type::clock::now() - std::chrono::seconds(2);
			file.Size = at->file_size(ignored);
			files.emplace(relative, std::move(file));
		}
		else
			unread.insert(relative);
	}
	if (code)
		m_LeftOut.push_back({"cannot be searched: " + code.message(), PathToUtf8(m_Folder)});

	// The labels: first those that lie beside their file.
	std::set<std::string> unlabelled, broken, changed;
	std::map<std::string, Label> orphans;
	for (auto& [relative, file] : files)
	{
		const auto label = labels.find(relative);
		if (label == labels.end())
		{
			unlabelled.insert(relative);
			continue;
		}
		Result<Label> read = ReadLabel(label->second, file.Importer->Settings);
		if (!read)
		{
			// Whoever repairs it gets the old id back; a new one would break every reference for good.
			m_LeftOut.push_back(read.GetError());
			broken.insert(relative);
			continue;
		}
		file.Id = read->Id;
		file.Hash = read->Hash;
		file.Settings = std::move(read->Settings);
		file.CopiedFrom = std::move(read->CopiedFrom);
		const auto before = m_Files.find(relative);
		const bool isTouched =
			before != m_Files.end() &&
			(before->second.Changed != file.Changed || before->second.Size != file.Size || before->second.IsYoung);
		// A same-size edit while the project was closed must not resurrect a cached texture.
		const bool mayHavePictures = file.Importer->Settings == &TypeOf<TextureSettings>() ||
									 file.Importer->Settings == &TypeOf<ModelSettings>();
		if (isTouched || read->Size != file.Size || (before == m_Files.end() && mayHavePictures))
		{
			const uint64_t hash = HashFile(file.Path);
			if (hash != file.Hash || read->Size != file.Size)
				changed.insert(relative);
			file.Hash = hash;
		}
	}
	problems.insert(problems.end(), m_LeftOut.begin(), m_LeftOut.end());
	for (const auto& [relative, path] : labels)
		if (!files.contains(relative))
		{
			const AssetImporter* importer = ImporterFor(PathFromUtf8(relative));
			if (Result<Label> label = ReadLabel(path, importer ? importer->Settings : nullptr))
				orphans.emplace(relative, label.Take());
			else
				problems.push_back(label.GetError());
		}

	// Then the files without one: moved from where a label was left behind, or new.
	for (const std::string& relative : unlabelled)
	{
		File& file = files.at(relative);
		file.Hash = HashFile(file.Path);
		const auto from = std::ranges::find_if(orphans,
			[&](const auto& orphan)
			{
				return !unread.contains(orphan.first) && orphan.second.Size == file.Size &&
					   orphan.second.Hash == file.Hash && ImporterFor(PathFromUtf8(orphan.first)) == file.Importer;
			});
		if (from != orphans.end())
		{
			Log::Info("Assets", "{} was moved to {}", from->first, relative);
			file.Id = from->second.Id;
			file.Settings = std::move(from->second.Settings);
			file.CopiedFrom = std::move(from->second.CopiedFrom);
			std::filesystem::remove(labels.at(from->first), code);
			orphans.erase(from);
		}
		else
		{
			file.Id = AssetId::Make();
			if (file.Importer->Settings)
				file.Settings.emplace(*file.Importer->Settings);
		}
		changed.insert(relative);
	}

	// Somebody copied a file together with its label: only one can keep the id. That is the one that had it before or,
	// since copies get longer names ("Crate (2).glb"), the one with the shortest path.
	std::map<AssetId, std::string> owners;
	for (const auto& [relative, file] : files)
	{
		if (broken.contains(relative))
			continue;
		const auto [owner, isNew] = owners.emplace(file.Id, relative);
		if (isNew)
			continue;
		const auto hadIt = [&](const std::string& path)
		{
			const auto before = m_Files.find(path);
			return before != m_Files.end() && before->second.Id == file.Id;
		};
		const bool isOwner =
			hadIt(relative) != hadIt(owner->second) ? hadIt(relative) : relative.size() < owner->second.size();
		const std::string copy = isOwner ? owner->second : relative;
		if (isOwner)
			owner->second = relative;
		File& other = files.at(copy);
		other.Id = AssetId::Make();
		changed.insert(copy);
		Log::Info("Assets", "{} is a copy of {} and gets its own id", copy, owner->second);
	}
	for (const std::string& relative : changed)
		if (const Result<void> good = WriteLabel(files.at(relative)); !good)
			problems.push_back(good.GetError());

	// The list of assets.
	std::unordered_map<AssetId, AssetEntry> before;
	before.swap(m_Entries);
	std::unordered_map<AssetId, std::vector<AssetId>> partsBefore;
	partsBefore.swap(m_Parts);
	m_Missing.clear();
	ListBuiltIn();
	size_t seen = 0;
	for (auto& [relative, file] : files)
	{
		if (m_IsOpening && m_Follower)
			m_Follower(++seen, files.size());
		if (broken.contains(relative))
			continue;
		const auto old = before.find(file.Id);
		const auto oldFile = old == before.end() ? m_Files.end() : m_Files.find(old->second.Path);
		bool isSame = oldFile != m_Files.end() && oldFile->second.Hash == file.Hash &&
					  oldFile->second.Importer == file.Importer &&
					  (!file.Settings ||
						  AreEqual(file.Settings->GetType(), file.Settings->Data(), oldFile->second.Settings->Data()));
		if (isSame)
		{
			file.Companions = oldFile->second.Companions;
			file.CompanionStamp = StampCompanions(file);
			isSame = file.CompanionStamp == oldFile->second.CompanionStamp;
		}
		if (!isSame || old->second.Path != relative || !old->second.Problem.empty())
		{
			if (old != before.end() && old->second.Path != relative)
			{
				// Some of what was read from it goes on reading there, as a long sound does while it plays.
				std::vector<AssetId> all = partsBefore[file.Id];
				all.push_back(file.Id);
				for (const AssetId id : all)
					if (const auto loaded = m_Loaded.find(id); loaded != m_Loaded.end())
						loaded->second.Data.reset();
			}
			const bool isKnown = isSame && PathAfter(moved, old->second.Path) == relative;
			List(file, isKnown ? old->second.Version : static_cast<uint32_t>(m_Revision), problems);
			continue;
		}
		// Most files are as they were. A large project would take long to open them all again each time.
		m_Entries[file.Id] = std::move(old->second);
		if (const auto parts = partsBefore.find(file.Id); parts != partsBefore.end())
		{
			for (const AssetId part : parts->second)
				m_Entries[part] = std::move(before.at(part));
			m_Parts[file.Id] = std::move(parts->second);
		}
	}
	for (const std::string& relative : broken)
		files.erase(relative);
	for (const auto& [relative, label] : orphans)
	{
		const bool isThere = unread.contains(relative);
		m_Missing[label.Id] = isThere ? NoImporterFor(relative) : relative;
		problems.push_back(
			{isThere ? "cannot be read. The plugin for it may not be loaded"
					 : "is missing, but its .asset file still exists. References to it cannot be resolved",
				relative});
	}
	m_Files = std::move(files);
	for (Provided& provided : m_Providers)
		if (const Result<void> good = ListProvided(provided); !good)
			problems.push_back({provided.Name + " cannot be listed: " + good.GetError().Describe()});
	ApplyReplacements();
	return problems;
}

void AssetDatabase::ListBuiltIn()
{
	for (const AssetPart& part : m_BuiltIn->Parts())
	{
		const AssetId id = PartId(s_BuiltInFile, part.Kind, part.Name);
		m_Entries[id] = {.Id = id, .Kind = part.Kind, .Name = part.Name};
		m_Parts[s_BuiltInFile].push_back(id);
	}
}

Result<void> AssetDatabase::ListProvided(Provided& provided)
{
	for (const AssetId id : provided.Order)
		m_Entries.erase(id);
	provided.Order.clear();
	provided.Assets.clear();
	m_MadeFromReplaced.reset();
	Result<std::vector<ProvidedAsset>> all = provided.Source->List();
	if (!all)
		return all.GetError();
	const std::string name = provided.Source->Name();
	const auto add = [&](ProvidedAsset asset, std::string_view called, const std::string& path, AssetId whole)
	{
		const AssetId id = ProvidedId(provided.Owner, name, asset.Kind, asset.Key);
		AssetEntry entry{.Id = id,
			.Kind = asset.Kind,
			.Name = std::string(called),
			.Path = path,
			.Whole = whole,
			.Version = provided.Version,
			.Provider = provided.Name};
		if (!provided.Assets.emplace(id, std::move(asset)).second)
			return AssetId(); // It gave the same key twice.
		m_Entries[id] = std::move(entry);
		provided.Order.push_back(id);
		return id;
	};
	for (ProvidedAsset& asset : *all)
	{
		const std::string path = asset.Path;
		std::vector<ProvidedAsset> parts = std::exchange(asset.Parts, {});
		const AssetId whole =
			add(std::move(asset), std::string_view(path).substr(path.find_last_of('/') + 1), path, {});
		if (!whole)
			continue;
		for (ProvidedAsset& part : parts)
		{
			const std::string called = part.Path;
			add(std::move(part), called, path, whole);
		}
	}
	return {};
}

void AssetDatabase::List(File& file, uint32_t version, std::vector<Error>& problems)
{
	AssetEntry entry{.Id = file.Id,
		.Kind = file.Importer->Kind,
		.Name = PathToUtf8(file.Path.stem()),
		.Path = file.Relative,
		.Version = version};
	file.Companions.clear();
	if (file.Importer->ListCompanions)
		if (Result<std::vector<std::string>> companions = file.Importer->ListCompanions(file.Path))
			file.Companions = companions.Take();
	file.CompanionStamp = StampCompanions(file);
	Result<std::unique_ptr<AssetFile>> opened =
		file.Importer->Open({file.Path, file.Id, file.Settings ? file.Settings->Data() : nullptr});
	if (opened)
		for (const AssetPart& part : (*opened)->Parts())
		{
			const AssetId id = PartId(file.Id, part.Kind, part.Name);
			m_Entries[id] = {.Id = id,
				.Kind = part.Kind,
				.Name = part.Name,
				.Path = file.Relative,
				.Whole = file.Id,
				.Version = version};
			m_Parts[file.Id].push_back(id);
		}
	else
	{
		entry.Problem = opened.GetError().Describe();
		problems.push_back(opened.GetError());
	}
	m_Entries[file.Id] = std::move(entry);
}

// ---------------------------------------------------------------------------------------------------------------------

std::vector<std::string> AssetDatabase::FilesOf(AssetId id) const
{
	const File* const file = FindWhole(id);
	assert(file);
	std::vector<std::string> files = {file->Relative};
	const std::filesystem::path folder = PathFromUtf8(file->Relative).parent_path();
	for (const std::string& companion : file->Companions)
		files.push_back(PathToUtf8((folder / PathFromUtf8(companion)).lexically_normal()));
	return files;
}

Json AssetDatabase::NotesOf(AssetId id) const
{
	if (const AssetEntry& entry = m_Entries.at(id); !entry.Provider.empty())
		return Json::MakeObject({{"id", id.ToText()}, {"kind", entry.Kind}, {"name", entry.Name}, {"path", entry.Path},
			{"whole", entry.Whole.ToText()}, {"provider", entry.Provider}, {"replacedBy", entry.ReplacedBy.ToText()}});
	const File* const file = FindWhole(id);
	assert(file);
	Json notes = Json::MakeObject({{"path", file->Relative}, {"id", id.ToText()}});
	if (file->Settings)
	{
		notes.Set("version", file->Settings->GetType().Version);
		notes.Set("settings", ToJson(file->Settings->GetType(), file->Settings->Data()));
	}
	if (const auto parts = m_Parts.find(id); parts != m_Parts.end())
	{
		Json list = Json::MakeArray();
		for (const AssetId part : parts->second)
			list.Append(Json::MakeArray({Find(part)->Kind, Find(part)->Name}));
		notes.Set("parts", std::move(list));
	}
	return notes;
}

Result<void> AssetDatabase::AddStandIn(const Json& notes)
{
	const auto textOf = [&](const char* name)
	{
		const Json* const value = notes.Find(name);
		return value && value->IsString() ? value->AsString() : std::string();
	};
	const std::optional<AssetId> id = AssetId::Parse(textOf("id")), by = AssetId::Parse(textOf("replacedBy"));
	if (!id || !by || textOf("kind").empty() || textOf("provider").empty())
		return Error{"the pack's list contains an entry that is not an asset"};
	m_StandIns.push_back({{.Id = *id,
							  .Kind = textOf("kind"),
							  .Name = textOf("name"),
							  .Path = textOf("path"),
							  .Whole = AssetId::Parse(textOf("whole")).value_or(AssetId()),
							  .Version = static_cast<uint32_t>(m_Revision),
							  .Provider = textOf("provider")},
		*by});
	return {};
}

std::vector<Error> AssetDatabase::OpenPack(std::shared_ptr<const Pack> pack, const Json& notes)
{
	Close();
	m_Pack = std::move(pack);
	std::vector<Error> problems;
	const auto add = [&](const Json& one) -> Result<void>
	{
		if (one.Find("replacedBy"))
			return AddStandIn(one);
		const Json *const path = one.Find("path"), *const idText = one.Find("id");
		if (!path || !path->IsString() || !idText || !idText->IsString() || !AssetId::Parse(idText->AsString()))
			return Error{"the pack's list contains an entry that is not an asset"};
		File file;
		file.Id = *AssetId::Parse(idText->AsString());
		file.Relative = path->AsString();
		file.Path = PathFromUtf8(file.Relative);
		file.Importer = ImporterFor(file.Path);
		if (!file.Importer)
		{
			m_Missing[file.Id] = NoImporterFor(file.Relative);
			return Error{"cannot be read", file.Relative};
		}
		if (file.Importer->Settings)
		{
			const Json* const version = one.Find("version");
			const Json* const settings = one.Find("settings");
			file.Settings.emplace(*file.Importer->Settings);
			if (version && version->IsInteger() && settings)
				if (const Result<void> good = FromVersionedJson(*file.Importer->Settings, file.Settings->Data(),
						static_cast<int>(version->AsInteger()), *settings, "settings");
					!good)
					return Error{good.GetError().Message, file.Relative};
		}
		const auto version = static_cast<uint32_t>(m_Revision);
		m_Entries[file.Id] = {.Id = file.Id,
			.Kind = file.Importer->Kind,
			.Name = PathToUtf8(file.Path.stem()),
			.Path = file.Relative,
			.Version = version};
		if (const Json* const parts = one.Find("parts"); parts && parts->IsArray())
			for (const Json& part : parts->AsArray())
			{
				if (!part.IsArray() || part.AsArray().size() != 2 || !part.AsArray()[0].IsString() ||
					!part.AsArray()[1].IsString())
					return Error{"has invalid parts in the pack's list", file.Relative};
				const std::string &kind = part.AsArray()[0].AsString(), &name = part.AsArray()[1].AsString();
				const AssetId id = PartId(file.Id, kind, name);
				m_Entries[id] = {
					.Id = id, .Kind = kind, .Name = name, .Path = file.Relative, .Whole = file.Id, .Version = version};
				m_Parts[file.Id].push_back(id);
			}
		m_Files.emplace(file.Relative, std::move(file));
		return {};
	};
	if (notes.IsArray())
		for (const Json& one : notes.AsArray())
			if (const Result<void> good = add(one); !good)
				problems.push_back(good.GetError());
	for (Provided& provided : m_Providers)
		if (const Result<void> good = ListProvided(provided); !good)
			problems.push_back({provided.Name + " cannot be listed: " + good.GetError().Describe()});
	ApplyReplacements();
	return problems;
}

Result<std::filesystem::path> AssetDatabase::PathOf(const std::string& path) const
{
	const std::filesystem::path wanted = PathFromUtf8(path);
	return m_Pack ? Result<std::filesystem::path>(wanted) : FindInside(m_Folder, wanted);
}

// ---------------------------------------------------------------------------------------------------------------------

const AssetEntry* AssetDatabase::Find(AssetId id) const
{
	const auto found = m_Entries.find(id);
	return found == m_Entries.end() ? nullptr : &found->second;
}

const AssetEntry* AssetDatabase::FindFile(std::string_view path) const
{
	const auto found = m_Files.find(std::string(path));
	return found == m_Files.end() ? nullptr : Find(found->second.Id);
}

bool AssetDatabase::MayExport(AssetId id) const
{
	const AssetEntry* const entry = Find(id);
	if (!entry)
		return true;
	if (entry->Provider.empty())
		return !OriginOf(entry->Whole ? entry->Whole : id);
	const auto from = std::ranges::find(m_Providers, entry->Provider, &Provided::Name);
	return from == m_Providers.end() || from->Source->MayExport();
}

std::optional<AssetDatabase::Origin> AssetDatabase::OriginOf(AssetId id) const
{
	const File* const file = FindWhole(id);
	return file ? file->CopiedFrom : std::nullopt;
}

Result<void> AssetDatabase::NoteOrigin(AssetId id, const std::vector<AssetId>& copied)
{
	assert(FileToChange(id));
	for (const AssetId one : copied)
		if (std::optional<Origin> origin = OriginOfContent(one))
		{
			File& file = m_Files.at(Find(id)->Path);
			file.CopiedFrom = std::move(origin);
			return WriteLabel(file);
		}
	return {};
}

std::optional<AssetDatabase::Origin> AssetDatabase::OriginOfContent(AssetId id) const
{
	std::vector<AssetId> all = {id}; // And what it is made from, which something may replace in turn.
	std::unordered_set<AssetId> seen;
	for (size_t i = 0; i < all.size(); i++)
	{
		const AssetEntry* const asset = Find(all[i]);
		if (!asset || !seen.insert(all[i]).second)
			continue;
		const AssetEntry& shown = asset->ReplacedBy ? *Find(asset->ReplacedBy) : *asset;
		if (!shown.Provider.empty() && !MayExport(shown.Id))
			return Origin{shown.Id, shown.Provider};
		if (std::optional<Origin> origin = OriginOf(shown.Whole ? shown.Whole : shown.Id))
			return origin;
		if (shown.Kind != asset->Kind) // A mesh made of the parts of a model.
		{
			const auto parts = PartsOfModelsInPlaceOfMeshes({{all[i], shown.Id}});
			all.insert(all.end(), parts.at(shown.Id).begin(), parts.at(shown.Id).end());
		}
		if (const Provided* const from = ProviderOf(shown.Id))
		{
			const std::vector<AssetId>& madeFrom = from->Assets.at(shown.Id).MadeFrom;
			all.insert(all.end(), madeFrom.begin(), madeFrom.end());
		}
	}
	return {};
}

std::vector<const AssetEntry*> AssetDatabase::All() const
{
	std::vector<const AssetEntry*> all;
	const auto addParts = [&](AssetId file)
	{
		if (const auto parts = m_Parts.find(file); parts != m_Parts.end())
			for (const AssetId part : parts->second)
				all.push_back(Find(part));
	};
	for (const auto& [relative, file] : m_Files)
	{
		all.push_back(Find(file.Id));
		addParts(file.Id);
	}
	for (const Provided& provided : m_Providers)
		for (const AssetId id : provided.Order)
			all.push_back(Find(id));
	for (const StandIn& one : m_StandIns)
		if (const AssetEntry* const entry = Find(one.Original.Id); entry && !ProviderOf(one.Original.Id))
			all.push_back(entry);
	addParts(s_BuiltInFile);
	return all;
}

Result<const AssetEntry*> AssetDatabase::Expect(AssetId id, std::string_view kind) const
{
	const AssetEntry* entry = Find(id);
	if (entry && (entry->Kind == kind || kind == AnyAssetKind))
		return entry;
	if (entry)
		return Error{std::format("{} ('{}'{}) is an asset of type {}, but type {} is needed here", id.ToText(),
			entry->Name, entry->Path.empty() ? "" : " in " + entry->Path, entry->Kind, kind)};
	if (const auto missing = m_Missing.find(id); missing != m_Missing.end())
		return Error{std::format("the file of the {} {} is missing: {}", kind, id.ToText(), missing->second)};
	return Error{std::format("there is no asset {} (type {} is needed here)", id.ToText(), kind)};
}

Result<void> AssetDatabase::ExpectAllIn(
	const Type& type, const void* value, const std::string& name, const void* before) const
{
	std::unordered_set<AssetId> known;
	if (before)
		static_cast<void>(CheckAssets(
			type, before,
			[&](AssetId id, const std::string&) -> Result<void>
			{
				known.insert(id);
				return {};
			},
			name));
	return CheckAssets(
		type, value,
		[&](AssetId id, const std::string& kind) -> Result<void>
		{
			const Result<const AssetEntry*> found = Expect(id, kind);
			return found || known.contains(id) ? Result<void>() : found.GetError();
		},
		name);
}

Result<std::shared_ptr<const void>> AssetDatabase::Load(AssetId id, std::string_view kind)
{
	const Result<const AssetEntry*> expected = Expect(id, kind);
	if (!expected)
		return expected.GetError();
	const AssetEntry& entry = **expected;
	Loaded& loaded = m_Loaded[id];
	if (std::shared_ptr<const void> data = loaded.Data.lock(); data && loaded.Version == entry.Version)
		return data;

	// A provider may read others for it that it does not list as what it is made from, and one of them may lead back
	// here.
	if (std::ranges::find(m_InWork, id) != m_InWork.end())
		return Error{std::format("'{}' would contain itself", entry.Name)};
	m_InWork.push_back(id);
	struct Done
	{
		std::vector<AssetId>& InWork;
		~Done() { InWork.pop_back(); }
	} const done{m_InWork};

	if (entry.ReplacedBy)
	{
		const AssetEntry& by = *Find(entry.ReplacedBy);
		Result<std::shared_ptr<const void>> data = [&]() -> Result<std::shared_ptr<const void>>
		{
			if (by.Kind == entry.Kind)
				return Load(by.Id, by.Kind);
			const Result<std::shared_ptr<const Model>> model = AssetView::Load<Model>(by.Id);
			if (!model)
				return model.GetError();
			Result<std::shared_ptr<const Mesh>> mesh = ToOneMesh(*this, **model);
			if (!mesh)
				return mesh.GetError();
			return std::shared_ptr<const void>(mesh.Take());
		}();
		// What the engine brings along is shown in place of all that cannot be read, so that is always there.
		const bool isBuiltIn = entry.Provider.empty() && entry.Path.empty();
		if (data && isBuiltIn && entry.Kind == Mesh::s_AssetKind &&
			static_cast<const Mesh*>(data->get())->Indices.empty())
			data = Error{"it has no triangles"};
		if (!data && isBuiltIn)
		{
			if (loaded.Version != entry.Version) // Once.
				Log::Error("Assets", "What replaces '{}' cannot be used, so it stays as it is: {}", entry.Name,
					data.GetError().Describe());
			data = LoadOriginal(id, kind);
		}
		if (data)
			loaded = {*data, entry.Version};
		return data;
	}
	Result<std::shared_ptr<const void>> data = LoadOriginal(id, kind);
	if (data)
		m_Loaded[id] = {*data, entry.Version};
	return data;
}

Result<std::shared_ptr<const void>> AssetDatabase::LoadOriginal(AssetId id, std::string_view kind)
{
	const Result<const AssetEntry*> expected = Expect(id, kind);
	if (!expected)
		return expected.GetError();
	const AssetEntry& entry = **expected;
	if (!entry.Provider.empty())
	{
		const Provided* const from = ProviderOf(id);
		if (!from)
			return Error{std::format("'{}' comes from {}, which does not have it here", entry.Name, entry.Provider)};
		return from->Source->Read(from->Assets.at(id), *this);
	}
	const AssetPart part{entry.Kind, entry.Name};
	AssetFile* opened = m_BuiltIn.get();
	if (!entry.Path.empty())
	{
		std::unique_ptr<AssetFile>& kept = m_OpenFiles[entry.Whole ? entry.Whole : id];
		if (!kept)
		{
			const File& file = m_Files.at(entry.Path);
			Result<std::unique_ptr<AssetFile>> fresh = file.Importer->Open(
				{file.Path, file.Id, file.Settings ? file.Settings->Data() : nullptr, m_Pack.get()});
			if (!fresh)
				return fresh.GetError();
			kept = fresh.Take();
		}
		opened = kept.get();
	}
	return opened->Read(entry.Whole || entry.Path.empty() ? &part : nullptr);
}

std::shared_ptr<const void> AssetDatabase::Held(AssetId id) const
{
	const AssetEntry* entry = Find(id);
	const auto loaded = m_Loaded.find(id);
	return entry && loaded != m_Loaded.end() && loaded->second.Version == entry->Version ? loaded->second.Data.lock()
																						 : nullptr;
}

bool AssetDatabase::WasRead(AssetId id) const
{
	const AssetEntry* entry = Find(id);
	const auto loaded = m_Loaded.find(id);
	return entry && loaded != m_Loaded.end() && loaded->second.Version == entry->Version;
}

uintmax_t AssetDatabase::SizeOf(AssetId id) const
{
	if (const AssetEntry* const entry = Find(id); entry && entry->ReplacedBy)
		return SizeOf(entry->ReplacedBy);
	if (const Provided* const from = ProviderOf(id))
		return from->Assets.at(id).Size;
	const File* file = FindWhole(id);
	if (!file)
		return 0;
	uintmax_t size = file->Size;
	for (const std::string& companion : file->Companions)
	{
		std::error_code code;
		const uintmax_t more = std::filesystem::file_size(file->Path.parent_path() / PathFromUtf8(companion), code);
		size += code ? 0 : more;
	}
	return size;
}

std::unique_ptr<AssetFile> AssetDatabase::FileForThread(AssetId id) const
{
	const File* file = FindWhole(id);
	if (!file || m_Pack || !file->Importer->Owner.empty() || IsReplacedIn(id)) // It would know nothing of that.
		return nullptr;
	return std::make_unique<LateFile>(*file->Importer, AssetSource{file->Path, file->Id}, file->Settings);
}

bool AssetDatabase::IsReplacedIn(AssetId id) const
{
	const auto isReplaced = [&](AssetId one) { return m_Replaced.contains(one); };
	const auto parts = m_Parts.find(id);
	return isReplaced(id) || (parts != m_Parts.end() && std::ranges::any_of(parts->second, isReplaced));
}

Result<void> AssetDatabase::ExpectNotReplaced(AssetId id) const
{
	const AssetEntry *const entry = Find(id), *const by = entry ? Find(entry->ReplacedBy) : nullptr;
	if (!by)
		return {};
	return Error{std::format("'{}' is replaced by '{}' and cannot be changed. Change that one, or remove the "
							 "replacement",
		entry->Name, by->Path.empty() ? by->Name : by->Path)};
}

bool AssetDatabase::CanChange(AssetId id) const
{
	return EditableTypeOf(id) && ExpectNotReplaced(id);
}

const AssetDatabase::Provided* AssetDatabase::ProviderOf(AssetId id) const
{
	const auto found =
		std::ranges::find_if(m_Providers, [&](const Provided& provided) { return provided.Assets.contains(id); });
	return found == m_Providers.end() ? nullptr : &*found;
}

const AssetDatabase::File* AssetDatabase::FindWhole(AssetId id) const
{
	const AssetEntry* entry = Find(id);
	const auto found = entry && !entry->Whole && entry->Provider.empty() ? m_Files.find(entry->Path) : m_Files.end();
	return found == m_Files.end() ? nullptr : &found->second;
}

const Type* AssetDatabase::EditableTypeOf(AssetId id) const
{
	const File* file = FindWhole(id);
	return !file ? nullptr : file->Importer->Content ? file->Importer->Content : file->Importer->Settings;
}

Result<AnyValue> AssetDatabase::ReadValues(AssetId id) const
{
	assert(EditableTypeOf(id));
	const File& file = *FindWhole(id);
	if (!file.Importer->Content)
		return AnyValue(file.Settings->GetType(), file.Settings->Data());
	AnyValue content(*file.Importer->Content);
	if (const Result<void> good = file.Importer->ReadContent(file.Path, content.Data()); !good)
		return good.GetError();
	return content;
}

Result<void> AssetDatabase::WriteValues(AssetId id, const AnyValue& values)
{
	assert(EditableTypeOf(id) == &values.GetType());
	File& file = m_Files.at(Find(id)->Path);
	if (file.Importer->Content)
	{
		if (const Result<void> good = file.Importer->WriteContent(file.Path, values.Data()); !good)
			return good;
		NoteContent(file);
	}
	else
	{
		std::optional<AnyValue> before = std::exchange(file.Settings, AnyValue(values.GetType(), values.Data()));
		if (const Result<void> good = WriteLabel(file); !good)
		{
			file.Settings = std::move(before);
			return good;
		}
	}
	Renew(id);
	return {};
}

void AssetDatabase::NoteContent(File& file)
{
	NoteContent(file, HashFile(file.Path));
}

void AssetDatabase::NoteContent(File& file, uint64_t hash)
{
	std::error_code code;
	file.Changed = std::filesystem::last_write_time(file.Path, code);
	file.IsYoung = true;
	file.Size = std::filesystem::file_size(file.Path, code);
	file.Hash = hash;
	// Only needed to find the file again should somebody move it. So failing is no reason to say that nothing was set.
	if (const Result<void> good = WriteLabel(file); !good)
		Log::Warning("Assets", "{}", good.GetError().Describe());
}

void AssetDatabase::Renew(AssetId id)
{
	m_Revision++;
	m_OpenFiles.erase(id);
	AssetEntry& entry = m_Entries.at(id);
	entry.Version = static_cast<uint32_t>(m_Revision);
	entry.Problem.clear();
	if (const auto parts = m_Parts.find(id); parts != m_Parts.end())
		for (const AssetId part : parts->second)
			m_Entries.at(part).Version = entry.Version;
	ApplyReplacements();
}

void AssetDatabase::SetReplacements(std::vector<AssetReplacement> replacements)
{
	if (replacements == m_Replacements)
		return;
	m_Replacements = std::move(replacements);
	ApplyReplacements();
}

namespace
{

// Where one arrives who goes from each to what replaces it, for as long as that is replaced as well. Without those that
// lead back to themselves.
std::unordered_map<AssetId, AssetId> EndsOf(const std::unordered_map<AssetId, AssetId>& all)
{
	std::unordered_map<AssetId, AssetId> ends;
	for (const auto& [asset, by] : all)
	{
		AssetId end = by;
		size_t steps = 0;
		for (auto next = all.find(end); next != all.end() && steps <= all.size(); next = all.find(end), steps++)
			end = next->second;
		if (steps <= all.size() && end != asset)
			ends.emplace(asset, end);
	}
	return ends;
}

} // namespace

AssetDatabase::InEffect AssetDatabase::FindReplacements(const std::vector<AssetReplacement>& replacements) const
{
	InEffect found;
	std::unordered_map<AssetId, AssetId> all;
	if (replacements.empty() && m_StandIns.empty())
		return found;
	std::unordered_map<AssetId, std::vector<const AssetEntry*>> partsOf; // Of the models among them.
	const auto isModel = [](const AssetEntry* entry) { return entry && entry->Kind == Model::s_AssetKind; };
	for (const AssetReplacement& one : replacements)
	{
		const AssetEntry *const asset = Find(one.Asset), *const by = Find(one.By);
		if (!asset || !by || WhyNotReplace(*asset, *by))
			continue;
		all[one.Asset] = one.By;
		if (isModel(asset) && isModel(by))
		{
			partsOf[one.Asset];
			partsOf[one.By];
		}
	}
	if (!partsOf.empty())
		for (const AssetEntry* const entry : All())
			if (const auto whole = partsOf.find(entry->Whole); whole != partsOf.end())
				whole->second.push_back(entry);
	for (const AssetReplacement& one : replacements)
	{
		if (!all.contains(one.Asset) || !isModel(Find(one.Asset)))
			continue;
		const std::vector<const AssetEntry*>&from = partsOf.at(one.Asset), &to = partsOf.at(one.By);
		// What somebody has replaced by itself stays that way.
		const auto pair = [&](const AssetEntry& part, AssetId by) { all.try_emplace(part.Id, by); };
		bool isNamed = false;
		for (const AssetEntry* const part : from)
			for (const AssetEntry* const other : to)
				if (part->Kind == other->Kind && part->Name == other->Name && part->Kind == Mesh::s_AssetKind)
				{
					pair(*part, other->Id);
					isNamed = true;
				}
		const auto first = [](const std::vector<const AssetEntry*>& parts, std::string_view kind)
		{
			const auto found = std::ranges::find_if(parts, [&](const AssetEntry* part) { return part->Kind == kind; });
			return found == parts.end() ? nullptr : *found;
		};
		if (const AssetEntry* const mesh = first(from, Mesh::s_AssetKind); mesh && !isNamed)
			pair(*mesh, one.By);
		if (const AssetEntry *const old = first(from, Skeleton::s_AssetKind), *const other =
																				  first(to, Skeleton::s_AssetKind);
			old && other)
			pair(*old, other->Id);
	}
	for (const StandIn& one : m_StandIns)
		if (const AssetEntry* const by = Find(one.By); by && !WhyNotReplace(one.Original, *by))
			all.try_emplace(one.Original.Id, one.By);
	// What would be made from itself stays as it is. Others then lead elsewhere, so that is looked for once more.
	while (true)
	{
		found.By = EndsOf(all);
		const std::vector<AssetId> circular = FindMadeFromThemselves(found.By);
		if (circular.empty())
			return found;
		for (const AssetId asset : circular)
		{
			all.erase(asset);
			found.Circular.push_back(asset);
		}
	}
}

std::vector<AssetId> AssetDatabase::FindCircular(const std::vector<AssetReplacement>& replacements) const
{
	return FindReplacements(replacements).Circular;
}

// Those whose replacement contains them or was made from them, directly or by way of others.
std::vector<AssetId> AssetDatabase::FindMadeFromThemselves(const std::unordered_map<AssetId, AssetId>& ends) const
{
	const std::unordered_map<AssetId, std::vector<AssetId>> meshes = PartsOfModelsInPlaceOfMeshes(ends);
	const auto isMadeFromItself = [&](AssetId asset)
	{
		std::vector<AssetId> open = {ends.at(asset)};
		std::unordered_set<AssetId> seen;
		while (!open.empty())
		{
			const AssetId whole = open.back();
			open.pop_back();
			if (!seen.insert(whole).second)
				continue;
			std::vector<AssetId> within;
			if (const auto parts = meshes.find(whole); parts != meshes.end())
				within = parts->second;
			if (const Provided* const from = ProviderOf(whole))
				within.insert(
					within.end(), from->Assets.at(whole).MadeFrom.begin(), from->Assets.at(whole).MadeFrom.end());
			for (const AssetId part : within)
			{
				if (part == asset)
					return true;
				const auto next = ends.find(part);
				open.push_back(next == ends.end() ? part : next->second);
			}
		}
		return false;
	};
	std::vector<AssetId> found;
	for (const auto& [asset, _] : ends)
		if (isMadeFromItself(asset))
			found.push_back(asset);
	return found;
}

// By the models: what such a mesh is made from.
std::unordered_map<AssetId, std::vector<AssetId>> AssetDatabase::PartsOfModelsInPlaceOfMeshes(
	const std::unordered_map<AssetId, AssetId>& replaced) const
{
	std::unordered_map<AssetId, std::vector<AssetId>> partsOf;
	for (const auto& [asset, by] : replaced)
		if (m_Entries.at(asset).Kind != m_Entries.at(by).Kind)
			partsOf[by];
	if (!partsOf.empty())
		for (const AssetEntry* const entry : All())
			if (entry->Kind == Mesh::s_AssetKind || entry->Kind == Skeleton::s_AssetKind)
				if (const auto whole = partsOf.find(entry->Whole); whole != partsOf.end())
					whole->second.push_back(entry->Id);
	return partsOf;
}

// What is made from any of these, also by way of others that are made from something. Of the others the versions are
// not looked at: two that name each other would go on for ever.
std::vector<AssetDatabase::MadeFromReplaced::One> AssetDatabase::FindMadeFrom(
	const std::unordered_map<AssetId, AssetId>& replaced) const
{
	std::vector<MadeFromReplaced::One> found;
	std::vector<AssetId> all, reached;
	std::unordered_set<AssetId> met;
	for (const Provided& provided : m_Providers)
		for (const auto& [id, asset] : provided.Assets)
		{
			if (asset.MadeFrom.empty() || replaced.contains(id))
				continue;
			all = {id};
			met = {id};
			reached.clear();
			for (size_t i = 0; i < all.size(); i++)
				if (replaced.contains(all[i]))
					reached.push_back(all[i]);
				else if (const Provided* const its = ProviderOf(all[i]))
					for (const AssetId from : its->Assets.at(all[i]).MadeFrom)
						if (met.insert(from).second)
							all.push_back(from);
			if (!reached.empty() || m_Made.contains(id)) // That was made from another one before.
				found.push_back({id, reached});
		}
	return found;
}

void AssetDatabase::ApplyReplacements()
{
	for (const StandIn& one : m_StandIns)
	{
		const AssetId id = one.Original.Id;
		if (ProviderOf(id))
			continue;
		if (const AssetEntry* const by = Find(one.By); by && !WhyNotReplace(one.Original, *by))
			m_Entries.try_emplace(id, one.Original);
		else
			m_Entries.erase(id); // Without what replaces it, it is missing like any other.
	}
	const std::unordered_map<AssetId, AssetId> wanted = FindReplacements(m_Replacements).By;
	if (wanted.empty() && m_Replaced.empty() && m_Made.empty())
		return;
	const auto next = [&] { return static_cast<uint32_t>(++m_Revision); };
	std::erase_if(m_Replaced,
		[&](const auto& old)
		{
			if (wanted.contains(old.first))
				return false;
			if (const auto entry = m_Entries.find(old.first); entry != m_Entries.end())
			{
				entry->second.ReplacedBy = {};
				entry->second.Version = next();
			}
			return true;
		});
	// Whatever was listed anew since then has forgotten the version that it got here.
	for (const auto& [id, made] : m_Made)
		if (const auto entry = m_Entries.find(id); entry != m_Entries.end())
			entry->second.Version = std::max(entry->second.Version, made.Version);
	for (const auto& [asset, by] : wanted)
		if (const Replaced& known = m_Replaced[asset]; known.By == by)
			m_Entries.at(asset).Version = known.Version;

	const std::unordered_map<AssetId, std::vector<AssetId>> partsOf = PartsOfModelsInPlaceOfMeshes(wanted);
	const auto replace = [&](AssetId asset, AssetId by)
	{
		uint32_t seen = m_Entries.at(by).Version;
		if (m_Entries.at(asset).Kind != m_Entries.at(by).Kind) // Made from a model, it changes with each part of that.
			for (const AssetId part : partsOf.at(by))
				seen = std::max(seen, m_Entries.at(part).Version); // Each new version is higher than all before.
		Replaced& replaced = m_Replaced[asset];
		const bool isNew = replaced.By != by || replaced.Seen != seen;
		if (isNew)
			replaced = {by, seen, next()};
		AssetEntry& entry = m_Entries.at(asset);
		entry.ReplacedBy = by;
		entry.Version = replaced.Version;
		return isNew;
	};
	// With each step of a drag that changes a replacement this is called again, and nothing of this is another then.
	if (!m_MadeFromReplaced || m_MadeFromReplaced->By != wanted)
		m_MadeFromReplaced = {wanted, FindMadeFrom(wanted)};
	const auto makeAnew = [&](AssetId id, const std::vector<AssetId>& from)
	{
		uint64_t seen = 0;
		for (const AssetId one : from)
			seen = HashText(std::format("{} {}", one.Value, m_Replaced.at(one).Version), seen);
		const auto known = m_Made.find(id);
		if (known == m_Made.end() ? seen == 0 : known->second.Seen == seen)
			return false;
		const Made& made = m_Made[id] = {seen, next()};
		m_Entries.at(id).Version = made.Version;
		return true;
	};
	// Each of these may follow another one of them. None follows itself, so this comes to an end.
	for (bool isSettled = false; !isSettled;)
	{
		isSettled = true;
		for (const auto& [asset, by] : wanted)
			if (replace(asset, by))
				isSettled = false;
		for (const auto& [id, from] : m_MadeFromReplaced->All)
			if (makeAnew(id, from))
				isSettled = false;
	}
}

bool AssetDatabase::FollowChanges(std::string_view kind, size_t most)
{
	if (m_Pack)
		return false;
	bool hasChanged = false;
	std::string& last = m_Followed.try_emplace(std::string(kind)).first->second;
	auto at = m_Files.upper_bound(last);
	for (size_t left = m_Files.size(); left > 0 && most > 0; left--, ++at)
	{
		if (at == m_Files.end())
			at = m_Files.begin();
		File& file = at->second;
		if (file.Importer->Kind != kind)
			continue;
		most--;
		last = at->first;
		hasChanged |= Follow(file, true);
	}
	return hasChanged;
}

bool AssetDatabase::Follow(File& file, bool mayWait, bool mayTrustTime)
{
	std::error_code code;
	const auto changed = std::filesystem::last_write_time(file.Path, code);
	const uintmax_t size = code ? 0 : std::filesystem::file_size(file.Path, code);
	if (code) // It is gone, or is just being replaced. Refresh finds out.
		return false;
	if (changed == file.Changed && size == file.Size && (!file.IsYoung || mayTrustTime))
		return false;
	// A file is mostly emptied first and then written. Only when it has come to rest it is what was meant.
	const auto age = std::filesystem::file_time_type::clock::now() - changed;
	if (mayWait && age > std::chrono::seconds(0) && age < std::chrono::milliseconds(100))
		return false;
	const bool isOther = HashFile(file.Path) != file.Hash;
	if (isOther)
	{
		NoteContent(file);
		Renew(file.Id);
	}
	file.Changed = changed;
	file.Size = size;
	file.IsYoung = age > std::chrono::seconds(0) && age < std::chrono::seconds(2);
	return isOther;
}

std::optional<std::filesystem::path> AssetDatabase::FileToChange(AssetId id) const
{
	const File* file = m_Pack ? nullptr : FindWhole(id);
	return file ? std::optional(file->Path) : std::nullopt;
}

uint64_t AssetDatabase::HashOf(AssetId id) const
{
	const File* const file = FindWhole(id);
	return file ? file->Hash : 0;
}

bool AssetDatabase::FollowFile(AssetId id, bool mayTrustTime)
{
	return FileToChange(id) && Follow(m_Files.at(Find(id)->Path), false, mayTrustTime);
}

Result<void> AssetDatabase::Rewrite(AssetId id, std::span<const std::byte> bytes)
{
	assert(FileToChange(id));
	File& file = m_Files.at(Find(id)->Path);
	if (const Result<void> good = WriteFile(file.Path, bytes); !good)
		return good;
	NoteContent(file, HashBytes(bytes));
	m_OpenFiles.erase(id);
	m_Loaded.erase(id); // Whoever has not got it yet reads it anew.
	return {};
}

Result<std::filesystem::path> AssetDatabase::PlaceOf(const std::string& path) const
{
	if (m_Folder.empty())
		return Error{"assets need a project, but no project is open"};
	Result<std::filesystem::path> whole = FindInside(m_Folder, PathFromUtf8(path));
	if (whole)
	{
		const std::filesystem::path relative = whole->lexically_relative(m_Folder);
		for (const std::filesystem::path& part : relative)
			if (PathToUtf8(part).starts_with('.'))
				return Error{
					"assets cannot be there: files and folders whose names start with a dot are ignored", path};
		if (*relative.begin() == s_PluginsFolder)
			return Error{std::format("assets cannot be there: {} is for plugins", s_PluginsFolder), path};
	}
	return whole;
}

Result<std::filesystem::path> AssetDatabase::FindNewPlace(
	const std::string& path, const std::filesystem::path& moved) const
{
	Result<std::filesystem::path> whole = PlaceOf(path);
	std::error_code code;
	if (whole && std::filesystem::exists(*whole, code) &&
		(moved.empty() || !std::filesystem::equivalent(*whole, moved, code)))
		return Error{"already exists", path};
	return whole;
}

Result<AssetId> AssetDatabase::Create(const std::string& path, const AnyValue& content)
{
	return Create(path,
		[&](const std::filesystem::path& whole)
		{
			const AssetImporter* importer = ImporterFor(whole);
			assert(importer && importer->Content == &content.GetType());
			return importer->WriteContent(whole, content.Data());
		});
}

Result<AssetId> AssetDatabase::Create(const std::string& path, std::span<const std::byte> bytes)
{
	return Create(path, [&](const std::filesystem::path& whole) { return WriteFile(whole, bytes); });
}

Result<AssetId> AssetDatabase::Create(
	const std::string& path, const std::function<Result<void>(const std::filesystem::path& whole)>& write)
{
	const Result<std::filesystem::path> whole = FindNewPlace(path);
	if (!whole)
		return whole.GetError();
	if (const Result<void> good = write(*whole); !good)
		return good.GetError();
	Refresh();
	const AssetEntry* entry = FindFile(PathToUtf8(whole->lexically_relative(m_Folder)));
	if (!entry)
		return Error{"was written, but its .asset file is damaged", path};
	return entry->Id;
}

Result<void> AssetDatabase::Move(AssetId id, const std::string& path)
{
	const File* file = FindWhole(id);
	assert(file);
	const std::filesystem::path from = file->Path;
	const Result<std::filesystem::path> whole = FindNewPlace(path, from);
	if (!whole)
		return whole.GetError();
	if (ImporterFor(*whole) != file->Importer || whole->extension() != from.extension())
		return Error{std::format("'{}' has to keep the ending {}", path, PathToUtf8(from.extension()))};
	if (whole->parent_path() != from.parent_path() && !file->Companions.empty())
		return Error{std::format("{} needs {}, so it cannot be moved to another folder alone. Move the whole folder "
								 "outside of the editor and refresh the assets: they keep their ids",
			file->Relative, file->Companions.front())};

	std::error_code code;
	std::filesystem::create_directories(whole->parent_path(), code);
	if (const std::error_code problem = RenameFile(from, *whole))
		return Error{std::format("cannot be moved to {}: {}", path, problem.message()), file->Relative};
	// Should this fail, Refresh still finds it by its content.
	static_cast<void>(RenameFile(LabelOf(from), LabelOf(*whole)));
	Refresh(
		{.From = PathToUtf8(from.lexically_relative(m_Folder)), .To = PathToUtf8(whole->lexically_relative(m_Folder))});
	return {};
}

} // namespace Engine
