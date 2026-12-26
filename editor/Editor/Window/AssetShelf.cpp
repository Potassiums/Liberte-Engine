#include "Editor/Window/AssetShelf.h"

#include "Editor/Window/SmallPicture.h"
#include "Engine/Assets/Material.h"
#include "Engine/Assets/Mesh.h"
#include "Engine/Core/Log.h"
#include "Engine/ShaderGraph/ShaderGraph.h"

#include <algorithm>
#include <format>
#include <span>

namespace Engine::Editor::Ui
{

namespace
{

constexpr size_t s_MostAtOnce = 3; // Files that are read side by side.
constexpr size_t s_MostInOne = 4;  // Assets, until others have their turn. The end of the program waits for them too.
constexpr size_t s_MostBytes = 64 << 20;

bool HasPicture(const std::string& kind)
{
	return kind == Texture::s_AssetKind || kind == Font::s_AssetKind;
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
	return thing ? thing->Data : Error{std::format("'{}' has not been read yet", (*entry)->Name)};
}

void AssetShelf::Tidy()
{
	while (m_Bytes > s_MostBytes)
	{
		const auto oldest =
			std::ranges::min_element(m_Things, {}, [](const auto& thing) { return thing.second.LastUse; });
		m_Bytes -= oldest->second.Bytes;
		m_Things.erase(oldest);
		m_LetGo++;
	}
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
	for (Source& source : m_Sources)
	{
		source.Wishes.clear();
		if (!source.Reading.valid() || source.Reading.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
			continue;
		for (Thing& thing : source.Reading.get())
			Put(std::move(thing));
		source.InWork.clear();
	}
}

bool AssetShelf::Has(AssetId id)
{
	const AssetEntry* entry = m_Assets.Find(id);
	if (!entry)
		return true;
	if (const auto found = m_Things.find(id); found != m_Things.end() && found->second.Version == entry->Version &&
											  !(found->second.IsTooLarge && m_Assets.Held(id)))
	{
		found->second.LastUse = m_Round;
		return true;
	}
	Wish wish{.Id = id, .Part = {entry->Kind, entry->Name}, .IsWhole = !entry->Whole, .Version = entry->Version};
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
		wish.Data = m_Assets.Held(id);
	if (wish.Data && !HasPicture(entry->Kind))
	{
		Put(Bring(wish, nullptr));
		return true;
	}
	const AssetId whole = entry->Whole ? entry->Whole : id;
	auto source = std::ranges::find(m_Sources, whole, &Source::Whole);
	if (source == m_Sources.end())
		source = m_Sources.insert(source, Source{.Whole = whole});
	if (std::ranges::find(source->Wishes, id, &Wish::Id) == source->Wishes.end())
		source->Wishes.push_back(std::move(wish));
	return false;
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
	else if (wish.Part.Kind == Mesh::s_AssetKind)
	{
		const Mesh& mesh = *static_cast<const Mesh*>(thing.Data->get());
		thing.Bytes = mesh.Positions.size() * 128 + mesh.Indices.size() * 8;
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
			.Data = Error{std::format("it could not be read for a picture: {}", problem.what())}};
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
		if (std::ranges::any_of(source.Wishes, [](const Wish& wish) { return !wish.Data; }) && !Open(source))
			continue;
		source.InWork = std::move(source.Wishes);
		source.InWork.resize(std::min(source.InWork.size(), s_MostInOne));
		source.Wishes.clear();
		source.Reading = std::async(std::launch::async,
			[wishes = std::span<const Wish>(source.InWork), file = source.File.get()]
			{
				const Log::Silence silence; // Whoever loads it to use it says what is wrong with it.
				std::vector<Thing> things;
				for (const Wish& wish : wishes)
					things.push_back(TryToBring(wish, file));
				return things;
			});
		busy++;
	}
	std::erase_if(m_Sources, [](const Source& source) { return source.Wishes.empty() && !source.Reading.valid(); });
}

// So that another thread can read from it. False: none can.
bool AssetShelf::Open(Source& source)
{
	const Wish& wish = *std::ranges::find_if(source.Wishes, [](const Wish& one) { return !one.Data; });
	if (source.File && source.Version == wish.Version)
		return true;
	source.Version = wish.Version;
	source.File.reset();
	if (m_Assets.SizeOf(source.Whole) > m_LargestFile)
	{
		for (const Wish& one : source.Wishes)
			if (!one.Data)
				Put({.Id = one.Id,
					.Version = one.Version,
					.Data = Error{"its file is too large to be read for a picture"},
					.IsTooLarge = true});
		return false;
	}
	source.File = m_Assets.FileForThread(source.Whole);
	if (!source.File)
		ReadHere(wish);
	return source.File != nullptr;
}

// Only this thread may ask a plugin, and the window waits for it. So it then goes on alone for four times as long.
void AssetShelf::ReadHere(const Wish& wish)
{
	const auto begin = std::chrono::steady_clock::now();
	if (begin < m_RestUntil)
		return;
	const Log::Silence silence;
	const Result<std::shared_ptr<const void>> data = m_Assets.Load(wish.Id, wish.Part.Kind);
	m_Assets.CloseFiles();
	Wish held = wish;
	if (data)
	{
		held.Data = *data;
		Put(Bring(held, nullptr));
	}
	else
		Put({.Id = wish.Id, .Version = wish.Version, .Data = data});
	const auto end = std::chrono::steady_clock::now();
	m_RestUntil = end + 4 * (end - begin);
}

} // namespace Engine::Editor::Ui
