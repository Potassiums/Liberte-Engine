#include "Editor/Audio/SoundMaker.h"

#include "Engine/Audio/AudioMixer.h"
#include "Engine/Core/File.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <string_view>

namespace Engine::Editor
{

namespace
{

// A square or a saw has steps, and a step that falls between two samples sounds wrong unless it is rounded a little.
// `at`: how far through the wave, 0 to 1; `step`: how far it goes from one sample to the next.
double RoundedStep(double at, double step)
{
	if (at < step)
	{
		const double t = at / step;
		return t + t - t * t - 1;
	}
	if (at > 1 - step)
	{
		const double t = (at - 1) / step;
		return t * t + t + t + 1;
	}
	return 0;
}

double WaveAt(ToneShape shape, double at, double step)
{
	switch (shape)
	{
	case ToneShape::Sine:
		return std::sin(at * 2 * std::numbers::pi);
	case ToneShape::Triangle:
		return 1 - 4 * std::abs(std::fmod(at + 0.25, 1.0) - 0.5);
	case ToneShape::Square:
		return (at < 0.5 ? 1.0 : -1.0) + RoundedStep(at, step) - RoundedStep(std::fmod(at + 0.5, 1.0), step);
	case ToneShape::Saw:
		return 2 * at - 1 - RoundedStep(at, step);
	case ToneShape::Noise:
		break;
	}
	return 0;
}

void Add(const Tone& tone, std::vector<float>& samples)
{
	const double rate = AudioMixer::Rate;
	const size_t first = static_cast<size_t>(std::lround(tone.Start * rate));
	const size_t count = std::min(static_cast<size_t>(std::lround(tone.Seconds * rate)), samples.size() - first);
	const double from = tone.Frequency, to = tone.EndFrequency > 0 ? tone.EndFrequency : tone.Frequency;
	// Both together may be longer than the tone, which then never is as loud as it could be.
	const double attack = std::max(tone.Attack * rate, 1.0), release = std::max(tone.Release * rate, 1.0);
	double at = 0, held = 0;
	uint32_t chance = 0x9e3779b9; // The same noise each time.
	for (size_t i = 0; i < count; i++)
	{
		// Evenly by ear: from one octave to the next takes the same time.
		const double step =
			std::min(from * std::pow(to / from, static_cast<double>(i) / static_cast<double>(count)) / rate, 0.5);
		if (tone.Shape == ToneShape::Noise && (i == 0 || at + step >= 1))
		{
			chance ^= chance << 13;
			chance ^= chance >> 17;
			chance ^= chance << 5;
			held = chance / 2147483648.0 - 1;
		}
		at = i == 0 ? 0 : std::fmod(at + step, 1.0);
		const double wave = tone.Shape == ToneShape::Noise ? held : WaveAt(tone.Shape, at, step);
		const double envelope =
			std::min({1.0, static_cast<double>(i) / attack, static_cast<double>(count - i) / release});
		samples[first + i] += static_cast<float>(wave * envelope * tone.Volume);
	}
}

} // namespace

void Describe(EnumBuilder<ToneShape>& type)
{
	type.Name("ToneShape");
	type.Value("Sine", ToneShape::Sine);
	type.Value("Triangle", ToneShape::Triangle);
	type.Value("Square", ToneShape::Square);
	type.Value("Saw", ToneShape::Saw);
	type.Value("Noise", ToneShape::Noise);
}

void Describe(StructBuilder<Tone>& type)
{
	type.Name("Tone");
	type.Field("Start", &Tone::Start, {.Unit = "s", .Min = 0, .Max = MostSecondsOfTones});
	type.Field("Seconds", &Tone::Seconds, {.Min = 0.001, .Max = MostSecondsOfTones});
	type.Field("Shape", &Tone::Shape,
		{.Note = "Sine is the softest, then Triangle, Square and Saw. Noise is for steps, crashes and wind: its "
				 "Frequency sets its character: 500 rumbles, 10000 hisses"});
	type.Field("Frequency", &Tone::Frequency,
		{.Note = "440 is the A above middle C; each semitone up multiplies the frequency by 1.0595",
			.Unit = "Hz",
			.Min = 10,
			.Max = 20000});
	type.Field("EndFrequency", &Tone::EndFrequency,
		{.Note = "The frequency it glides to until its end. 0: it stays the same",
			.Unit = "Hz",
			.Min = 0,
			.Max = 20000});
	type.Field("Volume", &Tone::Volume, {.Min = 0, .Max = 1});
	type.Field("Attack", &Tone::Attack, {.Note = "How long the sound fades in", .Unit = "s", .Min = 0});
	type.Field("Release", &Tone::Release,
		{.Note = "How long the sound fades out at the end of its Seconds. As long as Seconds: it decays like a string "
				 "or a bell",
			.Unit = "s",
			.Min = 0});
}

std::vector<float> MakeSound(const std::vector<Tone>& tones)
{
	double end = 0;
	for (const Tone& tone : tones)
		end = std::max(end, static_cast<double>(tone.Start) + tone.Seconds);
	std::vector<float> samples(static_cast<size_t>(std::ceil(end * AudioMixer::Rate)) + 1);
	for (const Tone& tone : tones)
		Add(tone, samples);
	return samples;
}

Result<void> WriteWav(const std::filesystem::path& path, const std::vector<float>& samples, int channels)
{
	std::vector<std::byte> bytes;
	bytes.reserve(44 + samples.size() * 2);
	const auto text = [&](std::string_view word)
	{
		for (const char c : word)
			bytes.push_back(std::byte(c));
	};
	const auto number = [&](uint32_t value, int size)
	{
		for (int at = 0; at < size; ++at)
			bytes.push_back(std::byte(value >> (8 * at)));
	};
	const uint32_t size = static_cast<uint32_t>(samples.size() * 2), rate = AudioMixer::Rate;
	const uint32_t width = static_cast<uint32_t>(channels) * 2;
	text("RIFF");
	number(36 + size, 4);
	text("WAVEfmt ");
	number(16, 4);
	number(1, 2);
	number(static_cast<uint32_t>(channels), 2);
	number(rate, 4);
	number(rate * width, 4);
	number(width, 2);
	number(16, 2);
	text("data");
	number(size, 4);
	for (const float sample : samples)
		number(static_cast<uint32_t>(static_cast<int32_t>(std::lround(std::clamp(sample, -1.0f, 1.0f) * 32767))), 2);
	return WriteFile(path, bytes);
}

} // namespace Engine::Editor
