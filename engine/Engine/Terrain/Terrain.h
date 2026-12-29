#pragma once
// Ground to stand on: hills and valleys as wide as a level. What makes it up is an asset, a Ground, because it is
// large; the component says how wide its cells are and what its layers look like.
#include "Engine/Assets/Asset.h"
#include "Engine/Reflect/Type.h"
#include "Engine/Terrain/Ground.h"

namespace Engine
{

struct TerrainLayer
{
	AssetId Material;
	vec3 Color{0.5f};
	float Roughness = 0.9f;
	float Size = 4;
	float Friction = 0.6f;

	bool operator==(const TerrainLayer&) const = default;
};
void Describe(StructBuilder<TerrainLayer>& type);

struct Terrain
{
	AssetId TerrainData;
	float Spacing = 1;
	float Detail = 1;
	// Four of their own and no list: what is painted knows them by their number.
	TerrainLayer Layer1{.Color = {0.13f, 0.2f, 0.05f}};
	TerrainLayer Layer2{.Color = {0.21f, 0.2f, 0.19f}, .Friction = 0.8f};
	TerrainLayer Layer3{.Color = {0.16f, 0.1f, 0.055f}};
	TerrainLayer Layer4{.Color = {0.5f, 0.4f, 0.25f}, .Friction = 0.5f};

	// What scripts have made of it while a game is played. Null: nothing. Not saved.
	std::shared_ptr<const Ground> Dug;

	const TerrainLayer& Layer(int number) const // From 0.
	{
		return number == 0 ? Layer1 : number == 1 ? Layer2 : number == 2 ? Layer3 : Layer4;
	}
};
void Describe(StructBuilder<Terrain>& type);

// The grounds that somebody has asked for, held for as long as they are assets: reading a large one takes a moment, and
// whoever has made something of its blocks shall find the same ones again. One that cannot be read is said so once.
// There is one book for each AssetView. That of the AssetDatabase has what the editor has changed.
class GroundBook
{
public:
	static constexpr const char* s_KeptName = "Grounds";
	explicit GroundBook(AssetView& assets)
		: m_Assets(assets)
	{
	}

	Result<std::shared_ptr<const Ground>> Load(AssetId id);
	// Null: there is none, or it cannot be read. Never one without cells.
	std::shared_ptr<const Ground> Find(AssetId id);
	// The same without reading anything. Null: nobody has asked for it yet.
	std::shared_ptr<const Ground> Held(AssetId id) const;
	// The editor has changed it: from now on it is this one. Until its file is changed by somebody else.
	void Put(AssetId id, std::shared_ptr<const Ground> ground);
	// Grounds that are no assets any more, or whose file is another one now. Whoever asks for one does that as well.
	void DropWhatIsGone();

private:
	struct Entry
	{
		uint32_t Version = 0;  // Of the asset,
		uint64_t Revision = 0; // and of all assets when it could not be read.
		std::shared_ptr<const Ground> Loaded;
		Error Problem;
	};
	// What replaces it, so that both change together: the editor puts a changed ground only where it belongs. None if
	// nothing does, or if somebody has put a ground here for this one.
	AssetId ShownInstead(AssetId id) const;

	AssetView& m_Assets;
	std::unordered_map<AssetId, Entry> m_Entries;
	uint64_t m_SeenAssets = 0;
};

// What a terrain consists of just now: null if there is nothing.
std::shared_ptr<const Ground> GroundOf(const Terrain& terrain, AssetView& assets);

// A ground where it lies in the world: around its entity, which stands at Ground::Origin.
struct PlacedGround
{
	std::shared_ptr<const Ground> Cells; // Never null, never empty.
	mat4 WorldFromCells{1.0f};           // x and z in cells and y in metres, to the world.
	mat4 CellsFromWorld{1.0f};

	// Whoever asks for a whole terrain asks for its very edge, which rounding may put beside it. By so many cells it
	// may.
	static constexpr float EdgeSlack = 0.01f;
	// The place on the ground straight below or above one in the world. None: it is not over it.
	std::optional<vec3> PlaceAt(vec3 world) const;
	// Which way is up from the ground there, of length 1.
	std::optional<vec3> NormalAt(vec3 world) const;
	// The same for a place that lies on the ground, as that of a hit. Where it is tilted another place may lie above
	// it.
	vec3 NormalOn(vec3 place) const;
	// Where a ray in the world comes down to it. Place is in the world as well.
	std::optional<GroundHit> CastRay(const Ray& ray, float farthest = std::numeric_limits<float>::infinity()) const;
	// The layers there, and the strongest of them, from 0.
	std::optional<LayerShares> SharesAt(vec3 world) const;
	Bounds Box() const; // In the world.
};
mat4 WorldFromCells(const Terrain& terrain, const Ground& ground, const mat4& worldFromEntity);
std::optional<PlacedGround> PlaceGround(const Terrain& terrain, AssetView& assets, const mat4& worldFromEntity);
int StrongestLayer(LayerShares shares); // The first of those that are as strong.

} // namespace Engine
