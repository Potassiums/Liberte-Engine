#pragma once
// All assets of a project: which there are, and the ones that were read.
//
// Beside each file that is an asset lies a small one with its id, "Crate.glb.asset", which belongs to it like a label:
// both are renamed, moved and shared together. Should a file have been moved without it, it is found again by its
// content.
#include "Engine/Assets/Asset.h"
#include "Engine/Assets/Pack.h"
#include "Engine/Assets/Replacement.h"
#include "Engine/Reflect/Value.h"

#include <functional>
#include <list>
#include <map>
#include <optional>
#include <span>
#include <unordered_map>

namespace Engine
{

class AssetDatabase final : public AssetView
{
public:
	AssetDatabase(); // With what the engine reads and brings itself.
	AssetDatabase(const AssetDatabase&) = delete;
	AssetDatabase& operator=(const AssetDatabase&) = delete;

	void AddImporter(AssetImporter importer);
	// Its assets are listed with the next Refresh or RenewProviders.
	void AddProvider(std::shared_ptr<AssetProvider> provider, std::string owner);
	bool HasProvider(std::string_view owner, std::string_view name) const; // Each may add only one of a name.
	// Takes out the importers and providers of a plugin, and lets go of everything that needs its code.
	void RemoveOwner(std::string_view owner);
	// What the providers of a plugin gave out may be something else now, because its settings changed.
	Result<void> RenewProviders(std::string_view owner);
	const std::list<AssetImporter>& Importers() const { return m_Importers; }
	const AssetImporter* ImporterFor(const std::filesystem::path& path) const; // Null: no asset.

	// Looks through the folder and labels what has no id yet. Returns what is wrong with single files, which are assets
	// nevertheless.
	std::vector<Error> Open(const std::filesystem::path& folder);
	// Told while Open looks at files, of which a large project has many: how many it has seen, and how many there are.
	void FollowOpening(std::function<void(size_t done, size_t all)> follower) { m_Follower = std::move(follower); }
	struct Moved // A file or a folder, by its paths in the folder of the project.
	{
		std::string From, To;
	};
	// The same again: finds what was added, changed, moved and deleted. `moved` is what the caller has just moved: it
	// keeps its version. What others have moved gets a new one, because until now somebody may have looked for it in
	// vain.
	std::vector<Error> Refresh(const Moved& moved = {});
	// Files that are no assets though they should be, as of the last time: their labels are damaged, or not all of the
	// folder could be looked through.
	const std::vector<Error>& LeftOut() const { return m_LeftOut; }
	// Takes over what other programs saved into files of one kind, which has to be one that has a Content. Quick enough
	// to be called all the time: each time it looks at no more than `most` files and goes on with the others the next
	// time. True: something changed.
	bool FollowChanges(std::string_view kind, size_t most);
	void Close();
	const std::filesystem::path& Folder() const { return m_Folder; } // Empty: none is open, or a packed one.

	// --- a packed project, as an exported game has it. It never changes, and nothing of it is looked for on the disk
	// --- What a pack has to say about a file besides its bytes: its label, and what is in it, so that no file has to
	// be opened to find that out. Of what a provider has and something replaces: enough for the replacement to be used
	// where the provider or its files are missing.
	Json NotesOf(AssetId file) const;
	// The file and those that it does not work without, from the project's folder.
	std::vector<std::string> FilesOf(AssetId file) const;
	// `notes`: a list of what NotesOf gave. Returns what is wrong with single files.
	std::vector<Error> OpenPack(std::shared_ptr<const Pack> pack, const Json& notes);
	// What the open project's files are read from. Null: the disk.
	const FileSource* Files() const { return m_Pack.get(); }
	// The path that a script or a setting names, for whatever takes one together with Files().
	Result<std::filesystem::path> PathOf(const std::string& path) const;
	// Another number whenever anything may have changed.
	uint64_t Revision() const override { return m_Revision; }

	const AssetEntry* Find(AssetId id) const override;
	const AssetEntry* FindFile(std::string_view path) const; // From the project's folder.
	// What a provider has may belong to somebody else, and so do copies of it. All other assets are the project's or
	// the engine's own.
	bool MayExport(AssetId id) const;
	// What a file of the project was copied from, if that may not be given away.
	struct Origin
	{
		AssetId Asset;
		std::string Provider; // "example.other/Library", since that may not be there later.
	};
	std::optional<Origin> OriginOf(AssetId file) const;
	// `copied`: all whose content is in the file now, which is that of what replaces them. The first of these that may
	// not be given away is noted; if there is none, nothing is.
	Result<void> NoteOrigin(AssetId file, const std::vector<AssetId>& copied);

