#include "Editor/Tiles/LayerOrder.h"
#include "Engine/Game/EngineTypes.h"
#include "Engine/Render/SpriteComponents.h"
#include "Engine/World/Transform.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <format>
#include <random>

using namespace Engine;
using namespace Engine::Editor;

TEST_SUITE_BEGIN("LayerOrder");

namespace
{

bool Covers(const TileLayer& a, const TileLayer& b)
{
	return a.Layer != b.Layer         ? a.Layer > b.Layer
		   : a.Nearness != b.Nearness ? a.Nearness > b.Nearness
									  : a.Place > b.Place;
}

std::string Moved(std::vector<TileLayer> layers, size_t from, size_t to)
{
	std::string out;
	for (const TileLayer& one : MoveLayer(std::move(layers), from, to))
		out += std::format("{}:{} ", one.Map.Value, one.Layer);
	return out;
}

} // namespace

TEST_CASE("The layers are in the order in which they are drawn")
{
	ComponentRegistry components;
	AddEngineComponents(components);
	World world(components);
	const auto add = [&](const char* name, int layer, float z)
	{
		const Entity entity = world.Create(name);
		world.Add<Transform>(entity, {.Position = {0, 0, z}});
		world.Add<TileMap>(entity, {.Layer = layer});
	};
	const auto order = [&]
	{
		std::string out;
		for (const TileLayer& layer : LayersOf(world))
			out += world.NameOf(world.Find(layer.Map)) + " ";
		return out;
	};
	// What is less than a millimeter apart is equally near, so the later one covers the other.
	add("Near", 0, 0.0004f);
	add("Far", 0, 0);
	CHECK_EQ(order(), "Far Near ");
	add("Front", 0, 0.002f);
	CHECK_EQ(order(), "Front Far Near ");
	// There are 65,536 layers. All beyond are drawn in the last one.
	add("Sky", 50000, 0);
	add("Sun", 40000, 0);
	add("Pit", -40000, 0);
	CHECK_EQ(order(), "Sun Sky Front Far Near Pit ");
	CHECK_EQ(LayersOf(world).front().Layer, 32767);
	CHECK_EQ(LayersOf(world).back().Layer, -32768);
}

TEST_CASE("Only what has to be is given another number")
{
	// Front, ground and background as most levels have them; the player's sprites are in the Layer 0.
	const std::vector<TileLayer> level{{EntityId{1}, 10, 0, 3}, {EntityId{2}, 0, 0, 2}, {EntityId{3}, -5, 0, 1}};
	CHECK_EQ(Moved(level, 2, 1), "3:1 "); // It has to be above the ground, which comes later in the outliner.
	CHECK_EQ(Moved(level, 1, 0), "2:11 ");
	CHECK_EQ(Moved(level, 0, 2), "1:-6 "); // The background comes first in the outliner.
	CHECK_EQ(Moved(level, 1, 1), "");
	// With no room in between the ones above give way, and nothing below.
	const std::vector<TileLayer> tight{{EntityId{1}, 1, 0, 1}, {EntityId{2}, 0, 0, 2}, {EntityId{3}, 0, 0, 1}};
	CHECK_EQ(Moved(tight, 2, 1), "3:1 1:2 ");
	// But they cannot rise above the highest Layer there is, nor can one go below the lowest.
	CHECK_EQ(Moved({{EntityId{1}, 32767, 0, 2}, {EntityId{2}, 32767, 0, 1}, {EntityId{3}, 32766, 0, 3}}, 1, 0),
		"3:32765 1:32766 ");
	CHECK_EQ(Moved({{EntityId{1}, 0, 0, 2}, {EntityId{2}, -32768, 0, 1}}, 0, 1), "1:-32768 2:-32767 ");
}

TEST_CASE("Whatever is moved where, the order is the one that was asked for")
{
	std::minstd_rand random(3);
	const auto below = [&](size_t count) { return random() % count; };
	for (int round = 0; round < 2000; round++)
	{
		std::vector<TileLayer> layers;
		const int middle = std::array{0, 32767, -32768}[static_cast<size_t>(round) % 3];
		for (size_t i = 0; i < 2 + below(6); i++)
			layers.push_back({EntityId{i + 1}, std::clamp(middle + static_cast<int>(below(5)) - 2, -32768, 32767),
				static_cast<float>(below(2)), int(i)});
		std::ranges::sort(layers, Covers);
		const size_t from = below(layers.size()), to = below(layers.size());
		std::vector<TileLayer> asked = layers;
		const TileLayer moved = asked[from];
		asked.erase(asked.begin() + static_cast<ptrdiff_t>(from));
		asked.insert(asked.begin() + static_cast<ptrdiff_t>(to), moved);
		for (const TileLayer& changed : MoveLayer(layers, from, to))
		{
			TileLayer& one = *std::ranges::find(asked, changed.Map, &TileLayer::Map);
			CHECK_MESSAGE(
				(changed.Map == moved.Map || changed.Layer > one.Layer || middle > 0), "one that was not moved sank");
			CHECK(std::clamp(changed.Layer, -32768, 32767) == changed.Layer);
			one.Layer = changed.Layer;
		}
		CHECK(std::ranges::is_sorted(asked, Covers));
	}
}

TEST_SUITE_END();
