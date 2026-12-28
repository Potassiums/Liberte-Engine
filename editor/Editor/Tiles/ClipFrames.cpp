#include "Editor/Tiles/ClipFrames.h"

#include <algorithm>
#include <numeric>

namespace Engine::Editor
{

std::vector<int> FramesTouched(const SpriteSheet& sheet, uvec2 picture, vec2 from, vec2 to)
{
	const vec2 low = glm::min(from, to), high = glm::max(from, to);
	std::vector<int> frames;
	const auto add = [&](int number)
	{
		const std::optional<SpriteFrame> frame = sheet.FrameAt(number, picture);
		// Its far edges belong to the next one.
		if (frame && glm::all(glm::lessThan(low, frame->At + frame->Size)) &&
			glm::all(glm::greaterThanEqual(high, frame->At)))
			frames.push_back(number);
	};
	if (!sheet.Frames.empty())
	{
		for (size_t i = 0; i < sheet.Frames.size(); i++)
			add(static_cast<int>(i));
		return frames;
	}
	const uvec2 cells = sheet.Cells(picture);
	if (cells.x == 0 || cells.y == 0)
		return {};
	const vec2 size = sheet.CellSize.x > 0 && sheet.CellSize.y > 0 ? sheet.CellSize : vec2(picture);
	const auto cellAt = [&](vec2 pixel)
	{
		return glm::clamp(
			ivec2(glm::floor((pixel - sheet.Margin) / (size + sheet.Spacing))), ivec2(0), ivec2(cells) - 1);
	};
	const ivec2 first = cellAt(low), last = cellAt(high);
	for (int y = first.y; y <= last.y; y++)
		for (int x = first.x; x <= last.x; x++)
			add(y * static_cast<int>(cells.x) + x);
	return frames;
}

static std::vector<int> Sorted(std::span<const int> places, size_t count)
{
	std::vector<int> sorted(places.begin(), places.end());
	std::ranges::sort(sorted);
	const auto again = std::ranges::unique(sorted);
	sorted.erase(again.begin(), again.end());
	std::erase_if(sorted, [&](int place) { return place < 0 || static_cast<size_t>(place) >= count; });
	return sorted;
}

// `order`: for each place that the clip has then, which one it is of those it had.
static void Arrange(SpriteClip& clip, const std::vector<int>& order)
{
	std::vector<int> frames;
	std::vector<SpriteClipEvent> events;
	for (size_t i = 0; i < order.size(); i++)
	{
		frames.push_back(clip.Frames[static_cast<size_t>(order[i])]);
		if (std::find(order.begin(), order.begin() + static_cast<ptrdiff_t>(i), order[i]) !=
			order.begin() + static_cast<ptrdiff_t>(i))
			continue;
		for (const SpriteClipEvent& event : clip.Events)
			if (event.At == order[i])
				events.push_back({static_cast<int>(i), event.Name});
	}
	clip.Frames = std::move(frames);
	clip.Events = std::move(events);
}

static std::vector<int> CountUp(int from, size_t count)
{
	std::vector<int> numbers(count);
	std::iota(numbers.begin(), numbers.end(), from);
	return numbers;
}

std::vector<int> MoveFrames(SpriteClip& clip, std::span<const int> places, int to)
{
	const std::vector<int> moved = Sorted(places, clip.Frames.size());
	std::vector<int> order;
	for (const int place : CountUp(0, clip.Frames.size()))
		if (!std::ranges::binary_search(moved, place))
			order.push_back(place);
	const int at = std::clamp(to, 0, static_cast<int>(order.size()));
	order.insert(order.begin() + at, moved.begin(), moved.end());
	Arrange(clip, order);
	return CountUp(at, moved.size());
}

std::vector<int> DoubleFrames(SpriteClip& clip, std::span<const int> places)
{
	const std::vector<int> doubled = Sorted(places, clip.Frames.size());
	if (doubled.empty())
		return {};
	std::vector<int> order = CountUp(0, clip.Frames.size());
	order.insert(order.begin() + doubled.back() + 1, doubled.begin(), doubled.end());
	Arrange(clip, order);
	return CountUp(doubled.back() + 1, doubled.size());
}

void RemoveFrames(SpriteClip& clip, std::span<const int> places)
{
	const std::vector<int> removed = Sorted(places, clip.Frames.size());
	std::vector<int> order = CountUp(0, clip.Frames.size());
	std::erase_if(order, [&](int place) { return std::ranges::binary_search(removed, place); });
	Arrange(clip, order);
}

void RenameEvents(SpriteClip& clip, std::span<const int> places, const std::string& was, const std::string& name)
{
	for (const int place : places)
	{
		const bool hasIt = std::ranges::find(clip.Events, SpriteClipEvent{place, name}) != clip.Events.end();
		auto event = std::ranges::find(clip.Events, SpriteClipEvent{place, was});
		if (event == clip.Events.end() && !hasIt)
			event = std::ranges::find(clip.Events, place, &SpriteClipEvent::At);
		if (event != clip.Events.end() && (!hasIt || was == name))
			event->Name = name;
		else if (event != clip.Events.end()) // Scripts would be told twice.
			clip.Events.erase(event);
		else if (!hasIt)
			clip.Events.push_back({place, name});
	}
	std::erase_if(clip.Events, [](const SpriteClipEvent& event) { return event.Name.empty(); });
	std::ranges::stable_sort(clip.Events, {}, &SpriteClipEvent::At);
}

} // namespace Engine::Editor
