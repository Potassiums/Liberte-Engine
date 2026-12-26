#pragma once
// Sounds made of tones, for games whose sounds nobody has recorded: a beep, a crash, a small tune.
#include "Engine/Core/Result.h"
#include "Engine/Reflect/Type.h"

#include <cstdint>
#include <filesystem>
#include <vector>

namespace Engine::Editor
{

enum class ToneShape : uint8_t
{
	Sine,
	Triangle,
	Square,
	Saw,
	Noise,
};
void Describe(EnumBuilder<ToneShape>& type);

struct Tone
{
	float Start = 0;
	float Seconds = 0.2f;
	ToneShape Shape = ToneShape::Triangle;
	float Frequency = 440;
	float EndFrequency = 0; // 0: the same.
	float Volume = 0.5f;
	float Attack = 0.005f;
	float Release = 0.05f;
};
void Describe(StructBuilder<Tone>& type);

inline constexpr float MostSecondsOfTones = 300;

// One channel with AudioMixer::Rate. All tones together may be louder than 1.
std::vector<float> MakeSound(const std::vector<Tone>& tones);
// 16 bits: what every program can open. Louder than 1 is cut off.
Result<void> WriteWav(const std::filesystem::path& path, const std::vector<float>& samples, int channels);

} // namespace Engine::Editor
