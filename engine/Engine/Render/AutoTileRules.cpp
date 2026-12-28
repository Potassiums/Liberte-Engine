#include "Engine/Render/AutoTileRules.h"

#include <algorithm>
#include <cassert>
#include <limits>

namespace Engine
{

namespace
{

// Cells beside each other are mostly in the same chunk, so it is not looked for each time. The map must not change.
class CellReader
{
public:
	explicit CellReader(const TileMap& map)
		: m_Map(map)
	{
	}
	int At(ivec2 cell)
	{
		constexpr int Size = TileChunk::Size;
		const ivec2 chunk(FloorDivide(cell.x), FloorDivide(cell.y));
		if (!m_HasLooked || chunk != m_At)
		{
			const auto key = [](const TileChunk& one) { return std::pair(one.Y, one.X); };
			const auto found = std::ranges::lower_bound(m_Map.Chunks, std::pair(chunk.y, chunk.x), {}, key);
			m_Chunk = found != m_Map.Chunks.end() && key(*found) == std::pair(chunk.y, chunk.x) ? &*found : nullptr;
			m_At = chunk;
			m_HasLooked = true;
		}
		const ivec2 within = cell - chunk * Size;
		return m_Chunk ? m_Chunk->Tiles[static_cast<size_t>(within.y * Size + within.x)] : Tile::Nothing;
	}

private:
	static int FloorDivide(int cell) { return cell >= 0 ? cell / TileChunk::Size : (cell + 1) / TileChunk::Size - 1; }

