#pragma once
// Which tile of an auto tile goes into which cell of a map. A map holds plain tiles and nothing else: what a cell
// belongs to follows from the frame that is in it, by the auto tiles of the sheet. So every map with that sheet knows
// its edges, also one that was painted before there were any rules.
#include "Engine/Assets/SpriteSheet.h"
#include "Engine/Render/SpriteComponents.h"

#include <span>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Engine
{

using CellTile = std::pair<ivec2, int>; // A cell, and the number of the tile that goes there.

// The cells around one, in the order of TileSide.
inline constexpr ivec2 s_CellsAround[8] = {{-1, 1}, {0, 1}, {1, 1}, {-1, 0}, {1, 0}, {-1, -1}, {0, -1}, {1, -1}};

class AutoTileRules
{
public:
	AutoTileRules() = default;
	explicit AutoTileRules(const SpriteSheet& sheet);

	static constexpr int None = -1;
	bool IsEmpty() const { return m_Sets.empty(); }
	int Find(std::string_view name) const; // Its place in the sheet, or None.
	const std::string& NameOf(int autoTile) const { return m_Sets[static_cast<size_t>(autoTile)].Name; }
	bool HasTiles(int autoTile) const { return !m_Sets[static_cast<size_t>(autoTile)].Rules.empty(); }
	int Of(int tile) const; // The one that a tile of a map belongs to, or None.
	// In place of a tile's number, for Choose: whichever tile of it fits there. No map ever holds one.
	static constexpr int Choice(int autoTile) { return Tile::Nothing - 1 - autoTile; }

	// What has to be put into the map so that all of `put` is there and every edge is right: real tiles only, each cell
	// once. Where an auto tile comes or goes, those beside it choose again. A tile that is named by its own number is
	// put as it is and changes nothing beside it, or nobody could arrange tiles by hand.
	std::vector<CellTile> Choose(const TileMap& map, std::span<const CellTile> put) const;

private:
	struct Rule
	{
		int Frame = 0;
		uint8_t Sides = 0;
		int Against = None;
		float Weight = 1;
	};
	struct Set
	{
		std::string Name;
		std::vector<Rule> Rules;
		bool IsChosen = false;   // Any of them has a Weight. Without one there would be nothing to choose from.
		std::vector<bool> Joins; // By the others' places, itself among them.
	};
	static constexpr int Unseen = -2;
	struct Place // What a cell of an auto tile has around it.
	{
		uint8_t Sides = 0;
		int Others[8] = {None, None, None, None, None, None, None, None};
	};

	static int CostOf(const Rule& rule, const Place& place);
	// Of its rules. More than one: variants. None that are only put by hand, unless it has no others.
	std::vector<int> Fitting(const Set& set, const Place& place) const;

	std::vector<Set> m_Sets;
	std::unordered_map<int, std::pair<int, int>> m_Owners; // By the frame: the set, and which of its rules.
};

} // namespace Engine