	// From now on these take the place of others, and all that did before no longer do. What does not fit, or is not
	// there, has no effect until it is: an original stays itself without what replaces it. A model that replaces
	// another one replaces what belongs to that as well: its skeleton, and each mesh by the one of the same name. If no
	// name fits, the first mesh is replaced by all meshes of the other model.
	void SetReplacements(std::vector<AssetReplacement> replacements);
	const std::vector<AssetReplacement>& Replacements() const { return m_Replacements; }
	// The assets that these could not replace, since the other one contains them or was made from them, directly or by
	// way of others.
	std::vector<AssetId> FindCircular(const std::vector<AssetReplacement>& replacements) const;
	// For whoever changes what it has read of an asset and writes that into its file: of one that is replaced it would
	// be the content of the other one.
	Result<void> ExpectNotReplaced(AssetId id) const;
	// Whether anything takes the place of this file or of a part of it.
	bool IsReplacedIn(AssetId file) const;
	// By path, each file followed by its parts; then what providers have, and what the engine brings.
	std::vector<const AssetEntry*> All() const override;
	// Whether it is there and of this kind; the message says what is wrong otherwise.
	Result<const AssetEntry*> Expect(AssetId id, std::string_view kind) const;
	// The same of every asset that is named anywhere in a value. `name`: of that, for the message. `before`: the value
	// as it was, if there is one. What that names already may be missing.
	Result<void> ExpectAllIn(
		const Type& type, const void* value, const std::string& name, const void* before = nullptr) const;

	using AssetView::Load;
	Result<std::shared_ptr<const void>> Load(AssetId id, std::string_view kind) override;
	// The same as if nothing replaced it. It is read each time.
	Result<std::shared_ptr<const void>> LoadOriginal(AssetId id, std::string_view kind);
	void CloseFiles() override { m_OpenFiles.clear(); }

	// --- for whoever may not wait until a file is read ---
	// Of the kind that its entry names, if somebody holds it as it is now. Null: it would have to be read.
	std::shared_ptr<const void> Held(AssetId id) const;
	// Whether somebody has loaded it as it is now, also if nobody holds it any more.
	bool WasRead(AssetId id) const;
	// A whole file and all that it does not work without, in bytes. Of what a provider has: what that says.
	uintmax_t SizeOf(AssetId file) const;
	// The source, its companions and import settings. A part gets the stamp of its whole file.
	uint64_t StampOf(AssetId asset) const;
	// A whole file for one other thread, which opens it when it first asks it for something and needs nothing of this
	// any more, whatever becomes of the asset meanwhile. Null: only this can read it, as all that a plugin reads.
	std::unique_ptr<AssetFile> FileForThread(AssetId file) const;

	// What can be set of a file: what is in it, for the kinds that are made in the editor, or else how it is imported.
	// Null: nothing, as of all that is only a part of a file.
	const Type* EditableTypeOf(AssetId file) const;
	bool CanChange(AssetId file) const; // There is something to set, and nothing replaces it.
	Result<AnyValue> ReadValues(AssetId file) const;
	Result<void> WriteValues(AssetId file, const AnyValue& values); // To the disk at once.

	// --- for files that are too large to be written with every change, and that somebody has in another way meanwhile
	// Where it lies, if it is a file of the project and not only a part of one.
	std::optional<std::filesystem::path> FileToChange(AssetId file) const;
	// Of what was in it when somebody last looked. The version of an asset says nothing of its file while it is
	// replaced.
	uint64_t HashOf(AssetId file) const;
	// Takes over what another program has saved into it. True: it is another one now. In the first seconds after a
	// change the whole file is read, because its time might not tell of another change. `mayTrustTime`: not even then,
	// for whoever asks often and makes sure before it writes over the file.
	bool FollowFile(AssetId file, bool mayTrustTime = false);
	// What all who need it have already, so its version stays the same.
	Result<void> Rewrite(AssetId file, std::span<const std::byte> bytes);

	// The small file beside one that is an asset, or would be one.
	static std::filesystem::path LabelOf(std::filesystem::path path);
	// Where a file with this path from the project's folder lies, if it may lie there and would be found.
	Result<std::filesystem::path> PlaceOf(const std::string& path) const;
	// A new file of a kind that is made in the editor. `path` begins at the project's folder.
	Result<AssetId> Create(const std::string& path, const AnyValue& content);
	Result<AssetId> Create(const std::string& path, std::span<const std::byte> bytes); // Of any kind.
	// It keeps its id, so nothing that uses it has to be changed.
	Result<void> Move(AssetId file, const std::string& path);

private:
	struct File
	{
		AssetId Id;
		const AssetImporter* Importer = nullptr;
		std::filesystem::path Path;
		std::string Relative;
		std::filesystem::file_time_type Changed;
		bool IsYoung = false; // It may change once more without its time changing, because clocks go in steps.
		uintmax_t Size = 0;
		uint64_t Hash = 0;
		std::optional<AnyValue> Settings;
		std::optional<Origin> CopiedFrom;
		std::vector<std::string> Companions; // By their paths from the file's folder.
		uint64_t CompanionStamp = 0;         // Another one when they changed.
	};
	struct Label;

