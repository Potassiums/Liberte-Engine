#include "Editor/Window/AssetShelf.h"

#include "Editor/Window/SmallPicture.h"
#include "Editor/Window/ThinMesh.h"
#include "Engine/Assets/Material.h"
#include "Engine/Assets/Mesh.h"
#include "Engine/Core/Log.h"
#include "Engine/ShaderGraph/ShaderGraph.h"
#include "Engine/Terrain/Terrain.h"

#include <algorithm>
#include <cassert>
#include <format>
#include <optional>
#include <span>
#include <utility>

namespace Engine::Editor::Ui
{

namespace
{

constexpr size_t s_MostAtOnce = 3; // Files that are read side by side.
constexpr size_t s_MostInOne = 64; // Assets of one file, until others have their turn.
// Or until then. The end of the program waits for it, and for the asset that was begun last.
constexpr auto s_Turn = std::chrono::milliseconds(15);

bool HasPicture(const std::string& kind)
{
	return kind == Texture::s_AssetKind || kind == Font::s_AssetKind || kind == Ground::s_AssetKind;
}

bool IsBuiltIn(const AssetEntry& entry)
{
	return entry.Path.empty() && entry.Provider.empty();
}

// Whether it is read before anybody notices: what the engine makes, and a few lines of text.
bool IsQuick(const AssetEntry& entry)
{
	return IsBuiltIn(entry) || (!entry.Whole && entry.Provider.empty() &&
								   (entry.Kind == Material::s_AssetKind || entry.Kind == ShaderGraph::s_AssetKind));
}

} // namespace

// --- what lies here ---

const AssetShelf::Thing* AssetShelf::Get(AssetId id) const
{
	const auto found = m_Things.find(id);
	const AssetEntry* entry = m_Assets.Find(id);
	return found != m_Things.end() && entry && found->second.Version == entry->Version ? &found->second : nullptr;
}

void AssetShelf::Put(Thing thing)
{
	thing.LastUse = m_Round;
	Thing& here = m_Things[thing.Id];
	m_Bytes = m_Bytes - here.Bytes + thing.Bytes;
	here = std::move(thing);
	// Whoever draws asks the book, which goes by the version, and that stays the same while a ground is changed.
	if (const AssetEntry* entry = m_Assets.Find(here.Id); entry && entry->Kind == Ground::s_AssetKind)
		Kept<GroundBook>().Put(here.Id, here.Data ? std::static_pointer_cast<const Ground>(*here.Data) : nullptr);
}

bool AssetShelf::IsTooLarge(AssetId id) const
{
	const Thing* thing = Get(id);
	return thing && thing->IsTooLarge;
}

std::shared_ptr<const Image> AssetShelf::PictureOf(AssetId id) const
{
	const Thing* thing = Get(id);
	return thing ? thing->Picture : nullptr;
}

std::weak_ptr<const void> AssetShelf::GroundOf(AssetId id) const
{
	const Thing* thing = Get(id);
	return thing ? thing->Ground : std::weak_ptr<const void>();
}

const AssetEntry* AssetShelf::Find(AssetId id) const
{
	const AssetEntry* entry = m_Assets.Find(id);
	return entry && (IsBuiltIn(*entry) || Get(id)) ? entry : nullptr;
}

std::vector<const AssetEntry*> AssetShelf::All() const
{
	std::vector<const AssetEntry*> all = m_Assets.All();
	std::erase_if(all, [this](const AssetEntry* entry) { return !Find(entry->Id); });
	return all;
}

Result<std::shared_ptr<const void>> AssetShelf::Load(AssetId id, std::string_view kind)
{
	const Result<const AssetEntry*> entry = m_Assets.Expect(id, kind);
	if (!entry)
		return entry.GetError();
	if (IsBuiltIn(**entry))
		return m_Assets.Load(id, kind);
	const Thing* thing = Get(id);
	return thing ? thing->Data : Error{std::format("'{}' has not been loaded yet", (*entry)->Name)};
}

void AssetShelf::Tidy()
{
	if (m_Bytes <= m_Room)
		return;
	std::vector<std::pair<uint64_t, AssetId>> old;
	for (const auto& [id, thing] : m_Things)
		if (thing.Bytes > 0 && thing.LastUse != m_Round)
			old.emplace_back(thing.LastUse, id);
	std::ranges::sort(old, {}, &std::pair<uint64_t, AssetId>::first);
	m_LetGo += old.empty() ? 0 : 1;
	for (auto oldest = old.begin(); oldest != old.end() && m_Bytes > m_Room; ++oldest)
	{
		const auto thing = m_Things.find(oldest->second);
		m_Bytes -= thing->second.Bytes;
		m_Things.erase(thing);
	}
	Kept<GroundBook>().DropWhatIsGone();
}

void AssetShelf::Drop(AssetId id)
{
	const auto thing = m_Things.find(id);
	if (thing == m_Things.end())
		return;
	m_Bytes -= thing->second.Bytes;
	m_Things.erase(thing);
	m_LetGo++;
}

// --- how it gets here ---

void AssetShelf::Take()
{
	m_Round++;
	if (m_SeenAssets != m_Assets.Revision()) // What a plugin gave out keeps it from being taken out of the program.
		std::erase_if(m_Things,
			[this](const auto& thing)
			{
				const bool isOld = !Get(thing.first);
				m_Bytes -= isOld ? thing.second.Bytes : 0;
				return isOld;
			});
	m_SeenAssets = m_Assets.Revision();
	const auto isNow = [this](AssetId id, uint32_t version)
	{
		const AssetEntry* entry = m_Assets.Find(id);
		return entry && entry->Version == version;
	};
	for (Source& source : m_Sources)
	{
		// What only has to be made small does not have to be read a second time.
		std::erase_if(source.Wishes, [&](const Wish& wish) { return !wish.Data || !isNow(wish.Id, wish.Version); });
		if (!source.Reading.valid() || source.Reading.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
			continue;
		// Of a file that was moved meanwhile nothing counts: at its old place there is nothing now, or another one.
		const AssetEntry* whole = m_Assets.Find(source.Whole);
		const bool wasMoved = source.File && !(whole && whole->Path == source.Path);
		std::vector<Thing> things = source.Reading.get();
		for (Thing& thing : things)
			if (!wasMoved && isNow(thing.Id, thing.Version))
				Put(std::move(thing));
		for (Wish& wish : std::span(source.InWork).subspan(things.size())) // Its turn was over before.
			if (wish.Data && isNow(wish.Id, wish.Version))
				source.Wishes.push_back(std::move(wish));
		source.InWork.clear();
		if (wasMoved)
			source.File.reset();
	}
	Kept<GroundBook>().DropWhatIsGone();
}

bool AssetShelf::Has(AssetId id, bool forPreview)
{
	const AssetEntry* entry = m_Assets.Find(id);
	if (!entry)
		return true;
	const std::shared_ptr<const void> held =
		entry->Kind == Ground::s_AssetKind ? m_Assets.Kept<GroundBook>().Held(id) : nullptr;
	if (const auto found = m_Things.find(id); found != m_Things.end() && found->second.Version == entry->Version &&
											  !(found->second.IsTooLarge && (forPreview || m_Assets.WasRead(id))) &&
											  (!held || found->second.Ground.lock() == held))
	{
		found->second.LastUse = m_Round;
		return true;
	}
	Wish wish{.Id = id,
		.Part = {entry->Kind, entry->Name},
		.IsWhole = !entry->Whole,
		.ForPreview = forPreview,
		.Version = entry->Version};
	if (IsQuick(*entry))
	{
		const Result<std::shared_ptr<const void>> data = m_Assets.Load(id, entry->Kind);
		if (!data)
		{
			Put({.Id = id, .Version = entry->Version, .Data = data});
			return true;
		}
		wish.Data = *data;
	}
	else
		wish.Data = held ? held : m_Assets.Held(id);
	if (wish.Data && !NeedsWork(wish))
	{
		Put(Bring(wish, nullptr));
		return true;
	}
	const AssetId whole = entry->Whole ? entry->Whole : id;
	auto source = std::ranges::find(m_Sources, whole, &Source::Whole);
	if (source == m_Sources.end())
		source = m_Sources.insert(source, Source{.Whole = whole});
	const auto isIn = [&wish](const std::vector<Wish>& wishes)
	{
		return std::ranges::any_of(
			wishes, [&](const Wish& one) { return one.Id == wish.Id && one.Version == wish.Version; });
	};
	if (source->Wishes.size() < s_MostInOne && !isIn(source->Wishes) && !isIn(source->InWork))
		source->Wishes.push_back(std::move(wish)); // Otherwise it is asked for again, if need be.
	return false;
}

// Whether the window would notice what Bring does with it.
bool AssetShelf::NeedsWork(const Wish& wish)
{
	return HasPicture(wish.Part.Kind) || (wish.Part.Kind == Mesh::s_AssetKind &&
											 static_cast<const Mesh*>(wish.Data.get())->Positions.size() > MostCorners);
}

AssetShelf::Thing AssetShelf::Bring(const Wish& wish, AssetFile* file)
{
	Thing thing{.Id = wish.Id, .Version = wish.Version};
	thing.Data = wish.Data ? wish.Data : file->Read(wish.IsWhole ? nullptr : &wish.Part);
	if (!thing.Data)
		return thing;
	if (wish.Part.Kind == Texture::s_AssetKind)
	{
		const auto small = Shrunk(std::static_pointer_cast<const Texture>(*thing.Data), PictureSide);
		thing.Picture = std::make_shared<const Image>(PictureOfTexture(*small, PictureSide));
		thing.Bytes = 2 * small->Picture.Pixels.size() + thing.Picture->Pixels.size();
		thing.Data = std::shared_ptr<const void>(small);
	}
	else if (wish.Part.Kind == Font::s_AssetKind)
	{
		thing.Picture =
			std::make_shared<const Image>(PictureOfFont(*static_cast<const Font*>(thing.Data->get()), PictureSide));
		thing.Bytes = thing.Picture->Pixels.size();
		thing.Data = std::shared_ptr<const void>(); // Nobody writes with it here.
	}
	else if (wish.Part.Kind == Ground::s_AssetKind)
	{
		thing.Ground = *thing.Data;
		const auto& ground = *static_cast<const Ground*>(thing.Data->get());
		thing.Picture = std::make_shared<const Image>(PictureOfGround(ground, PictureSide));
		thing.Bytes = thing.Picture->Pixels.size();
		if (ground.HeightBlocks().size() <= MostBlocks) // Twice, because it lies on the graphics card as well.
			thing.Bytes += 2 * ground.BytesBeside(Ground());
		else
			thing.Data = std::shared_ptr<const void>();
	}
	else if (wish.Part.Kind == Mesh::s_AssetKind)
	{
		const auto thin = Thinned(std::static_pointer_cast<const Mesh>(*thing.Data), MostCorners);
		thing.Bytes = thin->Positions.size() * 128 + thin->Indices.size() * 8;
		thing.Data = std::shared_ptr<const void>(thin);
	}
	return thing;
}

// Whatever happens it becomes an answer: nobody would catch it in another thread.
AssetShelf::Thing AssetShelf::TryToBring(const Wish& wish, AssetFile* file)
{
	try
	{
		return Bring(wish, file);
	}
	catch (const std::exception& problem) // There is not enough memory for it, say.
	{
		return {.Id = wish.Id,
			.Version = wish.Version,
			.Data = Error{std::format("it could not be read for its thumbnail: {}", problem.what())}};
	}
}

void AssetShelf::Read()
{
	auto busy = static_cast<size_t>(
		std::ranges::count_if(m_Sources, [](const Source& source) { return source.Reading.valid(); }));
	for (Source& source : m_Sources)
	{
		if (source.Wishes.empty() || source.Reading.valid())
			continue;
		if (busy == s_MostAtOnce)
			break;
		Open(source);
		if (source.Wishes.empty())
			continue;
		source.InWork = std::exchange(source.Wishes, {});
		source.Reading = std::async(std::launch::async,
			[wishes = std::span<const Wish>(source.InWork), file = source.File.get()]
			{
				const Log::Silence silence; // Whoever loads it to use it says what is wrong with it.
				const auto end = std::chrono::steady_clock::now() + s_Turn;
				std::vector<Thing> things;
				for (const Wish& wish : wishes)
				{
					things.push_back(TryToBring(wish, file));
					if (std::chrono::steady_clock::now() > end)
						break;
				}
				return things;
			});
		busy++;
	}
	std::erase_if(m_Sources, [](const Source& source) { return source.Wishes.empty() && !source.Reading.valid(); });
}

// After it another thread can make all that is still wished for of it. The rest is there, or is asked for again.
void AssetShelf::Open(Source& source)
{
	const auto isUnread = [](const Wish& wish) { return !wish.Data; };
	const auto unread = std::ranges::find_if(source.Wishes, isUnread);
	const AssetEntry* whole = m_Assets.Find(source.Whole);
	assert(whole);
	if (unread == source.Wishes.end() || (source.File && source.Version == whole->Version &&
											 source.Path == whole->Path && !m_Assets.IsReplacedIn(source.Whole)))
		return;
	source.Version = whole->Version;
	source.Path = whole->Path;
	source.File.reset();
	if (m_Assets.SizeOf(source.Whole) > m_LargestFile)
	{
		std::erase_if(source.Wishes,
			[this](const Wish& wish)
			{
				if (wish.Data || wish.ForPreview || m_Assets.WasRead(wish.Id))
					return false;
				Put({.Id = wish.Id,
					.Version = wish.Version,
					.Data = Error{"its file is too large for a thumbnail"},
					.IsTooLarge = true});
				return true;
			});
		if (std::ranges::none_of(source.Wishes, isUnread))
			return;
	}
	source.File = m_Assets.FileForThread(source.Whole);
	if (source.File)
		return;
	ReadHere(source.Wishes);
	std::erase_if(source.Wishes, isUnread);
}

// Only this thread may ask a plugin, and the window waits for it. It may take long to open a file, so as many of its
// parts are read as take no longer than the first one with that. Then the window goes on alone for four times as long.
void AssetShelf::ReadHere(std::vector<Wish>& wishes)
{
	using Clock = std::chrono::steady_clock;
	const Clock::time_point begin = Clock::now();
	if (begin < m_RestUntil)
		return;
	const Log::Silence silence;
	std::optional<Clock::time_point> end;
	for (Wish& wish : wishes)
	{
		if (wish.Data)
			continue;
		if (end && Clock::now() >= *end)
			break;
		const Result<std::shared_ptr<const void>> data = m_Assets.Load(wish.Id, wish.Part.Kind);
		if (!data)
			Put({.Id = wish.Id, .Version = wish.Version, .Data = data});
		else if (wish.Data = *data; !NeedsWork(wish))
			Put(Bring(std::exchange(wish, Wish{}), nullptr));
		if (!end)
			end = Clock::now() + (Clock::now() - begin);
	}
	m_Assets.CloseFiles();
	m_RestUntil = Clock::now() + 4 * (Clock::now() - begin);
}

} // namespace Engine::Editor::Ui
