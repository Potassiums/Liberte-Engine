#include "Editor/Textures/TextureMaker.h"

#include "Editor/Textures/BlockEncoder.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Log.h"

#include <algorithm>

namespace Engine::Editor
{

TextureMaker::~TextureMaker() = default;

TextureMaker::Job::~Job()
{
	if (Thread.joinable())
		Thread.join();
	if (!Temporary.empty())
	{
		std::error_code ignored;
		std::filesystem::remove(Temporary, ignored);
	}
}

TextureMaker::Report TextureMaker::Of(TextureCopy copy) const
{
	const auto found = m_Entries.find(copy);
	const AssetEntry* asset = m_Assets.Find(copy.Id);
	if (found == m_Entries.end() || !asset || found->second.Version != asset->Version)
		return {};
	return found->second.Status;
}

#ifdef _WIN32
namespace
{

uint64_t KeyOf(const AssetDatabase& assets, TextureCopy copy)
{
	const uint64_t parts[] = {
		assets.StampOf(copy.Id), copy.Id.Value, static_cast<uint64_t>(copy.Use), s_TextureVersion};
	// A model's stamp includes the model settings, but its embedded textures inherit the import defaults.
	const uint64_t inherited = assets.Find(copy.Id)->Whole ? static_cast<uint64_t>(TextureSettings().MaxSize) : 0;
	return HashBytes(std::as_bytes(std::span(parts)), inherited);
}

bool Fits(const SpriteSheet& sheet, uvec2 original, uvec2 size)
{
	const int count = sheet.CountFrames(original);
	for (int i = 0; i < count; i++)
		if (const auto frame = sheet.FrameAt(i, original))
		{
			const uvec2 first = (uvec2(frame->At) * size + original - 1u) / original;
			const uvec2 end = uvec2(frame->At + frame->Size) * size / original;
			if (first.x >= end.x || first.y >= end.y)
				return false;
		}
	return true;
}

} // namespace

TextureMaker::Answer TextureMaker::Find(TextureCopy copy)
{
	const AssetEntry* asset = m_Assets.Find(copy.Id);
	if (!asset || asset->Kind != Texture::s_AssetKind || !asset->Provider.empty() || m_Assets.Folder().empty())
		return {};
	Entry& entry = m_Entries[copy];
	if (entry.Version == asset->Version && entry.Status.Is != State::Ready)
		return {entry.Status.Is};
	const bool wasEncoded = entry.Version == asset->Version && entry.Status.WasEncoded;
	entry = {.Version = asset->Version};
	auto file = m_Assets.FileForThread(asset->Whole ? asset->Whole : copy.Id);
	if (!file)
		return {};
	const auto path = TexturePath(m_Assets.Folder(), copy);
	const uint64_t key = KeyOf(m_Assets, copy);
	std::error_code ignored;
	if (std::filesystem::exists(path, ignored))
		if (auto kept = LoadTextureCopy(path, copy.Use); kept && kept->Description.Key == key)
		{
			entry.Status = {State::Ready, kept->Description, {}, wasEncoded};
			if (copy.Use == TextureUse::Sprite && !asset->Whole && kept->Description.Size == kept->Description.Original)
			{
				const auto values = m_Assets.ReadValues(copy.Id);
				if (values && values->GetType().Key == TypeKey<TextureSettings>)
				{
					const auto& settings = *static_cast<const TextureSettings*>(values->Data());
					if (LimitedSize(kept->Description.Original, static_cast<uint32_t>(settings.MaxSize)) !=
						kept->Description.Size)
						entry.Status.Note = "Kept the original size: a frame would have no whole pixel left.";
				}
			}
			return {State::Ready, std::make_shared<CompressedTexture>(kept.Take())};
		}
	entry.Status.Is = State::Making;
	entry.Status.Description.Key = key;
	Job& job = m_Jobs.emplace_back();
	job.Copy = copy;
	job.Version = asset->Version;
	job.Source = std::static_pointer_cast<const Texture>(m_Assets.Held(copy.Id));
	if (!job.Source)
		job.File = std::move(file);
	job.Path = path;
	if (asset->Whole)
		job.Part = AssetPart{asset->Kind, asset->Name};
	job.Status.Description.Key = key;
	Begin(false);
	return {State::Making};
}

Result<void> TextureMaker::Prepare(Job& job)
{
	// Details already holds the decoded source. The job can share its immutable pixels until the upload is ready.
	auto held = std::move(job.Source);
	if (!held)
	{
		const auto read = job.File->Read(job.Part ? &*job.Part : nullptr);
		if (!read)
			return read.GetError();
		held = std::static_pointer_cast<const Texture>(*read);
	}
	const Texture& source = *held;
	if (source.IsHdr())
		return {};
	const TextureSettings& settings = source.Settings;
	TextureDescription& desc = job.Status.Description;
	desc.Original = source.Size();
	desc.Size = LimitedSize(desc.Original, static_cast<uint32_t>(settings.MaxSize));
	desc.Use = job.Copy.Use;
	desc.Filter = settings.Filter;
	desc.WrapU = settings.WrapU;
	desc.WrapV = settings.WrapV;
	const bool sprite = desc.Use == TextureUse::Sprite;
	if (sprite && desc.Size != desc.Original && !Fits(settings.Sheet, desc.Original, desc.Size))
	{
		desc.Size = desc.Original;
		job.Status.Note = "Kept the original size: a frame would have no whole pixel left.";
	}
	const bool automatic = desc.Filter == TextureFilter::Smooth && std::max(desc.Size.x, desc.Size.y) >= 128 &&
						   (!sprite || settings.Sheet.CountFrames(desc.Original) <= 1);
	if (settings.Compression == TextureCompression::Always ||
		(settings.Compression == TextureCompression::Automatic && automatic))
		desc.Format = desc.Use == TextureUse::Normal ? TextureFormat::Bc5 : TextureFormat::Bc7;
	else if (desc.Size == desc.Original)
		return {};

	desc.Pixels = HashBytes(std::as_bytes(std::span(source.Picture.Pixels)));
	CompressedTexture made;
	if (auto previous = LoadTextureCopy(job.Path, desc.Use))
	{
		const TextureDescription& old = previous->Description;
		if (old.Original == desc.Original && old.Size == desc.Size && old.Format == desc.Format &&
			old.Pixels == desc.Pixels)
		{
			made = previous.Take();
			made.Description = desc;
		}
	}
	if (made.Data.empty())
	{
		made = EncodeTexture(source.Picture, desc);
		job.Status.WasEncoded = true;
	}
	job.Temporary = job.Path;
	job.Temporary += "." + IdToText(RandomBits()) + ".tmp";
	job.Status.Is = State::Ready;
	return SaveTextureCopy(job.Temporary, made);
}
#else
TextureMaker::Answer TextureMaker::Find(TextureCopy)
{
	return {};
}
Result<void> TextureMaker::Prepare(Job&)
{
	return {};
}
#endif

void TextureMaker::Begin(bool finish)
{
	const auto limit = std::max(1u, std::thread::hardware_concurrency() / (finish ? 1u : 2u));
	auto running =
		static_cast<unsigned>(std::ranges::count_if(m_Jobs, [](const Job& job) { return job.Thread.joinable(); }));
	for (Job& job : m_Jobs)
	{
		if (running >= limit)
			break;
		if (job.Thread.joinable())
			continue;
		job.Thread = std::jthread(
			[&job]
			{
				if (const auto result = Prepare(job); !result)
				{
					job.Status.Is = State::Failed;
					job.Status.Note = result.GetError().Describe();
				}
				job.Done = true;
			});
		running++;
	}
}

void TextureMaker::Clean()
{
	if (m_SeenAssets == m_Assets.Revision())
		return;
	m_SeenAssets = m_Assets.Revision();
	std::erase_if(m_Entries,
		[&](const auto& pair)
		{
			const AssetEntry* asset = m_Assets.Find(pair.first.Id);
			return !asset || asset->Version != pair.second.Version;
		});
	std::erase_if(m_Jobs,
		[&](const Job& job)
		{
			const auto found = m_Entries.find(job.Copy);
			return !job.Thread.joinable() && (found == m_Entries.end() || found->second.Version != job.Version);
		});
#ifdef _WIN32
	if (m_Assets.Folder().empty())
		return;
	std::error_code error;
	const std::filesystem::directory_iterator end;
	for (std::filesystem::directory_iterator it(m_Assets.Folder() / s_TexturesFolder, error); it != end;
		it.increment(error))
	{
		const auto name = PathToUtf8(it->path().filename());
		const auto id = AssetId::Parse(name.substr(0, 16));
		if (!id || m_Assets.Find(*id) || !it->is_regular_file(error))
			continue;
		for (TextureUse use : {TextureUse::Color, TextureUse::Data, TextureUse::Normal, TextureUse::Sprite})
			if (it->path() == TexturePath(m_Assets.Folder(), {*id, use}))
				std::filesystem::remove(it->path(), error);
	}
#endif
}

void TextureMaker::Collect(bool finish)
{
	Clean();
	for (auto it = m_Jobs.begin(); it != m_Jobs.end();)
	{
		Job& job = *it;
		if (!job.Done)
		{
			++it;
			continue;
		}
		const auto found = m_Entries.find(job.Copy);
		if (found != m_Entries.end() && found->second.Version == job.Version &&
			found->second.Status.Description.Key == job.Status.Description.Key &&
			job.Path == TexturePath(m_Assets.Folder(), job.Copy))
		{
			if (job.Status.Is == State::Ready)
			{
				if (const auto error = RenameFile(job.Temporary, job.Path))
				{
					job.Status.Is = State::Failed;
					job.Status.Note = PathToUtf8(job.Path) + ": " + error.message();
				}
				else
					job.Temporary.clear();
			}
			if (job.Status.Is == State::Failed)
				Log::Warning("Texture", "{}", job.Status.Note);
			found->second.Status = std::move(job.Status);
			m_HasNews = true;
		}
		it = m_Jobs.erase(it);
	}
	Begin(finish);
	const auto now = std::chrono::steady_clock::now();
	if (m_HasNews && (m_Jobs.empty() || now - m_LastChange >= std::chrono::seconds(1)))
	{
		m_Revision++;
		m_LastChange = now;
		m_HasNews = false;
	}
}

void TextureMaker::Poll()
{
	Collect(false);
}

void TextureMaker::Finish()
{
	Collect(true);
	while (!m_Jobs.empty())
	{
		m_Jobs.front().Thread.join();
		Collect(true);
	}
}

} // namespace Engine::Editor
