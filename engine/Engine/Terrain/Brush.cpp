#include "Engine/Terrain/Brush.h"

#include "Engine/Core/Parallel.h"
#include "Engine/Terrain/Generate.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <numbers>

namespace Engine
{

namespace
{

float Blend(float from, float to, float share)
{
	return share >= 1 ? to : from + (to - from) * share; // Exactly `to` in the end.
}

// How strong a brush is at each corner or cell of a part of the ground.
struct Weights
{
	ivec2 First{0};
	int Across = 0;
	std::vector<float> Strengths;
	std::vector<float> Shares; // How far along the way the nearest place of it is: 0 to 1. Not of a spray.

	size_t PlaceOf(ivec2 at) const
	{
		return static_cast<size_t>(at.y - First.y) * static_cast<size_t>(Across) + static_cast<size_t>(at.x - First.x);
	}
};

// A line without the points that it does not need: it passes nearer than `tolerance` to where they were. Each place on
// the ground costs more the more points there are, and a way that somebody has drawn can have thousands of them.
std::vector<vec2> WithoutNeedless(const std::vector<vec2>& points, const GroundScale& scale, float tolerance)
{
	const auto isNearAll = [&](size_t from, size_t to)
	{
		const vec2 along = scale.ToMetres(points[to] - points[from]);
		const float squared = glm::dot(along, along);
		for (size_t i = from + 1; i < to; i++)
		{
			const vec2 away = scale.ToMetres(points[i] - points[from]);
			const float share = squared > 0 ? std::clamp(glm::dot(away, along) / squared, 0.0f, 1.0f) : 0;
			if (!(glm::length(away - along * share) <= tolerance))
				return false;
		}
		return true;
	};
	std::vector<vec2> kept{points.front()};
	for (size_t at = 0; at + 1 < points.size();)
	{
		// Ahead in steps twice as long each time, and then back in halves: looking at each point after the other from
		// each would take longer than what it saves.
		size_t next = at + 1, step = 1;
		const auto isGood = [&] { return next + step < points.size() && isNearAll(at, next + step); };
		for (; isGood(); step *= 2)
			next += step;
		for (step /= 2; step > 0; step /= 2)
			if (isGood())
				next += step;
		kept.push_back(points[next]);
		at = next;
	}
	return kept;
}

// The way of a brush on a ground. What it finds out about a corner depends on the corner alone and not on the part it
// is asked with, so blocks that meet there get the same.
class BrushOnGround
{
public:
	// `inside`: where in a cell a place is looked at. 0 for its corner, a half for its middle.
	BrushOnGround(
		const PlacedGround& ground, const GroundScale& scale, const BrushWay& way, bool isSpray, float inside);

	bool IsNothing() const { return m_Pieces.empty(); }
	ivec2 First() const { return m_First; } // It changes nothing beside these.
	ivec2 Last() const { return m_Last; }
	vec2 Start() const { return m_Pieces.front().From; } // In cells.
	vec2 End() const { return m_End; }
	std::optional<Weights> In(ivec2 first, ivec2 last) const; // None: it does not get there.
	double Work() const;                                      // See WorkOf.

private:
	// Of the line from one point to the next, or a point alone.
	struct Piece
	{
		vec2 From{0.0f};  // Cells.
		vec2 Along{0.0f}; // Metres.
		float Squared = 0;
		float Before = 0, Length = 0; // Metres on the way.
	};
	// Which way a place lies from the start of a piece, and how much of the piece lies before the nearest place on it.
	float DistanceTo(const Piece& piece, vec2 place, float& share) const;
	static constexpr int s_Tile = 16; // Pieces are chosen for so many places to a side at a time.
	// How far a place in a rectangle can be from its middle, and a little more because all of this is rounded.
	float ExtentOf(vec2 halfSize) const;
	// Those that can matter between two places in cells.
	std::vector<const Piece*> Choose(const std::vector<const Piece*>& pieces, vec2 low, vec2 high) const;

