#include "Engine/Player/Recording.h"

#include "Engine/Core/File.h"
#include "Engine/Reflect/Value.h"

#include <algorithm>
#include <format>
#include <utility>

namespace Engine
{

void Describe(StructBuilder<RecordedInput>& type)
{
	type.Name("RecordedInput");
	type.Field("Step", &RecordedInput::Step, {.Note = "The step that receives it, from 1", .Min = 1});
	type.Field("Control", &RecordedInput::Control, {.Note = "Empty: the pointer moves"});
	type.Field("Value", &RecordedInput::Value, {.Note = "As in Play.Press: 1 pressed, 0 released"});
	type.Field("Device", &RecordedInput::Device, {.Min = 0});
	type.Field(
		"Pointer", &RecordedInput::Pointer, {.Note = "The target of the pointer in the game's view", .Unit = "pixels"});
	type.Field(
		"Click", &RecordedInput::Click, {.Note = "Used instead of all these: the Button or InputField to click"});
	type.Field("Text", &RecordedInput::Text,
		{.Note = "Used instead: typed into the InputField that has the focus, or that Click gives it to"});
}

void Describe(StructBuilder<RecordedPicture>& type)
{
	type.Name("RecordedPicture");
	type.Field("Step", &RecordedPicture::Step, {.Note = "The image is taken after this step", .Min = 1});
	type.Field("File", &RecordedPicture::File,
		{.Note = "A name that ends in .png, relative to the recording's folder", .IsRequired = true});
}

void Describe(StructBuilder<Recording>& type)
{
	type.Name("Recording");
	type.Field("Seed", &Recording::Seed, {.Note = "The seed for all random numbers in scripts", .Min = 1});
	type.Field(
		"Steps", &Recording::Steps, {.Note = "The number of steps, unless the game ends itself earlier", .Min = 1});
	type.Field(
		"Width", &Recording::Width, {.Note = "The size of the game's view", .Unit = "pixels", .Min = 1, .Max = 8192});
	type.Field("Height", &Recording::Height, {.Unit = "pixels", .Min = 1, .Max = 8192});
	type.Field("Input", &Recording::Input, {.Note = "In the order in which it happens"});
	type.Field("Pictures", &Recording::Pictures);
}

Result<Recording> LoadRecording(const std::filesystem::path& path)
{
	const Result<Json> json = ReadJsonFile(path);
	if (!json)
		return json.GetError();
	Result<Recording> recording = FromJson<Recording>(*json, "Recording");
	if (!recording && recording.GetError().File.empty())
		return Error{recording.GetError().Message, PathToUtf8(path)};
	if (!recording)
		return recording;
	for (size_t i = 1; i < recording->Input.size(); i++)
		if (recording->Input[i].Step < recording->Input[i - 1].Step)
			return Error{
				std::format(
					"Input[{}] is at step {}, after one at step {}. They have to be in the order in which they happen",
					i, recording->Input[i].Step, recording->Input[i - 1].Step),
				PathToUtf8(path)};
	// Whoever wrote it would believe that all of it had happened.
	const auto check = [&](const char* list, const auto& all) -> Result<void>
	{
		for (size_t i = 0; i < all.size(); i++)
			if (all[i].Step > recording->Steps)
				return Error{std::format("{}[{}] is at step {}, but there are only {} Steps", list, i, all[i].Step,
								 recording->Steps),
					PathToUtf8(path)};
		return {};
	};
	for (const Result<void>& good : {check("Input", recording->Input), check("Pictures", recording->Pictures)})
		if (!good)
			return good.GetError();
	return recording;
}

Result<void> Replay(
	Simulation& game, const Recording& recording, const std::function<Result<void>(uint64_t step)>& after)
{
	game.Interface().SetPixels(vec2(recording.Width, recording.Height));
	vec2 pointer(0.0f);
	auto next = recording.Input.begin();
	for (uint64_t step = 1; step <= recording.Steps && !game.WantsToQuit(); step++)
	{
		for (; next != recording.Input.end() && next->Step <= step; ++next)
		{
			if (next->Click)
			{
				const Entity clicked = game.Content().Find(next->Click);
				if (clicked == Entity::None)
					return Error{std::format("step {}: there is no entity {} to click", step, next->Click.ToText())};
				if (const Result<void> good = game.Interface().Click(clicked); !good)
					return Error{std::format("step {}: {}", step, good.GetError().Message)};
			}
			if (!next->Text.empty())
			{
				if (const Result<void> good = game.Interface().Type(next->Text); !good)
					return Error{std::format("step {}: {}", step, good.GetError().Message)};
			}
			else if (!next->Click && next->Control != InputControl::Count)
				game.Push({next->Control, next->Value, {}, next->Device});
			else if (!next->Click)
			{
				std::vector<InputEvent> events;
				AppendPointerEvents(std::exchange(pointer, next->Pointer), next->Pointer, events);
				for (const InputEvent& event : events)
					game.Push(event);
			}
		}
		game.Step();
		if (const Result<void> good = after(step); !good)
			return good;
	}
	return {};
}

} // namespace Engine
