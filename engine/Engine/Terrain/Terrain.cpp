#include "Engine/Terrain/Terrain.h"

#include "Engine/Core/Log.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace Engine
{

void Describe(StructBuilder<TerrainLayer>& type)
{
	type.Name("TerrainLayer").Note("The look of the ground where this layer is painted");
	type.Field("Material", &TerrainLayer::Material,
		{.Note = "It is projected onto the ground from above. Without one the layer has a single color. The "
				 "material's Shader, Mode, IsUnlit and Emission are ignored",
			.AssetKind = "Material"});
	type.Field("Color", &TerrainLayer::Color, {.Note = "Used without a Material", .Min = 0, .Max = 1, .IsColor = true});
	type.Field("Roughness", &TerrainLayer::Roughness,
		{.Note = "Used without a Material. 0: smooth like a mirror. 1: matte", .Min = 0, .Max = 1});
	type.Field("Size", &TerrainLayer::Size,
		{.Note = "The size of one repetition of the Material's textures", .Unit = "m", .Min = 0.01, .Max = 10000});
	type.Field("Friction", &TerrainLayer::Friction,
		{.Note = "For objects that stand or roll on it, if it has a Collider with the shape Terrain",
			.Min = 0,
			.Max = 10});
}

void Describe(StructBuilder<Terrain>& type)
{
	type.Name("Terrain").Note("A landscape with hills and valleys, painted with four layers. Its entity is at height "
							  "0, and at the center until Terrain.Resize adds more to one side than to the other. "
							  "Terrain.Create creates one with its ground, Terrain.Sculpt and Terrain.Paint change it");
	type.Field("TerrainData", &Terrain::TerrainData,
		{.Note = "The heights and painted layers: a .terrain file. Two terrains with the same file change together",
			.AssetKind = "Terrain",
			.FormerName = "Ground"});
	type.Field("Spacing", &Terrain::Spacing,
		{.Note = "The width of a cell. Smaller cells give finer detail on a smaller terrain",
			.Unit = "m",
			.Min = 0.05,
			.Max = 100});
	type.Field("Detail", &Terrain::Detail,
		{.Note = "The distance up to which it is drawn in full detail. Twice as much costs about four times as much",
			.Min = 0.75,
			.Max = 4});
	type.Field("Layer1", &Terrain::Layer1, {.Note = "The layer that covers a new terrain everywhere"});
	type.Field("Layer2", &Terrain::Layer2);
	type.Field("Layer3", &Terrain::Layer3);
	type.Field("Layer4", &Terrain::Layer4);
}

Result<std::shared_ptr<const Ground>> GroundBook::Load(AssetId id)
{
	DropWhatIsGone();
	const AssetEntry* asset = m_Assets.Find(id);
	if (!asset || asset->Kind != Ground::s_AssetKind)
	{
		m_Entries.erase(id);
		const Result<std::shared_ptr<const Ground>> none = m_Assets.Load<Ground>(id); // It says best what is wrong.
		return none ? Result<std::shared_ptr<const Ground>>(Error{"is not a terrain"}) : none.GetError();
	}
	if (const AssetId other = ShownInstead(id))
		return Load(other);
	Entry& entry = m_Entries[id];
	if (entry.Version == asset->Version)
	{
		if (entry.Loaded)
			return entry.Loaded;
		if (entry.Revision == m_Assets.Revision())
			return entry.Problem;
	}
	const bool isNews = entry.Version != asset->Version;
	entry = {.Version = asset->Version, .Revision = m_Assets.Revision()};
	Result<std::shared_ptr<const Ground>> loaded = m_Assets.Load<Ground>(id);
	if (loaded && *loaded)
	{
		entry.Loaded = loaded.Take();
		return entry.Loaded;
	}
	// Whoever gives out assets for small pictures leaves out what is large.
	entry.Problem = loaded ? Error{"is not completely available"} : loaded.GetError();
	if (isNews && !loaded)
		Log::Error("Terrain", "{}", entry.Problem.Describe());
	return entry.Problem;
}

std::shared_ptr<const Ground> GroundBook::Find(AssetId id)
{
	if (!id)
		return nullptr;
	const Result<std::shared_ptr<const Ground>> ground = Load(id);
	return ground && !(*ground)->IsEmpty() ? *ground : nullptr;
}

AssetId GroundBook::ShownInstead(AssetId id) const
{
	const AssetEntry* const asset = m_Assets.Find(id);
	if (!asset || !asset->ReplacedBy || !m_Assets.Find(asset->ReplacedBy))
		return {};
	const auto own = m_Entries.find(id);
	return own != m_Entries.end() && own->second.Version == asset->Version ? AssetId() : asset->ReplacedBy;
}

std::shared_ptr<const Ground> GroundBook::Held(AssetId id) const
{
	if (const AssetId other = ShownInstead(id))
		return Held(other);
	const AssetEntry* asset = m_Assets.Find(id);
	const auto found = m_Entries.find(id);
	return asset && found != m_Entries.end() && found->second.Version == asset->Version ? found->second.Loaded
																						: nullptr;
}

void GroundBook::DropWhatIsGone()
{
	if (std::exchange(m_SeenAssets, m_Assets.Revision()) == m_Assets.Revision())
		return;
	std::erase_if(m_Entries,
		[this](const auto& entry)
		{
			const AssetEntry* asset = m_Assets.Find(entry.first);
			return !asset || (asset->Version != entry.second.Version && entry.second.Loaded);
		});
}

void GroundBook::Put(AssetId id, std::shared_ptr<const Ground> ground)
{
	const AssetEntry* asset = m_Assets.Find(id);
	if (asset)
		m_Entries[id] = {.Version = asset->Version, .Loaded = std::move(ground)};
}

std::shared_ptr<const Ground> GroundOf(const Terrain& terrain, AssetView& assets)
{
	return terrain.Dug ? terrain.Dug : assets.Kept<GroundBook>().Find(terrain.TerrainData);
}

mat4 WorldFromCells(const Terrain& terrain, const Ground& ground, const mat4& worldFromEntity)
{
	const vec2 origin(ground.Origin());
	const float spacing = terrain.Spacing;
	return MultiplyPlaces(worldFromEntity, mat4(vec4(spacing, 0, 0, 0), vec4(0, 1, 0, 0), vec4(0, 0, spacing, 0),
											   vec4(-origin.x * spacing, 0, -origin.y * spacing, 1)));
}

std::optional<PlacedGround> PlaceGround(const Terrain& terrain, AssetView& assets, const mat4& worldFromEntity)
{
	std::shared_ptr<const Ground> ground = GroundOf(terrain, assets);
	if (!ground)
		return {};
	const mat4 world = WorldFromCells(terrain, *ground, worldFromEntity);
	const float size = glm::determinant(mat3(world));
	if (!std::isfinite(size) || size == 0) // It is flattened to nothing.
		return {};
	return PlacedGround{std::move(ground), world, glm::inverse(world)};
}

std::optional<GroundHit> PlacedGround::CastRay(const Ray& ray, float farthest) const
{
	std::optional<GroundHit> hit = Cells->CastRay(Transformed(ray, CellsFromWorld), farthest);
	if (hit)
		hit->Place = ray.From + ray.Direction * hit->Distance;
	return hit;
}

std::optional<vec3> PlacedGround::PlaceAt(vec3 world) const
{
	const vec3 up(CellsFromWorld[1]); // What up in the world is on the ground.
	if (up.x == 0 && up.z == 0)
	{
		const vec3 there(CellsFromWorld * vec4(world, 1));
		const vec2 at = glm::clamp(vec2(there.x, there.z), vec2(0), vec2(Cells->Cells()));
		if (glm::any(glm::greaterThan(glm::abs(vec2(there.x, there.z) - at), vec2(EdgeSlack))))
			return {};
		const std::optional<float> height = Cells->HeightAt(at);
		return height ? std::optional(vec3(WorldFromCells * vec4(at.x, *height, at.y, 1))) : std::nullopt;
	}
	// It is tilted: from the side that it is seen from, down through it.
	const Bounds box = Box();
	const bool isUpright = up.y > 0;
	const auto cast = [&](vec2 at)
	{ return CastRay({{at.x, isUpright ? box.Max.y + 1 : box.Min.y - 1, at.y}, vec3(0, isUpright ? -1 : 1, 0)}); };
	const vec2 at(world.x, world.z);
	std::optional<GroundHit> hit = cast(at);
	if (const vec2 inwards = vec2(box.Center().x, box.Center().z) - at; !hit && inwards != vec2(0))
	{
		const float cell = std::min(glm::length(vec3(WorldFromCells[0])), glm::length(vec3(WorldFromCells[2])));
		hit = cast(at + glm::normalize(inwards) * (EdgeSlack * cell));
	}
	return hit ? std::optional(hit->Place) : std::nullopt;
}

std::optional<vec3> PlacedGround::NormalAt(vec3 world) const
{
	const std::optional<vec3> place = PlaceAt(world);
	return place ? std::optional(NormalOn(*place)) : std::nullopt;
}

vec3 PlacedGround::NormalOn(vec3 place) const
{
	const vec3 at(CellsFromWorld * vec4(place, 1));
	const vec2 slope = Cells->SlopeAt(glm::clamp(vec2(at.x, at.z), vec2(0), vec2(Cells->Cells()))).value_or(vec2(0));
	return glm::normalize(glm::transpose(mat3(CellsFromWorld)) * vec3(-slope.x, 1, -slope.y));
}

std::optional<LayerShares> PlacedGround::SharesAt(vec3 world) const
{
	const std::optional<vec3> place = PlaceAt(world);
	if (!place)
		return {};
	const vec3 at(CellsFromWorld * vec4(*place, 1));
	return Cells->SharesIn(ivec2(glm::floor(vec2(at.x, at.z))));
}

Bounds PlacedGround::Box() const
{
	const HeightSpan span = Cells->Whole();
	const vec2 size(Cells->Cells());
	return Transformed(Bounds{{0, span.Lowest, 0}, {size.x, span.Highest, size.y}}, WorldFromCells);
}

int StrongestLayer(LayerShares shares)
{
	return static_cast<int>(std::ranges::max_element(shares) - shares.begin());
}

} // namespace Engine