	const GroundScale& m_Scale;
	const BrushWay& m_Way;
	bool m_IsSpray;
	float m_Inside;
	std::vector<Piece> m_Pieces;
	std::vector<const Piece*> m_All;
	vec2 m_End{0.0f};
	float m_Length = 0;
	ivec2 m_First{0}, m_Last{0};
};

BrushOnGround::BrushOnGround(
	const PlacedGround& ground, const GroundScale& scale, const BrushWay& way, bool isSpray, float inside)
	: m_Scale(scale),
	  m_Way(way),
	  m_IsSpray(isSpray),
	  m_Inside(inside)
{
	std::vector<vec2> points;
	if (way.Radius > 0 && std::isfinite(way.Radius))
		for (const vec3 point : way.Points)
		{
			// What a stroke has raised already must not shift the points that come after it.
			const vec2 cells = isSpray ? scale.CellsAlongUp(point) : scale.CellsAt(point);
			if (std::isfinite(cells.x) && std::isfinite(cells.y))
				points.push_back(cells);
		}
	if (points.empty())
		return;
	vec2 low = points[0], high = points[0];
	for (const vec2 point : points)
	{
		low = glm::min(low, point);
		high = glm::max(high, point);
	}
	// One more, because a place in cells is rounded.
	const vec2 reach = scale.Reach(way.Radius) + 1.0f, size(ground.Cells->Cells());
	m_First = ivec2(glm::clamp(glm::floor(low - reach), vec2(-1), size + 1.0f));
	m_Last = ivec2(glm::clamp(glm::ceil(high + reach), vec2(-1), size + 1.0f));

	// Of the radius. With a soft edge, being off by that much makes the brush stronger or weaker by less than a
	// hundredth.
	constexpr float Tolerance = 0.002f;
	if (!isSpray)
		points = WithoutNeedless(points, scale, way.Radius * Tolerance);
	for (size_t i = 0; i < points.size(); i++)
	{
		Piece piece{.From = points[i]};
		if (!isSpray && i + 1 < points.size())
		{
			piece.Along = scale.ToMetres(points[i + 1] - points[i]);
			piece.Squared = glm::dot(piece.Along, piece.Along);
			piece.Length = std::sqrt(piece.Squared);
			piece.Before = m_Length;
			m_Length += piece.Length;
		}
		else if (!isSpray && i > 0)
			break; // The last point is already the end of a piece.
		m_Pieces.push_back(piece);
	}
	m_End = points.back();
	for (const Piece& piece : m_Pieces)
		m_All.push_back(&piece);
}

float BrushOnGround::DistanceTo(const Piece& piece, vec2 place, float& share) const
{
	const vec2 away = m_Scale.ToMetres(place - piece.From);
	share = piece.Squared > 0 ? std::clamp(glm::dot(away, piece.Along) / piece.Squared, 0.0f, 1.0f) : 0;
	return glm::length(away - piece.Along * share);
}

float BrushOnGround::ExtentOf(vec2 halfSize) const
{
	return 1.01f *
		   std::max(glm::length(m_Scale.ToMetres(halfSize)), glm::length(m_Scale.ToMetres({halfSize.x, -halfSize.y})));
}

std::vector<const BrushOnGround::Piece*> BrushOnGround::Choose(
	const std::vector<const Piece*>& pieces, vec2 low, vec2 high) const
{
	const vec2 middle = (low + high) * 0.5f;
	const float extent = ExtentOf(glm::max(high - low, vec2(1)) * 0.5f);
	std::vector<float> distances;
	distances.reserve(pieces.size());
	float nearest = m_Way.Radius;
	for (const Piece* piece : pieces)
	{
		float share = 0;
		distances.push_back(DistanceTo(*piece, middle, share));
		// Of a line only the nearest piece counts, and it is no farther than this from any place.
		if (!m_IsSpray)
			nearest = std::min(nearest, distances.back() + extent);
	}
	std::vector<const Piece*> chosen;
	for (size_t i = 0; i < pieces.size(); i++)
		if (distances[i] <= nearest + extent)
			chosen.push_back(pieces[i]);
	return chosen;
}

std::optional<Weights> BrushOnGround::In(ivec2 first, ivec2 last) const
{
	const std::vector<const Piece*> pieces = Choose(m_All, vec2(first) + m_Inside, vec2(last) + m_Inside);
	if (pieces.empty())
		return {};
	const ivec2 size = last - first + 1;
	const size_t count = static_cast<size_t>(size.x) * static_cast<size_t>(size.y);
	Weights weights{.First = first, .Across = size.x};
	weights.Strengths.resize(count);
	if (!m_IsSpray)
		weights.Shares.resize(count);
	bool isAny = false;
	for (ivec2 low = first; low.y <= last.y; low.y += s_Tile)
		for (low.x = first.x; low.x <= last.x; low.x += s_Tile)
		{
			const ivec2 high = glm::min(low + s_Tile - 1, last);
			const std::vector<const Piece*> close = Choose(pieces, vec2(low) + m_Inside, vec2(high) + m_Inside);
			if (close.empty())
				continue;
			for (int z = low.y; z <= high.y; z++)
				for (int x = low.x; x <= high.x; x++)
				{
					const vec2 place = vec2(x, z) + m_Inside;
					float strength = 0, share = 0;
					if (m_IsSpray)
					{
						for (const Piece* piece : close)
							strength += m_Way.StrengthAt(DistanceTo(*piece, place, share) / m_Way.Radius);
						strength /= static_cast<float>(m_All.size());
					}
					else
					{
						float nearest = std::numeric_limits<float>::infinity(), along = 0;
						for (const Piece* piece : close)
							if (const float distance = DistanceTo(*piece, place, along); distance < nearest)
							{
								nearest = distance;
								share = piece->Before + piece->Length * along;
							}
						strength = m_Way.StrengthAt(nearest / m_Way.Radius);
						weights.Shares[weights.PlaceOf({x, z})] = m_Length > 0 ? share / m_Length : 0;
					}
					weights.Strengths[weights.PlaceOf({x, z})] = strength;
					isAny = isAny || strength > 0;
				}
		}
	return isAny ? std::optional(std::move(weights)) : std::nullopt;
}

double BrushOnGround::Work() const
{
	const ivec2 size = m_Last - m_First + 1;
	const vec2 cell = m_Scale.CellSize();
	// A piece is chosen for a tile whose middle is an extent beyond the radius away, and then for all of the tile.
	const double all = double(size.x) * size.y, area = double(cell.x) * cell.y,
				 reach = m_Way.Radius + 2.0 * ExtentOf(vec2(s_Tile * 0.5f));
	double sum = 0;
	for (const Piece& piece : m_Pieces)
		sum += std::min(all, (std::numbers::pi * reach + 2.0 * piece.Length) * reach / area);
	return sum;
}

// --- smoothing ---

// So many rows or columns are blurred at a time, side by side in memory, which a processor can do at once.
constexpr size_t s_Lanes = 16;

// The mean over so many corners along a line: whole ones, and a part of the one at each end. Three times one after the
// other is close to the bell curve that leaves no traces of the box, and costs the same however wide it is.
class BoxBlur
{
public:
	explicit BoxBlur(float width)
		: m_Whole(static_cast<size_t>((width - 1) * 0.5f)),
		  m_Part((width - 1) * 0.5 - static_cast<double>(m_Whole)),
		  m_Scale(1.0 / (static_cast<double>(m_Whole) * 2 + 1 + m_Part * 2))
	{
	}
	// It needs to know so many more corners at either end than it gives.
	int Reach() const { return 3 * static_cast<int>(m_Whole + 1); }
	// `count`: how many rows of s_Lanes there are. Those that are left stand at the front.
	void Run(std::vector<double>& rows, size_t count) const
	{
		for (int pass = 0; pass < 3; pass++)
		{
			const size_t across = 2 * (m_Whole + 1);
			std::array<double, s_Lanes> sums{};
			for (size_t row = 1; row < across; row++)
				for (size_t lane = 0; lane < s_Lanes; lane++)
					sums[lane] += rows[row * s_Lanes + lane];
			count -= across;
			for (size_t row = 0; row < count; row++)
			{
				double* const here = rows.data() + row * s_Lanes;
				const double* const end = here + across * s_Lanes;
				for (size_t lane = 0; lane < s_Lanes; lane++)
				{
					const double sum = sums[lane];
					sums[lane] += end[lane] - here[s_Lanes + lane];
					here[lane] = (sum + m_Part * (here[lane] + end[lane])) * m_Scale;
				}
			}
		}
	}

private:
	size_t m_Whole;
	double m_Part, m_Scale;
};

void ForEachStrip(size_t count, const std::function<void(size_t)>& function)
{
	const size_t strips = (count + s_Lanes - 1) / s_Lanes;
	if (strips >= 6)
		ForEachInParallel(strips, function);
	else
		for (size_t strip = 0; strip < strips; strip++)
			function(strip);
}

// Beyond its edge the ground goes on as if it was turned around its last corner, so slopes stay slopes to the end.
template <class Get>
double Beyond(int at, int last, const Get& get)
{
	if (at < 0)
		return 2.0 * get(0) - get(-at);
	if (at > last)
		return 2.0 * get(last) - get(2 * last - at);
	return get(at);
}

// The corners from one to another as they are without bumps that are narrower than so many cells.
class SmoothedHeights
{
public:
	SmoothedHeights(const Ground& ground, ivec2 first, ivec2 last, vec2 width);