	const TileMap& m_Map;
	const TileChunk* m_Chunk = nullptr;
	ivec2 m_At{0};
	bool m_HasLooked = false;
};

bool IsCorner(int side)
{
	return side == TileSide::UpLeft || side == TileSide::UpRight || side == TileSide::DownLeft ||
		   side == TileSide::DownRight;
}

// From 0 to 1 and the same for a cell each time, so that a variant stays when something beside it is painted, and a
// level that is written twice is the same twice.
double ChanceOf(ivec2 cell)
{
	uint64_t number = uint64_t(uint32_t(cell.x)) << 32 | uint32_t(cell.y);
	number = (number ^ number >> 30) * 0xbf58476d1ce4e5b9u + 0x9e3779b97f4a7c15u;
	number = (number ^ number >> 27) * 0x94d049bb133111ebu;
	number ^= number >> 31;
	return static_cast<double>(number >> 11) / static_cast<double>(1ull << 53);
}

} // namespace

AutoTileRules::AutoTileRules(const SpriteSheet& sheet)
{
	const auto placeOf = [&](const std::string& name)
	{
		const auto found = std::ranges::find(sheet.AutoTiles, name, &AutoTile::Name);
		return found == sheet.AutoTiles.end() ? None : static_cast<int>(found - sheet.AutoTiles.begin());
	};
	const size_t count = sheet.AutoTiles.size();
	std::vector<std::vector<bool>> against(count, std::vector<bool>(count)), joins = against;
	for (size_t i = 0; i < count; i++)
	{
		const AutoTile& tile = sheet.AutoTiles[i];
		Set& set = m_Sets.emplace_back();
		set.Name = tile.Name;
		set.IsChosen = std::ranges::any_of(tile.Frames, [](const AutoTileFrame& frame) { return frame.Weight > 0; });
		joins[i][i] = true;
		for (const std::string& other : tile.JoinsWith)
			if (const int place = placeOf(other); place != None)
				joins[i][static_cast<size_t>(place)] = joins[static_cast<size_t>(place)][i] = true;
		for (const AutoTileFrame& frame : tile.Frames)
		{
			const int place = frame.Against.empty() ? None : placeOf(frame.Against);
			if (place != None && (frame.Weight > 0 || !set.IsChosen)) // The other one cannot rely on it otherwise.
				against[i][static_cast<size_t>(place)] = true;
			m_Owners.try_emplace(frame.Frame, static_cast<int>(i), static_cast<int>(set.Rules.size()));
			set.Rules.push_back(
				{frame.Frame, DropLooseCorners(ReadSides(frame.Around).value_or(TileSide::All)), place, frame.Weight});
		}
	}
	// Where another one shows the transition to this one, this one has no edge of its own there.
	for (size_t i = 0; i < count; i++)
		for (size_t j = 0; j < count; j++)
			if (against[j][i] && !against[i][j])
				joins[i][j] = true;
	for (size_t i = 0; i < count; i++)
		m_Sets[i].Joins = std::move(joins[i]);
}

int AutoTileRules::Find(std::string_view name) const
{
	const auto found = std::ranges::find(m_Sets, name, &Set::Name);
	return found == m_Sets.end() ? None : static_cast<int>(found - m_Sets.begin());
}

int AutoTileRules::Of(int tile) const
{
	if (tile < 0 || m_Owners.empty())
		return None;
	const auto found = m_Owners.find(Tile::Unpack(tile).Frame);
	return found == m_Owners.end() ? None : found->second.first;
}

// A wrong side is worse than all four corners, and what lies beyond an edge matters less than whether there is one. In
// a corner between another auto tile and nothing, the tile that shows the other one is taken: the other one relies on
// that and has no edge there, so there would be a gap.
int AutoTileRules::CostOf(const Rule& rule, const Place& place)
{
	int cost = 0;
	for (int side = 0; side < 8; side++)
	{
		const int scale = IsCorner(side) ? 1 : 10;
		const bool joins = (place.Sides >> side & 1) != 0;
		if (((rule.Sides >> side & 1) != 0) != joins)
			cost += 100 * scale;
		else if (!joins && place.Others[side] != Unseen && rule.Against != place.Others[side])
			cost += (place.Others[side] == None ? 2 : rule.Against == None ? 3 : 4) * scale;
	}
	return cost;
}

std::vector<int> AutoTileRules::Fitting(const Set& set, const Place& place) const
{
	std::vector<int> fitting;
	int best = std::numeric_limits<int>::max();
	for (size_t i = 0; i < set.Rules.size(); i++)
	{
		const Rule& rule = set.Rules[i];
		if (set.IsChosen && rule.Weight <= 0)
			continue;
		const int cost = CostOf(rule, place);
		if (cost < best)
			fitting.clear();
		else if (cost > best || rule.Sides != set.Rules[static_cast<size_t>(fitting[0])].Sides ||
				 rule.Against != set.Rules[static_cast<size_t>(fitting[0])].Against)
			continue;
		best = cost;
		fitting.push_back(static_cast<int>(i));
	}
	return fitting;
}

std::vector<CellTile> AutoTileRules::Choose(const TileMap& map, std::span<const CellTile> put) const
{
	TileMap laid; // Which auto tile each cell of `put` is going to be, and one more: 0 for none. The last one counts.
	for (const auto& [cell, tile] : put)
	{
		assert(tile >= Tile::Nothing - static_cast<int>(m_Sets.size()));
		laid.Put(cell, (tile < Tile::Nothing ? Tile::Nothing - 1 - tile : Of(tile)) + 1);
	}
	CellReader before(map), after(laid);
	const auto setAt = [&](ivec2 cell)
	{
		const int now = after.At(cell);
		return now == Tile::Nothing ? Of(before.At(cell)) : now - 1;
	};

	// Most cells of a large area have the same around them.
	std::unordered_map<uint64_t, std::vector<int>> known;
	const auto choose = [&](ivec2 cell, int which)
	{
		const Set& set = m_Sets[static_cast<size_t>(which)];
		const int now = before.At(cell);
		if (set.Rules.empty())
			return now;
		Place place;
		uint64_t key = static_cast<uint64_t>(which);
		for (int side = 0; side < 8; side++)
		{
			const int other = setAt(cell + s_CellsAround[side]);
			place.Others[side] = other;
			if (other != None && set.Joins[static_cast<size_t>(other)])
				place.Sides |= static_cast<uint8_t>(1 << side);
		}
		place.Sides = DropLooseCorners(place.Sides);
		for (int side = 0; side < 8; side++)
		{
			// A corner that joins, but not both sides next to it: no tile shows it.
			if (place.Others[side] != None && set.Joins[static_cast<size_t>(place.Others[side])])
				place.Others[side] = Unseen;
			key = key * 0x9e3779b97f4a7c15u + static_cast<uint64_t>(place.Others[side] - Unseen);
		}
		key = key * 0x9e3779b97f4a7c15u + place.Sides;
		const auto [found, isNew] = known.try_emplace(key);
		if (isNew)
			found->second = Fitting(set, place);
		const std::vector<int>& fitting = found->second;
		const auto ruleAt = [&](int number) -> const Rule& { return set.Rules[static_cast<size_t>(number)]; };
		// One that is right already stays, as it is turned and whichever variant it is.
		if (Of(now) == which)
		{
			const int its = m_Owners.at(Tile::Unpack(now).Frame).second;
			if (std::ranges::find(fitting, its) != fitting.end() ||
				(ruleAt(its).Weight <= 0 && CostOf(ruleAt(its), place) <= CostOf(ruleAt(fitting[0]), place)))
				return now;
		}
		double all = 0;
		for (const int number : fitting)
			all += double(ruleAt(number).Weight);
		double left = ChanceOf(cell) * all;
		for (const int number : fitting)
		{
			left -= double(ruleAt(number).Weight);
			if (left < 0)
				return ruleAt(number).Frame;
		}
		return ruleAt(fitting[0]).Frame;
	};

	std::vector<CellTile> out;
	out.reserve(put.size());
	TileMap done;
	for (size_t i = put.size(); i-- > 0;)
	{
		const auto& [cell, tile] = put[i];
		if (done.At(cell) != Tile::Nothing)
			continue;
		done.Put(cell, 0);
		out.push_back({cell, tile < Tile::Nothing ? choose(cell, Tile::Nothing - 1 - tile) : tile});
	}
	if (IsEmpty())
		return out;
	for (const auto& [cell, tile] : put)
	{
		// Of a cell that is named twice both are asked about, which is no harm.
		if (tile > Tile::Nothing || Of(before.At(cell)) == setAt(cell))
			continue;
		for (const ivec2 way : s_CellsAround)
		{
			const ivec2 beside = cell + way;
			const int which = setAt(beside);
			if (which == None || done.At(beside) != Tile::Nothing)
				continue;
			done.Put(beside, 0);
			if (const int now = choose(beside, which); now != before.At(beside))
				out.push_back({beside, now});
		}
	}
	return out;
}

} // namespace Engine
