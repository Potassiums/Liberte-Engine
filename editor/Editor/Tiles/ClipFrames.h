#pragma once
// Which frames of a sheet a drag over its picture means, and what is done to the frames of a clip while it is edited.
#include "Engine/Assets/SpriteSheet.h"

#include <span>
#include <vector>

namespace Engine::Editor
{

// All frames that this rectangle touches, by their numbers, which is how one reads a sheet. In pixels of the picture;
// its corners come in any order.
std::vector<int> FramesTouched(const SpriteSheet& sheet, uvec2 picture, vec2 from, vec2 to);
// The frames at `places` become neighbors, in the order they had, and the first of them goes to the place `to` among
// all. Returns where they are then. Events stay with their frames.
std::vector<int> MoveFrames(SpriteClip& clip, std::span<const int> places, int to);
// Doubles them right after the last one, without their events: a step that is held longer is still one. Returns where
// the new ones are.
std::vector<int> DoubleFrames(SpriteClip& clip, std::span<const int> places);
void RemoveFrames(SpriteClip& clip, std::span<const int> places); // Also all of them.
// Gives each of `places` the event `name` for the one that was called `was`, or for its first one. Its others stay.
// Empty: there was none, or there is to be none.
void RenameEvents(SpriteClip& clip, std::span<const int> places, const std::string& was, const std::string& name);

} // namespace Engine::Editor