	float At(ivec2 corner) const
	{
		return m_Heights[static_cast<size_t>(corner.y - m_First.y) * m_Across +
						 static_cast<size_t>(corner.x - m_First.x)];
	}

private:
	ivec2 m_First;
	size_t m_Across;
	std::vector<float> m_Heights;
};

SmoothedHeights::SmoothedHeights(const Ground& ground, ivec2 first, ivec2 last, vec2 width)
	: m_First(first),
	  m_Across(static_cast<size_t>(last.x - first.x) + 1)
{
	const ivec2 end = ground.Cells();
	// Less than two would do nothing, and with more than half of the ground there would be nothing left to look at.
	width = glm::clamp(width, vec2(2), vec2(end) * 0.5f);
	const BoxBlur alongX(width.x), alongZ(width.y);
	const auto depth = static_cast<size_t>(last.y - first.y) + 1;

	const int rowsFrom = std::max(first.y - alongZ.Reach(), 0), rowsTo = std::min(last.y + alongZ.Reach(), end.y);
	const auto rows = static_cast<size_t>(rowsTo - rowsFrom) + 1;
	std::vector<float> blurred(rows * m_Across);
	ForEachStrip(rows,
		[&](size_t strip)
		{
			const size_t start = strip * s_Lanes, lanes = std::min(s_Lanes, rows - start);
			const size_t count = m_Across + 2 * static_cast<size_t>(alongX.Reach());
			std::vector<double> line(count * s_Lanes);
			for (size_t lane = 0; lane < lanes; lane++)
			{
				const int z = rowsFrom + static_cast<int>(start + lane);
				for (size_t i = 0; i < count; i++)
					line[i * s_Lanes + lane] = Beyond(first.x - alongX.Reach() + static_cast<int>(i), end.x,
						[&](int x) { return static_cast<double>(ground.CornerAt({x, z})); });
			}
			alongX.Run(line, count);
			for (size_t lane = 0; lane < lanes; lane++)
				for (size_t x = 0; x < m_Across; x++)
					blurred[(start + lane) * m_Across + x] = static_cast<float>(line[x * s_Lanes + lane]);
		});

	m_Heights.resize(depth * m_Across);
	ForEachStrip(m_Across,
		[&](size_t strip)
		{
			const size_t start = strip * s_Lanes, lanes = std::min(s_Lanes, m_Across - start);
			const size_t count = depth + 2 * static_cast<size_t>(alongZ.Reach());
			std::vector<double> line(count * s_Lanes);
			for (size_t i = 0; i < count; i++)
				for (size_t lane = 0; lane < lanes; lane++)
					line[i * s_Lanes + lane] = Beyond(first.y - alongZ.Reach() + static_cast<int>(i), end.y,
						[&](int z)
						{
							const auto row = static_cast<size_t>(z - rowsFrom);
							return static_cast<double>(blurred[row * m_Across + start + lane]);
						});
			alongZ.Run(line, count);
			for (size_t z = 0; z < depth; z++)
				for (size_t lane = 0; lane < lanes; lane++)
					m_Heights[z * m_Across + start + lane] = static_cast<float>(line[z * s_Lanes + lane]);
		});
}

// --- layers ---

// How much of a cell a filter lets through. Its edges are soft, or the squares of the cells would be seen.
float ShareOf(const GroundFilter& where, const Ground& ground, const GroundScale& scale, ivec2 cell)
{
	const float h00 = ground.CornerAt(cell), h10 = ground.CornerAt(cell + ivec2(1, 0)),
				h01 = ground.CornerAt(cell + ivec2(0, 1)), h11 = ground.CornerAt(cell + ivec2(1, 1));
	// 1 between the two, and beyond them down to 0 over `edge`.
	const auto between = [](float value, float from, float to, float edge)
	{ return std::clamp(1 - std::max(from - value, value - to) / edge, 0.0f, 1.0f); };

	constexpr float Degrees = 4, Metres = 1;
	const float steepness = scale.Steepness({(h10 - h00 + h11 - h01) * 0.5f, (h01 - h00 + h11 - h10) * 0.5f});
	// What is flat stays without, however little steepness is asked for.
	const float edge =
		where.SlopeFrom > 0 && steepness < where.SlopeFrom ? std::min(Degrees, where.SlopeFrom) : Degrees;
	float share = between(steepness, where.SlopeFrom, where.SlopeTo, edge);
	if (where.HeightFrom || where.HeightTo)
	{
		const float height = scale.InWorld(vec2(cell) + 0.5f, (h00 + h10 + h01 + h11) * 0.25f);
		share *= between(height, where.HeightFrom.value_or(height), where.HeightTo.value_or(height), Metres);
	}
	return share;
}

} // namespace

float BrushWay::StrengthAt(float distance) const
{
	if (!(distance < 1))
		return 0;
	if (distance <= 1 - Falloff)
		return 1;
	const float share = (1 - distance) / Falloff;
	return share * share * (3 - 2 * share);
}

double WorkOf(const PlacedGround& ground, const BrushWay& way)
{
	const GroundScale scale(ground);
	return BrushOnGround(ground, scale, way, way.IsSpray, 0).Work();
}

void Describe(EnumBuilder<TerrainTool>& type)
{
	type.Name("TerrainTool");
	type.Value("Raise", TerrainTool::Raise, "By Amount in meters");
	type.Value("Lower", TerrainTool::Lower, "By Amount in meters");
	type.Value("Smooth", TerrainTool::Smooth, "Removes bumps that are narrower than Scale");
	type.Value("Flatten", TerrainTool::Flatten, "Levels the ground at the Height, as a building site");
	type.Value("Noise", TerrainTool::Noise, "Adds bumps as wide as Scale, up to about Amount meters up and down");
	type.Value("Ramp", TerrainTool::Ramp,
		"An even slope along the points, from the height of the ground at the first to that at the last: for roads");
}

// --- GroundScale ---

GroundScale::GroundScale(const PlacedGround& ground)
	: m_Ground(ground)
{
	const mat4& world = ground.WorldFromCells;
	const vec3 alongX(world[0]), alongZ(world[2]), up(world[1]);
	m_XX = glm::length(alongX);
	const vec3 first = alongX / m_XX;
	m_XZ = glm::dot(alongZ, first);
	const vec3 across = alongZ - first * m_XZ; // The two need not stand upright on each other.
	m_ZZ = glm::length(across);
	m_Origin = {glm::dot(vec3(world[3]), first), glm::dot(vec3(world[3]), across / m_ZZ)};
	// Turned by 90 degrees it is not exactly 0, and dividing by what is left would make spikes of kilometres.
	m_Up = std::abs(up.y) < 1e-4f * glm::length(up) ? 0 : up.y;
	m_HeightPerMetre = (m_Up < 0 ? -1.0f : 1.0f) / glm::length(up);
	m_XUp = alongX.y;
	m_ZUp = alongZ.y;
	m_Base = world[3].y;
	// By less than what could be seen from one end to the other.
	const vec2 size(ground.Cells->Cells());
	m_IsLevel = std::abs(m_XUp) * size.x + std::abs(m_ZUp) * size.y < 1e-3f;
	if (m_IsLevel)
		m_XUp = m_ZUp = 0;
	m_Normals = glm::transpose(mat3(ground.CellsFromWorld));
}

vec2 GroundScale::CellSize() const
{
	return {m_XX, std::sqrt(m_XZ * m_XZ + m_ZZ * m_ZZ)};
}

vec2 GroundScale::Reach(float metres) const
{
	const float lean = m_XZ / m_ZZ;
	return metres * vec2(std::sqrt(1 + lean * lean) / m_XX, 1 / m_ZZ);
}

float GroundScale::Steepness(vec2 slope) const
{
	const vec3 normal = m_Normals * vec3(-slope.x, 1, -slope.y);
	return glm::degrees(std::atan2(glm::length(vec2(normal.x, normal.z)), std::abs(normal.y)));
}

vec2 GroundScale::CellsAlongUp(vec3 world) const
{
	const vec3 at(m_Ground.CellsFromWorld * vec4(world, 1));
	return {at.x, at.z};
}

vec2 GroundScale::CellsAt(vec3 world) const
{
	const vec3 at(m_Ground.CellsFromWorld * vec4(world, 1));
	if (m_IsLevel || IsWall()) // Straight below a place beside a wall there is nothing of it.
		return {at.x, at.z};
	// On a tilted ground it matters how high a place is. What lies on it is there, also under what hangs over it.
	const std::optional<float> height = m_Ground.Cells->HeightAt({at.x, at.z});
	if (height && std::abs(*height - at.y) <= 0.01f)
		return {at.x, at.z};
	if (const std::optional<vec3> place = m_Ground.PlaceAt(world))
	{
		const vec3 below(m_Ground.CellsFromWorld * vec4(*place, 1));
		return {below.x, below.z};
	}
	// Beside it: where it would be if it went on at height 0.
	const vec3 down(m_Ground.CellsFromWorld[1]);
	return down.y == 0 ? vec2(at.x, at.z) : vec2(at.x, at.z) - vec2(down.x, down.z) * (at.y / down.y);
}

// --- brushes ---

Ground Sculpt(const PlacedGround& ground, const SculptStroke& stroke)
{
	const Ground& cells = *ground.Cells;
	const GroundScale scale(ground);
	const bool isRamp = stroke.Tool == TerrainTool::Ramp; // It has no meaning without a line.
	const BrushOnGround brush(ground, scale, stroke.Way, stroke.Way.IsSpray && !isRamp, 0);
	if (brush.IsNothing())
		return cells;

	// `change` gets a corner, its height, how strong the brush is there and how far along the way that is.
	const auto change = [&](const auto& newHeight)
	{
		return cells.WithHeightsByPart(brush.First(), brush.Last(),
			[&](ivec2 first, ivec2 last) -> Ground::NewHeight
			{
				std::optional<Weights> weights = brush.In(first, last);
				if (!weights)
					return {};
				return [&newHeight, weights = std::move(*weights)](ivec2 corner, float height)
				{
					const size_t at = weights.PlaceOf(corner);
					const float strength = weights.Strengths[at];
					return strength > 0
							   ? newHeight(corner, height, strength, weights.Shares.empty() ? 0 : weights.Shares[at])
							   : height;
				};
			});
	};
	const auto worldHeightAt = [&](vec2 place)
	{
		place = glm::clamp(place, vec2(0), vec2(cells.Cells()));
		return scale.InWorld(place, cells.HeightAt(place).value_or(0));
	};
	const float share = std::clamp(stroke.Amount, 0.0f, 1.0f);
	const float width = stroke.Scale > 0 ? stroke.Scale : stroke.Way.Radius * 0.25f;

	switch (stroke.Tool)
	{
	case TerrainTool::Raise:
	case TerrainTool::Lower:
	{
		const float amount = scale.ToHeight(stroke.Tool == TerrainTool::Raise ? stroke.Amount : -stroke.Amount);
		return change([&](ivec2, float height, float strength, float) { return height + amount * strength; });
	}
	case TerrainTool::Smooth:
	{
		const ivec2 first = glm::max(brush.First(), ivec2(0)), last = glm::min(brush.Last(), cells.Cells());
		if (first.x > last.x || first.y > last.y)
			return cells;
		const SmoothedHeights smoothed(cells, first, last, width / scale.CellSize());
		return change([&](ivec2 corner, float height, float strength, float)
			{ return Blend(height, smoothed.At(corner), strength * share); });
	}
	case TerrainTool::Flatten:
	{
		const float wanted = stroke.Height ? *stroke.Height : worldHeightAt(brush.Start());
		return change([&](ivec2 corner, float height, float strength, float)
			{ return Blend(height, scale.FromWorld(vec2(corner), wanted), strength * share); });
	}
	case TerrainTool::Noise:
	{
		const float amount = scale.ToHeight(stroke.Amount);
		const float cell = std::max(scale.CellSize().x, scale.CellSize().y), bumps = std::max(width, cell);
		return change(
			[&](ivec2 corner, float height, float strength, float)
			{
				const vec2 place = scale.FromMiddleOfWorld(vec2(corner)) / bumps;
				return height +
					   amount * strength * BumpsAt(place, static_cast<uint32_t>(stroke.Seed), 2 * cell / bumps);
			});
	}
	case TerrainTool::Ramp:
	{
		const float start = worldHeightAt(brush.Start()), end = worldHeightAt(brush.End());
		return change([&](ivec2 corner, float height, float strength, float along)
			{ return Blend(height, scale.FromWorld(vec2(corner), Blend(start, end, along)), strength * share); });
	}
	}
	return cells;
}

Ground Paint(const PlacedGround& ground, const PaintStroke& stroke)
{
	const Ground& cells = *ground.Cells;
	const GroundScale scale(ground);
	const BrushOnGround brush(ground, scale, stroke.Way, stroke.Way.IsSpray, 0.5f);
	if (brush.IsNothing())
		return cells;
	const float amount = stroke.Erases ? -stroke.Amount : stroke.Amount;
	const bool isEverywhere = stroke.Where == GroundFilter();
	return cells.WithSharesByPart(brush.First(), brush.Last(),
		[&](ivec2 first, ivec2 last) -> Ground::NewShares
		{
			std::optional<Weights> weights = brush.In(first, last);
			if (!weights)
				return {};
			return [&, weights = std::move(*weights)](ivec2 cell, LayerShares shares)
			{
				float strength = weights.Strengths[weights.PlaceOf(cell)];
				if (strength > 0 && !isEverywhere)
					strength *= ShareOf(stroke.Where, cells, scale, cell);
				if (!(strength > 0))
					return shares;
				// Sixteen bits: with more of them a sum of 255 and a bit less than 1 would be rounded up to 256.
				const uint32_t chance = HashCell(cell, static_cast<uint32_t>(stroke.Seed)) >> 16;
				return MixLayer(shares, stroke.Layer, amount * strength, static_cast<float>(chance) / 65536);
			};
		});
}

Ground FillLayer(const PlacedGround& ground, int layer, float amount, const GroundFilter& where)
{
	const Ground& cells = *ground.Cells;
	const GroundScale scale(ground);
	if (where == GroundFilter() && amount >= 1)
	{
		// One block for all of them, as in a new ground.
		LayerShares shares{};
		shares[static_cast<size_t>(layer)] = 255;
		const auto filled =
			std::make_shared<const LayerBlock>(LayerBlock{std::vector<LayerShares>(LayerBlock::Count, shares)});
		std::vector<Ground::LayersPointer> layers = cells.LayerBlocks();
		for (Ground::LayersPointer& block : layers)
			if (block->Shares != filled->Shares)
				block = filled;
		return Ground(cells.Blocks(), cells.HeightBlocks(), std::move(layers)).WithOrigin(cells.Origin());
	}
	return cells.WithShares(ivec2(0), cells.Cells() - 1, [&](ivec2 cell, LayerShares shares)
		{ return MixLayer(shares, layer, amount * ShareOf(where, cells, scale, cell)); });
}

// --- all of it ---

Ground Level(const PlacedGround& ground, float height)
{
	const Ground& cells = *ground.Cells;
	const GroundScale scale(ground);
	const float level = scale.FromWorld(vec2(0), height);
	if (!scale.IsLevel() || !std::isfinite(level))
		return cells.WithHeights(
			ivec2(0), cells.Cells(), [&](ivec2 corner, float) { return scale.FromWorld(vec2(corner), height); });
	const auto flat = std::make_shared<const HeightBlock>(std::clamp(level, -Ground::Farthest, Ground::Farthest));
	std::vector<Ground::HeightsPointer> heights = cells.HeightBlocks();
	for (Ground::HeightsPointer& block : heights)
		if (block->Whole() != flat->Whole())
			block = flat;
	return Ground(cells.Blocks(), std::move(heights), cells.LayerBlocks()).WithOrigin(cells.Origin());
}

Ground SmoothAll(const PlacedGround& ground, float scale)
{
	const Ground& cells = *ground.Cells;
	if (!(scale > 0))
		return cells;
	const SmoothedHeights smoothed(cells, ivec2(0), cells.Cells(), scale / GroundScale(ground).CellSize());
	return cells.WithHeights(ivec2(0), cells.Cells(), [&](ivec2 corner, float) { return smoothed.At(corner); });
}

} // namespace Engine