	static Result<Label> ReadLabel(const std::filesystem::path& path, const Type* settings);
	static Result<void> WriteLabel(const File& file);
	static uint64_t StampCompanions(const File& file);
	// Nothing may be there yet, but the file that is moved: "crate.png" can become "Crate.png".
	Result<std::filesystem::path> FindNewPlace(const std::string& path, const std::filesystem::path& moved = {}) const;
	const File* FindWhole(AssetId file) const;
	void List(File& file, uint32_t version, std::vector<Error>& problems);
	void ListBuiltIn();
	Result<AssetId> Create(
		const std::string& path, const std::function<Result<void>(const std::filesystem::path& whole)>& write);
	void NoteContent(File& file); // What it is like now, also in its label.
	void NoteContent(File& file, uint64_t hash);
	// See FollowFile. `mayWait`: it can be asked again later.
	bool Follow(File& file, bool mayWait, bool mayTrustTime = false);
	void Renew(AssetId file); // It and its parts have to be read again.
	struct InEffect
	{
		std::unordered_map<AssetId, AssetId> By; // By original. Of a chain only its end counts, and of a ring nothing.
		std::vector<AssetId> Circular;
	};
	InEffect FindReplacements(const std::vector<AssetReplacement>& replacements) const;
	std::vector<AssetId> FindMadeFromThemselves(const std::unordered_map<AssetId, AssetId>& ends) const;
	std::unordered_map<AssetId, std::vector<AssetId>> PartsOfModelsInPlaceOfMeshes(
		const std::unordered_map<AssetId, AssetId>& replaced) const;
	void ApplyReplacements(); // To be called when entries were made anew or have got another version.

	std::list<AssetImporter> m_Importers; // Files point at them.
	std::filesystem::path m_Folder;
	std::shared_ptr<const Pack> m_Pack;
	uint64_t m_Revision = 1;
	std::map<std::string, std::string, std::less<>>
		m_Followed;                      // The last file of each kind that FollowChanges looked at.
	std::map<std::string, File> m_Files; // By their path in the project.
	std::vector<Error> m_LeftOut;
	std::unordered_map<AssetId, AssetEntry> m_Entries;
	std::unordered_map<AssetId, std::vector<AssetId>> m_Parts;
	std::unordered_map<AssetId, std::string> m_Missing; // Labels without an asset, and what became of their file.
	std::vector<AssetReplacement> m_Replacements;       // As they are wanted.
	struct Replaced
	{
		AssetId By;
		uint32_t Seen = 0;    // The version of that one.
		uint32_t Version = 0; // Of the original since then.
	};
	std::unordered_map<AssetId, Replaced> m_Replaced; // By original, as they are in effect.
	struct Made
	{
		uint64_t Seen = 0; // Says which versions of the others it was made from. 0: of the originals.
		uint32_t Version = 0;
	};
	std::unordered_map<AssetId, Made> m_Made; // Of those with ProvidedAsset::MadeFrom, once an original was replaced.
	struct MadeFromReplaced
	{
		struct One
		{
			AssetId Id;
			std::vector<AssetId> From;
		};
		std::unordered_map<AssetId, AssetId> By; // As in InEffect. If that is another one, so is the list.
		std::vector<One> All;
	};
	std::optional<MadeFromReplaced> m_MadeFromReplaced; // None: a provider has listed something anew since then.
	std::vector<MadeFromReplaced::One> FindMadeFrom(const std::unordered_map<AssetId, AssetId>& replaced) const;
	struct Loaded
	{
		std::weak_ptr<const void> Data;
		uint32_t Version = 0;
	};
	std::unordered_map<AssetId, Loaded> m_Loaded;
	std::unordered_map<AssetId, std::unique_ptr<AssetFile>> m_OpenFiles;
	std::unique_ptr<AssetFile> m_BuiltIn;

	struct Provided
	{
		std::string Owner;
		std::shared_ptr<AssetProvider> Source;
		std::string Name; // "example.other/Library"
		std::unordered_map<AssetId, ProvidedAsset> Assets;
		std::vector<AssetId> Order;
		uint32_t Version = 1; // Of all of them: another one when they were listed again.
	};
	Result<void> ListProvided(Provided& provided);
	const Provided* ProviderOf(AssetId id) const;            // Null: it comes from none, or that does not have it here.
	std::optional<Origin> OriginOfContent(AssetId id) const; // Of what whoever loads it gets.
	Result<void> AddStandIn(const Json& notes);
	struct StandIn
	{
		AssetEntry Original;
		AssetId By;
	};
	std::vector<StandIn> m_StandIns; // Of a pack: provided assets that are replaced there, wherever they are missing.
	std::vector<AssetId> m_InWork;   // What Load is making from others right now.
	std::vector<Provided> m_Providers;
	std::function<void(size_t done, size_t all)> m_Follower;
	bool m_IsOpening = false;
};

} // namespace Engine
