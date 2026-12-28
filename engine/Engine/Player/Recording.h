#pragma once
// What was pressed in a game and when, so that it can be played again: the same steps with the same seed and the same
// keys give the same game.
#include "Engine/Game/Simulation.h"

#include <filesystem>
#include <functional>
#include <vector>

namespace Engine
{

struct RecordedInput
{
	uint64_t Step = 1; // The one that sees it, from 1.
	InputControl Control = InputControl::Count;
	float Value = 0;
	int Device = 0;
	vec2 Pointer{0.0f}; // Without a control: where the pointer goes to.
	EntityId Click;     // In place of all that: the button or field that is clicked,
	std::string Text;   // or what is typed into the field that has the focus.
};
void Describe(StructBuilder<RecordedInput>& type);

struct RecordedPicture
{
	uint64_t Step = 1; // After this one.
	std::string File;  // A .png, from the recording's folder.
};
void Describe(StructBuilder<RecordedPicture>& type);

struct Recording
{
	uint64_t Seed = 1;
	uint64_t Steps = 60; // Unless the game ends itself before.
	int Width = 1280, Height = 720;
	std::vector<RecordedInput> Input;
	std::vector<RecordedPicture> Pictures;
};
void Describe(StructBuilder<Recording>& type);

Result<Recording> LoadRecording(const std::filesystem::path& path);

// Plays all of it as fast as that goes. `after` is called after each step; an error from it ends it.
Result<void> Replay(
	Simulation& game, const Recording& recording, const std::function<Result<void>(uint64_t step)>& after);

} // namespace Engine
