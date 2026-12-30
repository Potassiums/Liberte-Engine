#pragma once
// What the small pictures of assets are made of. The window never waits for it: other threads read the files, and what
// is asked for is there at once or comes later. The renderer of those pictures sees no other assets than these.
//
// Textures lie here as small as the pictures are, and meshes without the corners that are too close to each other to be
// told apart there: whole ones, of all that a folder shows, would fill the memory.
#include "Engine/Assets/AssetDatabase.h"
#include "Engine/Core/Image.h"

#include <chrono>
#include <future>

namespace Engine::Editor::Ui
{

class AssetShelf final : public AssetView
{
public:
	static constexpr uint32_t PictureSide = 256; // Pixels.

	static constexpr size_t MostCorners = 60000; // Of a mesh.
	static constexpr size_t MostBlocks = 64;     // Of a terrain's ground. A larger one is only there as a picture.

	// A file is not read for a picture if it is larger than that, together with those that it needs. `room` is for what
	// was used before, in bytes.
	explicit AssetShelf(AssetDatabase& assets, uintmax_t largestFile = 128 << 20, size_t room = 64 << 20)
		: m_Assets(assets),
		  m_LargestFile(largestFile),
		  m_Room(room)
	{
	}

	// --- for each picture of the window, in this order ---
	void Take(); // What the other threads have read since.
	// Whether all is known of it that will be: what it is, or that it cannot be read. If not it is asked for.
	bool Has(AssetId id, bool forPreview = false);
	void Read(); // Has the other threads go on with what was asked for since Take.
	// Lets go of what was not used for the longest time, if it has become too much. What was asked for since Take
	// stays.
	void Tidy();
	void Drop(AssetId id); // It was read for a single picture, and that is there now.

	// Its file was not read because of its size. That changes once somebody else has read it (AssetDatabase::WasRead).
	bool IsTooLarge(AssetId id) const;
	// How a texture, a font or a ground looks by itself. Null: it is none of these, or cannot be read.
	std::shared_ptr<const Image> PictureOf(AssetId id) const;
	// The ground of a terrain changes without its asset changing. Which one its picture was made of. Gone: one that was
	// read for that alone.
	std::weak_ptr<const void> GroundOf(AssetId id) const;

	// --- as the renderer sees it ---
	const AssetEntry* Find(AssetId id) const override;
	std::vector<const AssetEntry*> All() const override;
	uint64_t Revision() const override { return m_Assets.Revision() + m_LetGo; }
	using AssetView::Load;
	Result<std::shared_ptr<const void>> Load(AssetId id, std::string_view kind) override;
	void CloseFiles() override { m_Assets.CloseFiles(); }

private:
	struct Thing
	{
		AssetId Id;
		uint32_t Version = 0;
		Result<std::shared_ptr<const void>> Data = std::shared_ptr<const void>();
		std::shared_ptr<const Image> Picture = nullptr;
		bool IsTooLarge = false;
		size_t Bytes = 0; // About, and on the graphics card as well.
		std::weak_ptr<const void> Ground = {};
		uint64_t LastUse = 0;
	};
	struct Wish
	{
		AssetId Id;
		AssetPart Part;
		bool IsWhole = false;    // Not a part of the file, but the file itself.
		bool ForPreview = false; // The user asked to see it even if its file is large.
		uint32_t Version = 0;
		std::shared_ptr<const void> Data = nullptr; // If somebody holds it already.
	};
	struct Source // A file, or an asset that lies in none.
	{
		AssetId Whole;
		uint32_t Version = 0; // Of the opened file, and where that was.
		std::string Path = {};
		std::unique_ptr<AssetFile> File = nullptr;
		std::vector<Wish> Wishes = {};
		std::vector<Wish> InWork = {}; // Another thread looks at these until it is done.
		std::future<std::vector<Thing>> Reading = {};
	};

	static bool NeedsWork(const Wish& wish);
	static Thing Bring(const Wish& wish, AssetFile* file);
	static Thing TryToBring(const Wish& wish, AssetFile* file);
	const Thing* Get(AssetId id) const; // Null: it is not here, or not as it is now.
	void Put(Thing thing);
	void Open(Source& source);
	void ReadHere(std::vector<Wish>& wishes);

	AssetDatabase& m_Assets;
	uintmax_t m_LargestFile;
	size_t m_Room;
	std::unordered_map<AssetId, Thing> m_Things;
	std::vector<Source> m_Sources; // In the order in which they were asked for.
	size_t m_Bytes = 0;
	uint64_t m_Round = 0;
	uint64_t m_LetGo = 0; // How often.
	uint64_t m_SeenAssets = 0;
	std::chrono::steady_clock::time_point m_RestUntil;
};

} // namespace Engine::Editor::Ui
