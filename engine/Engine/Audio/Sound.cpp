#include "Engine/Audio/Sound.h"

#include "Engine/Audio/SoundDecoder.h"
#include "Engine/Core/File.h"

#include <algorithm>

namespace Engine
{

namespace
{

constexpr double LongestToHold = 300; // Even if it is asked for: 110 MB.
constexpr size_t PartFrames = 16384;

class SoundFile : public AssetFile
{
public:
	SoundFile(const AssetSource& source, FilePart place)
		: m_Name(PathToUtf8(source.Path)),
		  m_Place(std::move(place)),
		  m_Reading(static_cast<const SoundSettings*>(source.Settings)->LoadType)
	{
	}

	Result<std::shared_ptr<const void>> Read(const AssetPart*) override
	{
		Result<std::unique_ptr<SoundDecoder>> opened = SoundDecoder::Open(m_Place);
		if (!opened)
			return opened.GetError();
		SoundDecoder& decoder = **opened;
		auto sound = std::make_shared<Sound>();
		sound->Rate = decoder.Rate();
		sound->Channels = decoder.Channels();
		sound->Place = m_Place;

		const double seconds = static_cast<double>(decoder.Frames()) / sound->Rate; // 0: it does not say.
		if (m_Reading == SoundReading::Streamed ||
			(m_Reading == SoundReading::Automatic && seconds > Sound::LongestHeld))
		{
			sound->Frames = seconds > 0 ? decoder.Frames() : Count(decoder);
			// What a damaged file says can be anything, and nobody waits for centuries.
			if (static_cast<double>(sound->Frames) / sound->Rate > s_LongestStreamed)
				return Failure(
					std::format("claims to be longer than {} hours, so it is damaged", s_LongestStreamed / 3600));
			return sound->Frames > 0 ? Result<std::shared_ptr<const void>>(std::move(sound)) : Empty();
		}

		// It says how long it is, but what counts is what comes out of it.
		const size_t most = static_cast<size_t>(LongestToHold * sound->Rate);
		const size_t channels = static_cast<size_t>(sound->Channels);
		sound->Samples.reserve(static_cast<size_t>(std::min(seconds, Sound::LongestHeld) * sound->Rate) * channels);
		for (bool isMore = true; isMore;)
		{
			const size_t before = sound->Samples.size();
			sound->Samples.resize(before + PartFrames * channels);
			const size_t read = decoder.Read(std::span(sound->Samples).subspan(before));
			sound->Samples.resize(before + read * channels);
			isMore = read == PartFrames;
			if (sound->Samples.size() / channels > most)
			{
				if (m_Reading == SoundReading::InMemory)
					return Failure(std::format(
						"is longer than {} s, which is too long to be loaded into memory: set LoadType to Streamed",
						LongestToHold));
				return Failure(std::format(
					"does not contain its length, and is longer than {} s: set LoadType to Streamed", LongestToHold));
			}
		}
		sound->Samples.shrink_to_fit();
		sound->Frames = sound->Samples.size() / channels;
		return sound->Frames > 0 ? Result<std::shared_ptr<const void>>(std::move(sound)) : Empty();
	}

private:
	static constexpr double s_LongestStreamed = 24 * 3600;

	Error Failure(std::string message) const { return {std::move(message), m_Name}; }
	Result<std::shared_ptr<const void>> Empty() const { return Failure("contains no sound"); }

	static uint64_t Count(SoundDecoder& decoder)
	{
		std::vector<float> samples(PartFrames * static_cast<size_t>(decoder.Channels()));
		uint64_t count = 0;
		for (size_t read = PartFrames; read == PartFrames; count += read)
			read = decoder.Read(samples);
		return count;
	}

	std::string m_Name;
	FilePart m_Place;
	SoundReading m_Reading;
};

} // namespace

void Describe(EnumBuilder<SoundReading>& type)
{
	type.Name("SoundReading");
	type.Value("Automatic", SoundReading::Automatic, "Held in memory up to 10 s, streamed if it is longer");
	type.Value("InMemory", SoundReading::InMemory,
		"Completely in memory: it starts at once, and can be played many times at once", "Held");
	type.Value("Streamed", SoundReading::Streamed,
		"Read during playback: for music and long speech, of which only a few play at once");
}

void Describe(StructBuilder<SoundSettings>& type)
{
	type.Name("SoundSettings");
	type.Field(
		"LoadType", &SoundSettings::LoadType, {.Note = "Whether it is loaded into memory", .FormerName = "Reading"});
}

AssetImporter MakeSoundImporter()
{
	return {.Kind = Sound::s_AssetKind,
		.Extensions = {".wav", ".flac", ".mp3"},
		.Settings = &TypeOf<SoundSettings>(),
		.Open = [](const AssetSource& source) -> Result<std::unique_ptr<AssetFile>>
		{
			Result<FilePart> place = PlaceOfFile(source.Path, source.Files);
			if (!place)
				return place.GetError();
			return std::unique_ptr<AssetFile>(std::make_unique<SoundFile>(source, place.Take()));
		}};
}

} // namespace Engine
