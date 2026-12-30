#include "Editor/Window/AssetPictures.h"

#include "Editor/View/SceneShapes.h"
#include "Editor/Window/InterfaceRenderer.h"
#include "Editor/Window/OwnPicture.h"
#include "Editor/Window/PanelPictures.h"
#include "Engine/Animation/Animator.h"
#include "Engine/Assets/BuiltIn.h"
#include "Engine/Assets/Material.h"
#include "Engine/Assets/Mesh.h"
#include "Engine/Assets/Model.h"
#include "Engine/Assets/Texture.h"
#include "Engine/Core/Log.h"
#include "Engine/Interface/Font.h"
#include "Engine/Render/Mips.h"
#include "Engine/Render/PlaceModel.h"
#include "Engine/ShaderGraph/ShaderWriter.h"
#include "Engine/Terrain/Terrain.h"
#include "Engine/World/Transform.h"
#include "Engine/World/World.h"
#include "Shaders/ShrinkAverageMain.h"
#include "Shaders/ShrinkCornerMain.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_set>

namespace Engine::Editor::Ui
{

namespace
{

constexpr int s_MostAtOnce = 2;      // Pictures between two of the window. One that has to be drawn counts for two.
constexpr int s_MostWaiting = 8;     // Whose assets are being read, so that those do not pile up.
constexpr size_t s_MostKept = 256;   // Pictures, or as many as can be seen at a time: 350 kB each.
constexpr double s_Between = 0.02;   // Seconds until the window looks for the next ones, if nothing else moves in it.
constexpr double s_UntilQuiet = 0.5; // And whether a terrain is still being worked on.
constexpr auto s_UntilRoom = std::chrono::seconds(2); // And whether the graphics card has room again.
constexpr uintmax_t s_LargestPrefab = 2 << 20;        // With all that are in it. The window waits while one is read.
constexpr uint64_t s_LooksKept = 100; // Pictures of the window: whoever changes a colour changes it further.
constexpr uint32_t s_Mips = 6;        // Down to 8 pixels: in lists they are that small.

constexpr float s_FieldOfView = 26;
constexpr float s_RoomAround = 1.1f;

struct ShrinkPush // As in Shrink.hlsl.
{
	vec2 PixelSize;
};

bool IsFlat(const std::string& kind)
{
	return kind == Texture::s_AssetKind || kind == Font::s_AssetKind || kind == Ground::s_AssetKind;
}

bool IsSurface(const std::string& kind)
{
	return kind == Material::s_AssetKind || kind == ShaderGraph::s_AssetKind;
}

uint32_t VersionOf(const AssetDatabase& assets, AssetId id) // 0: it is missing.
{
	const AssetEntry* asset = assets.Find(id);
	return asset ? asset->Version : 0;
}

template <class T>
void AddNamed(const T& value, std::vector<AssetId>& named)
{
	static_cast<void>(CheckAssets(TypeOf<T>(), &value,
		[&](AssetId id, const std::string&)
		{
			named.push_back(id);
			return Result<void>();
		},
		{}));
}

std::vector<AssetId> NamedIn(const World& world) // By what can be seen of it.
{
	std::vector<AssetId> named;
	world.Each<MeshRenderer>([&](Entity, const MeshRenderer& renderer) { AddNamed(renderer, named); });
	world.Each<SpriteRenderer>([&](Entity, const SpriteRenderer& sprite) { AddNamed(sprite, named); });
	world.Each<TileMap>([&](Entity, const TileMap& map) { named.push_back(map.Texture); });
	world.Each<Terrain>(
		[&](Entity, const Terrain& terrain)
		{
			for (int i = 0; i < Ground::Layers; i++) // Only GroundBook may load its ground.
				named.push_back(terrain.Layer(i).Material);
		});
	world.Each<Animator>([&](Entity, const Animator& animator) { named.push_back(animator.Skeleton); });
	world.Each<Terrain>([&](Entity, const Terrain& terrain) { AddNamed(terrain, named); });
	return named;
}

RenderCamera EyeAt(vec2 offset, float distance, PreviewAngles view = {}) // From slightly above at three quarters.
{
	RenderCamera eye;
	eye.Rotation = FromEulerDegrees({view.Pitch, view.Yaw, 0});
	eye.Lens.FieldOfView = s_FieldOfView;
	eye.Position = eye.Rotation * vec3(offset, distance);
	eye.Lens.Near = std::max(distance - 1.5f, 0.05f);
	return eye;
}

RenderCamera EyeOnBall(float radius, PreviewAngles view)
{
	return EyeAt(vec2(0), s_RoomAround * radius / std::sin(glm::radians(s_FieldOfView) / 2), view);
}

// As close as all corners of a box around the origin allow.
RenderCamera EyeOn(vec3 half)
{
	const quat turned = EyeAt(vec2(0), 1).Rotation;
	const float slope = std::tan(glm::radians(s_FieldOfView) / 2) / s_RoomAround;
	// How far the edges of the picture, which run apart by the slope, have to be out at the origin: at the right and
	// above, and at the left and below.
	vec2 most(0), least(0);
	for (int i = 0; i < 8; i++)
	{
		const vec3 corner = glm::conjugate(turned) * (half * vec3(i & 1 ? 1 : -1, i & 2 ? 1 : -1, i & 4 ? 1 : -1));
		most = glm::max(most, vec2(corner) + slope * corner.z);
		least = glm::max(least, slope * corner.z - vec2(corner));
	}
	const vec2 reach = (most + least) / (2 * slope);
	return EyeAt((most - least) / 2.0f, std::max(reach.x, reach.y));
}

nvrhi::TextureDesc DescOf(uvec2 size, uint32_t mips)
{
	return nvrhi::TextureDesc()
		.setDebugName("Picture of an asset")
		.setWidth(size.x)
		.setHeight(size.y)
		.setMipLevels(mips)
		.setFormat(nvrhi::Format::RGBA8_UNORM) // In the screen's numbers, as the interface is mixed.
		.enableAutomaticStateTracking(nvrhi::ResourceStates::ShaderResource);
}

nvrhi::TextureHandle Copied(const Image& image, nvrhi::ICommandList* commands)
{
	const std::vector<Image> mips = MakeMips(image, TextureUse::Color);
	const nvrhi::TextureHandle texture = commands->getDevice()->createTexture(
		DescOf({image.Width, image.Height}, static_cast<uint32_t>(mips.size()) + 1));
	for (uint32_t mip = 0; texture && mip <= mips.size(); mip++)
	{
		const Image& level = mip == 0 ? image : mips[mip - 1];
		commands->writeTexture(texture, 0, mip, level.Pixels.data(), size_t(level.Width) * 4);
	}
	return texture;
}

} // namespace

AssetPictures::AssetPictures(Workspace& workspace)
	: m_Workspace(workspace),
	  m_Shelf(workspace.Edited.Assets())
{
}

// --- while the interface is made ---

bool AssetPictures::IsGameRunning() const
{
	return m_Workspace.IsPlaying() && !m_Workspace.Edited.IsPaused();
}

bool AssetPictures::AreSame(const std::vector<Use>& uses) const
{
	return std::ranges::all_of(
		uses, [&](const Use& use) { return VersionOf(m_Workspace.Edited.Assets(), use.Asset) == use.Version; });
}

bool AssetPictures::IsFresh(Entry& entry)
{
	const AssetDatabase& assets = m_Workspace.Edited.Assets();
	if (entry.IsDone && entry.SeenAssets != assets.Revision())
	{
		entry.SeenAssets = assets.Revision();
		entry.IsDone = AreSame(entry.Uses) && AreSame(entry.Prefabs);
	}
	if (std::ranges::any_of(entry.TooLarge, [&](AssetId id) { return assets.WasRead(id); }))
		entry.IsDone = false;
	return entry.IsDone;
}

// Not while somebody works on it: it would be made anew all the time.
void AssetPictures::WatchGrounds(Entry& entry)
{
	const GroundBook& book = m_Workspace.Edited.Assets().Kept<GroundBook>();
	const auto isOld = [&](const std::pair<AssetId, std::weak_ptr<const void>>& used)
	{
		const std::shared_ptr<const void> newest = book.Held(used.first);
		return newest && used.second.lock() != newest;
	};
	if (!entry.IsDone || std::ranges::none_of(entry.Grounds, isOld))
		return;
	if (m_Workspace.Edited.HasUnsavedGrounds())
		m_Workspace.DrawAgainIn(s_UntilQuiet);
	else
		entry.IsDone = false;
}

AssetPicture AssetPictures::Find(AssetId id, std::optional<PreviewAngles> preview)
{
	const AssetEntry* asset = m_Workspace.Edited.Assets().Find(id);
	if (!m_Workspace.Frame.HasCard || !asset || !asset->Problem.empty())
		return {};
	const PluginThumbnail* painter = m_Workspace.Edited.ForWindow().ThumbnailFor(asset->Kind);
	if (!painter && !WindowRegistry::HasOwnThumbnail(asset->Kind))
		return {};
	// The sphere starts at its thumbnail. Meshes have their own lighting and framing even at the starting angle.
	const bool separate = preview && (!IsSurface(asset->Kind) || *preview != PreviewAngles{});
	if (separate && std::exchange(m_PreviewId, id) != id)
		m_Preview = {};
	Entry& entry = separate ? m_Preview : m_Entries[id];
	entry.LastSeen = m_Now;
	if (preview)
	{
		entry.LastPreview = m_Now;
		if (separate && entry.View != preview)
		{
			entry.View = preview;
			entry.IsDone = false;
		}
		if (!entry.TooLarge.empty())
			entry.IsDone = false;
	}
	entry.IsDone &= entry.Painter == (painter ? painter->Number : 0);
	WatchGrounds(entry);
	const double wait = std::chrono::duration<double>(entry.NotBefore - std::chrono::steady_clock::now()).count();
	if (!IsFresh(entry) && wait > 0)
		m_Workspace.DrawAgainIn(wait);
	else if (!entry.IsDone && std::exchange(entry.LastWish, m_Now) != m_Now)
	{
		if (separate) // Keep up with the mouse even when many thumbnails are waiting.
			m_Wishes.insert(m_Wishes.begin(), Wish{id, true});
		else
			m_Wishes.push_back({id});
		if (!IsGameRunning())
			m_Workspace.DrawAgainIn(s_Between);
	}
	return entry.Texture ? AssetPicture{IdOf(entry.Texture), entry.Shape, entry.HasGround} : AssetPicture{};
}

// --- between two pictures of the window ---

void AssetPictures::Draw(nvrhi::ICommandList* commands)
{
	m_Before.clear();
	m_Now++;
	m_HasMore = false;
	m_Shelf.Take();
	const std::vector<Wish> wishes = std::exchange(m_Wishes, {});
	int room = s_MostAtOnce, waiting = 0;
	bool hasFinished = false;
	if (!IsGameRunning()) // Which has the card for itself.
		for (const Wish& wish : wishes)
		{
			m_HasMore |= room <= 0;
			if (room <= 0 || waiting == s_MostWaiting)
				break;
			const Outcome outcome = Make(wish.Id, wish.IsPreview ? m_Preview : m_Entries[wish.Id], commands);
			waiting += outcome == Outcome::Waits ? 1 : 0;
			m_HasMore |= outcome == Outcome::Waits || outcome == Outcome::Read;
			hasFinished |= outcome != Outcome::Waits && outcome != Outcome::Read;
			const bool isMuch = outcome == Outcome::Drawn || outcome == Outcome::Read || outcome == Outcome::NoRoom;
			room -= outcome == Outcome::Copied ? 1 : isMuch ? 2 : 0;
		}
	m_Shelf.Read();
	if (hasFinished || !m_HasMore) // Not sooner: what was read for one that still waits would be gone again.
		m_Shelf.Tidy();
	if (!m_HasMore && m_LastLook != 0 && m_Now > m_LastLook + s_LooksKept)
	{
		m_Workspace.Edited.Prefabs().ForgetLooks();
		m_LastLook = 0;
	}
	LetGo();
}

// Looks which prefabs are in it before the session makes anything of them. What is made is not kept here: it may hold
// what only a plugin can take apart, and the session lets go of that in time.
void AssetPictures::ReadPrefab(AssetId id, Entry& entry)
{
	AssetDatabase& assets = m_Workspace.Edited.Assets();
	const Log::Silence silence;
	std::vector<std::shared_ptr<const Prefab>> texts; // Held until the end, so that none is read twice.
	uintmax_t size = 0;
	entry.Prefabs.clear();
	entry.IsLargePrefab = false;
	for (std::vector<AssetId> open = {id}; !open.empty();)
	{
		const AssetId next = open.back();
		open.pop_back();
		if (std::ranges::find(entry.Prefabs, next, &Use::Asset) != entry.Prefabs.end())
			continue;
		entry.Prefabs.push_back({next, VersionOf(assets, next)});
		size += assets.SizeOf(next);
		entry.IsLargePrefab = size > s_LargestPrefab;
		if (entry.IsLargePrefab)
			return;
		const Result<std::shared_ptr<const Prefab>> text = assets.Load<Prefab>(next);
		if (!text)
			continue;
		texts.push_back(*text);
		if ((*text)->Entities.IsArray())
			for (const Json& entity : (*text)->Entities.AsArray())
				if (const Json* inner = entity.IsObject() ? entity.Find("prefab") : nullptr; inner && inner->IsString())
					open.push_back(AssetId::Parse(inner->AsString()).value_or(AssetId()));
	}
	m_LastLook = m_Now;
	static_cast<void>(m_Workspace.Edited.Prefabs().Look(id));
}

// Whether all that these need is there or known to be missing, and what they are made of too. If not it is asked for.
bool AssetPictures::HasAll(Entry& entry, std::vector<AssetId> assets)
{
	Session& session = m_Workspace.Edited;
	std::unordered_set<AssetId> seen;
	bool hasAll = true;
	while (!assets.empty())
	{
		const AssetId id = assets.back();
		assets.pop_back();
		if (!id || !seen.insert(id).second)
			continue;
		const AssetEntry* asset = session.Assets().Find(id);
		entry.Uses.push_back({id, asset ? asset->Version : 0});
		if (!m_Shelf.Has(id, entry.LastPreview == entry.LastWish))
			hasAll = false;
		else if (m_Shelf.IsTooLarge(id))
			entry.TooLarge.push_back(id);
		else if (!asset)
			continue;
		else if (asset->Kind == Ground::s_AssetKind)
		{
			entry.Grounds.emplace_back(id, m_Shelf.GroundOf(id));
			const auto ground = m_Shelf.Load<Ground>(id);
			entry.LacksGround |= ground && !*ground;
		}
		else if (asset->Kind == Model::s_AssetKind)
		{
			if (const auto model = m_Shelf.Load<Model>(id))
			{
				assets.push_back((*model)->Skeleton);
				for (const ModelNode& node : (*model)->Nodes)
					assets.push_back(node.Mesh);
			}
		}
		else if (asset->Kind == Mesh::s_AssetKind)
		{
			if (const auto mesh = m_Shelf.Load<Mesh>(id))
				for (const MeshPart& part : (*mesh)->Parts)
					assets.push_back(part.Material);
		}
		else if (asset->Kind == Material::s_AssetKind)
		{
			if (const auto material = m_Shelf.Load<Material>(id))
				AddNamed(**material, assets);
		}
		else if (asset->Kind == ShaderGraph::s_AssetKind)
		{
			if (const auto graph = m_Shelf.Load<ShaderGraph>(id))
			{
				AddNamed(**graph, assets);
				hasAll &= session.Shaders().Find(id, WriteShader(**graph)).Is != CompiledShaders::State::Making;
			}
		}
	}
	return hasAll;
}

AssetPictures::Outcome AssetPictures::Make(AssetId id, Entry& entry, nvrhi::ICommandList* commands)
{
	const AssetDatabase& assets = m_Workspace.Edited.Assets();
	const AssetEntry* asset = assets.Find(id);
	if (!asset) // It was deleted since it was wished for.
		return Outcome::Nothing;
	const PluginThumbnail* painter = m_Workspace.Edited.ForWindow().ThumbnailFor(asset->Kind);
	if (!painter && !WindowRegistry::HasOwnThumbnail(asset->Kind)) // The painter has gone since.
		return Outcome::Nothing;
	const bool isPrefab = asset->Kind == Prefab::s_AssetKind;
	if (isPrefab && (entry.Prefabs.empty() || !AreSame(entry.Prefabs)))
	{
		ReadPrefab(id, entry);
		return Outcome::Read;
	}
	entry.SeenAssets = assets.Revision();
	entry.Uses.clear();
	entry.TooLarge.clear();
	entry.Grounds.clear();
	entry.LacksGround = false;
	std::vector<AssetId> needed = {id};
	std::shared_ptr<const PrefabContent> prefab;
	if (isPrefab)
	{
		needed.clear();
		if (!entry.IsLargePrefab)
		{
			PrefabBook& prefabs = m_Workspace.Edited.Prefabs();
			const size_t before = prefabs.Count();
			const auto content = prefabs.Look(id);
			m_LastLook = m_Now;
			if (prefabs.Count() > before) // The session had let go of it, and had to read it again.
				return Outcome::Read;
			if (content)
			{
				prefab = *content;
				needed = NamedIn(*prefab->Entities);
			}
		}
	}
	if (!HasAll(entry, std::move(needed)) && entry.TooLarge.empty())
		return Outcome::Waits;

	entry.IsDone = true;
	entry.Painter = painter ? painter->Number : 0;
	const nvrhi::TextureHandle before = std::exchange(entry.Texture, nullptr);
	if (before)
		m_Before.push_back(before);
	// Without them it would look like something else.
	if (!entry.TooLarge.empty() || (entry.LacksGround && !IsFlat(asset->Kind)))
		return Outcome::Nothing;
	if (painter)
		return Paint(*asset, *painter, entry, commands);
	if (IsFlat(asset->Kind))
	{
		const std::shared_ptr<const Image> picture = m_Shelf.PictureOf(id);
		if (!picture || picture->Pixels.empty())
			return Outcome::Nothing;
		const vec2 size(picture->Width, picture->Height);
		entry.Texture = Copied(*picture, commands);
		entry.Shape = size / std::max(size.x, size.y);
		entry.HasGround = asset->Kind == Font::s_AssetKind;
		return Outcome::Copied;
	}
	const std::unique_ptr<World> world = Prepare() ? Arrange(*asset, prefab.get()) : nullptr;
	const Outcome shown = world ? Show(*world, IsSurface(asset->Kind), entry.View, commands) : Outcome::Nothing;
	if (shown == Outcome::NoRoom)
	{
		entry.IsDone = false;
		entry.Texture = before;
		entry.NotBefore = std::chrono::steady_clock::now() + s_UntilRoom;
	}
	if (shown != Outcome::Drawn)
		return shown;
	// While dragging, draw straight into the texture that the interface is about to show.
	entry.Texture = Shrink(commands, entry.View ? before : nullptr);
	entry.HasGround = true;
	return Outcome::Drawn;
}

AssetPictures::Outcome AssetPictures::Paint(
	const AssetEntry& asset, const PluginThumbnail& painter, Entry& entry, nvrhi::ICommandList* commands)
{
	Image picture;
	{
		const Result<std::shared_ptr<const void>> data = m_Shelf.Load(asset.Id, asset.Kind);
		if (!data || !*data) // Whoever loads it to use it says what is wrong with it.
			return Outcome::Nothing;
		const Result<void> good = m_Workspace.Edited.CallPlugin(
			[&]() -> Result<void>
			{
				Result<Image> painted = painter.Paint(data->get(), AssetShelf::PictureSide);
				if (!painted)
					return painted.GetError();
				picture = painted.Take();
				return {};
			},
			true);
		m_Shelf.Drop(asset.Id);
		// From here on it counts as drawn, also when nothing came of it: asking the plugin took its time, and there may
		// be hundreds of them.
		if (!good) // It has none, or the plugin's guard has said why.
			return Outcome::Drawn;
	}
	if (const Result<void> fits = CheckPicture(asset.Name, picture, 4 * AssetShelf::PictureSide); !fits)
	{
		Log::Warning("Plugin", "The thumbnail from {} cannot be used: {}", painter.Owner, fits.GetError().Message);
		return Outcome::Drawn;
	}
	const vec2 size(picture.Width, picture.Height);
	entry.Texture = Copied(picture, commands);
	entry.Shape = size / std::max(size.x, size.y);
	entry.HasGround = false;
	return Outcome::Drawn;
}

// What there is to be seen of it. Null: it cannot be read.
std::unique_ptr<World> AssetPictures::Arrange(const AssetEntry& asset, const PrefabContent* prefab)
{
	if (asset.Kind == Prefab::s_AssetKind ? !prefab : !m_Shelf.Load(asset.Id, asset.Kind))
		return nullptr;
	std::unique_ptr<World> world =
		prefab ? prefab->Entities->Copy() : std::make_unique<World>(m_Workspace.Edited.Scene().Registry());
	if (asset.Kind == Model::s_AssetKind)
		PlaceModel(*world, **m_Shelf.Load<Model>(asset.Id), asset.Name);
	else if (!prefab)
	{
		const Entity thing = world->Create(asset.Name);
		world->Add(thing, Transform());
		world->Add(
			thing, IsSurface(asset.Kind) ? MeshRenderer{BuiltInMesh("Sphere"), {asset.Id}} : MeshRenderer{asset.Id});
	}
	// Characters stand as they rest: how one moves may lie in many other files.
	world->Each<Animator>([](Entity, Animator& animator) { animator = Animator{.Skeleton = animator.Skeleton}; });
	return world;
}

bool AssetPictures::Prepare()
{
	if (m_Renderer || m_IsImpossible)
		return !m_IsImpossible;
	Session& session = m_Workspace.Edited;
	m_IsImpossible = true;
	const Result<GraphicsDevice*> card = session.Card();
	if (!card) // The viewport says why.
		return false;
	nvrhi::IDevice* device = (*card)->Nvrhi();
	Result<std::unique_ptr<SceneRenderer>> renderer = SceneRenderer::Create(**card, session.Assets());
	Result<void> good =
		renderer ? m_Shrink.Create(device, {"CornerMain", s_ShrinkCornerMain}, {"AverageMain", s_ShrinkAverageMain})
				 : renderer.GetError();
	m_Smooth = device->createSampler(
		nvrhi::SamplerDesc().setAllAddressModes(nvrhi::SamplerAddressMode::Clamp).setAllFilters(true));
	if (good && (!m_Smooth || !MakePicture(device, uvec2(2 * AssetShelf::PictureSide), m_Large, m_Target)))
		good = Error{"the graphics card is out of memory"};
	if (!good)
	{
		Log::Error("Render", "Asset thumbnails are not available: {}", good.GetError().Describe());
		return false;
	}
	m_IsImpossible = false;
	m_Renderer = renderer.Take();
	m_Renderer->TakeShadersFrom(session.Shaders());
	m_Renderer->TakeAssetsFrom(m_Shelf);
	m_Renderer->LeaveRemarksToOthers();
	m_Buffers = m_Renderer->MakeBuffers();
	m_Room = MakeRoom();
	m_Wall.Color = vec4(vec3(0.018f), 1);           // On the screen that is as dark as what the tiles have behind them.
	m_Wall.Layer = std::numeric_limits<int>::min(); // Behind all that can be seen through.
	return true;
}

// Into m_Large. Nothing: there is nothing to be seen.
AssetPictures::Outcome AssetPictures::Show(
	const World& world, bool isBall, std::optional<PreviewAngles> view, nvrhi::ICommandList* commands)
{
	AnimationPlayer player(m_Shelf);
	RenderScene scene;
	Bounds box;
	{
		const Log::Silence silence; // Whoever uses it is told what is wrong with it.
		GatherScene(world, player, scene);
		box = SceneShapes(m_Shelf).BoundsOf(scene);
	}
	scene.Particles.clear();
	scene.Lights.clear();
	scene.Bounces.clear();
	scene.Volumes.clear();
	scene.Air.reset();
	scene.Mist.reset();
	const float radius = glm::length(box.HalfSize());
	if (box.IsEmpty() || !std::isfinite(radius))
		return Outcome::Nothing;

	// All of it goes into a ball of one metre around the origin: so the light, its shadows and all else that is counted
	// in metres suit a screw as well as a town.
	const float size = 1 / std::max(radius, 1e-6f);
	const mat4 toBall = glm::scale(mat4(1.0f), vec3(size)) * glm::translate(mat4(1.0f), -box.Center());
	for (RenderThing& thing : scene.Things)
		thing.WorldFromLocal = toBall * thing.WorldFromLocal;
	for (RenderFlat& flat : scene.Flats)
		flat.WorldFromLocal = toBall * flat.WorldFromLocal;
	for (RenderTerrain& terrain : scene.Terrains)
		terrain.WorldFromLocal = toBall * terrain.WorldFromLocal;
	for (RenderDecal& decal : scene.Decals)
		decal.WorldFromLocal = toBall * decal.WorldFromLocal;
	for (RenderCloud& cloud : scene.Clouds)
		cloud.WorldFromLocal = toBall * cloud.WorldFromLocal;
	for (RenderCharacter& character : scene.Characters)
		character.WorldFromModel = toBall * character.WorldFromModel;

	const vec3 half = box.HalfSize() * size;
	// Stay at a fixed distance from the center as the mesh turns. Its bounding sphere fits at every angle.
	const bool meshPreview = view && !isBall;
	const RenderCamera eye = scene.Things.empty() && scene.Terrains.empty() ? CameraBefore({-half, half}, 1)
							 : isBall      ? EyeOnBall(half.x, view.value_or(PreviewAngles{}))
							 : meshPreview ? EyeOnBall(1, *view)
										   : EyeOn(half);
	const float farAway = glm::length(eye.Position) + 4;
	scene.Flats.insert(scene.Flats.begin(), // Their Order counts up.
		{.WorldFromLocal = glm::translate(mat4(1.0f), eye.Position) * glm::mat4_cast(eye.Rotation) *
						   glm::translate(mat4(1.0f), vec3(0, 0, -farAway)) * glm::scale(mat4(1.0f), vec3(farAway * 3)),
			.Sprite = &m_Wall});

	// Materials turn under fixed lights. On a mesh the light follows the eye so the visible faces stay lit.
	const float yaw = isBall ? glm::radians(PreviewAngles{}.Yaw) : std::atan2(eye.Position.x, eye.Position.z);
	const quat around = meshPreview ? eye.Rotation : glm::angleAxis(yaw, vec3(0, 1, 0));
	const vec3 key = meshPreview ? vec3(-0.32f, 0.46f, 1) : vec3(-0.55f, 0.95f, 0.62f);
	scene.Surroundings = m_Room;
	scene.Background = {.Rotation = glm::degrees(yaw), .IsVisible = false};
	scene.Effects = {.Occlusion = 0.7f};
	scene.Lights = {{.Kind = RenderLight::LightKind::Sun,
						.Direction = around * -glm::normalize(key),
						.Color = vec3(2.4f, 2.35f, 2.25f),
						.CastsShadows = !meshPreview,
						.ShadowSoftness = 1,
						.ShadowDistance = 12},
		{.Kind = RenderLight::LightKind::Point,
			.Position = around * vec3(2.2f, 0.4f, -0.4f),
			.Color = vec3(2.6f, 3.1f, 4.3f),
			.Range = 12}};
	m_Renderer->Render(commands, m_Target, scene, {.Eye = eye}, *m_Buffers);
	m_Renderer->ForgetGrounds(); // Each picture is of another world, and none needs those of the last one.
	return m_Renderer->Statistics().TerrainsLeftOut == 0 ? Outcome::Drawn : Outcome::NoRoom;
}

// What was drawn as a texture of its own with all its mips, each half as large as the one before.
nvrhi::TextureHandle AssetPictures::Shrink(nvrhi::ICommandList* commands, nvrhi::TextureHandle texture)
{
	using nvrhi::BindingSetItem, nvrhi::TextureSubresourceSet;
	nvrhi::IDevice* device = commands->getDevice();
	if (!texture)
		texture = device->createTexture(DescOf(uvec2(AssetShelf::PictureSide), s_Mips).setIsRenderTarget(true));
	for (uint32_t mip = 0; texture && mip < s_Mips; mip++)
	{
		const ShrinkPush push{vec2(1 / float(AssetShelf::PictureSide >> mip))};
		const nvrhi::BindingSetHandle resources = m_Shrink.Bind(nvrhi::BindingSetDesc()
				.addItem(BindingSetItem::PushConstants(0, sizeof(push)))
				.addItem(mip == 0 ? BindingSetItem::Texture_SRV(0, m_Large)
								  : BindingSetItem::Texture_SRV(
										0, texture, nvrhi::Format::UNKNOWN, TextureSubresourceSet(mip - 1, 1, 0, 1)))
				.addItem(BindingSetItem::Sampler(0, m_Smooth)));
		const nvrhi::FramebufferHandle target = device->createFramebuffer(
			nvrhi::FramebufferDesc().addColorAttachment(texture, TextureSubresourceSet(mip, 1, 0, 1)));
		m_Shrink.Run(commands, resources, target, push);
	}
	return texture;
}

void AssetPictures::LetGo()
{
	const auto drop = [this](auto entry)
	{
		if (entry->second.Texture)
			m_Before.push_back(entry->second.Texture);
		return m_Entries.erase(entry);
	};
	const AssetDatabase& assets = m_Workspace.Edited.Assets();
	if (std::exchange(m_SeenAssets, assets.Revision()) != assets.Revision())
		for (auto entry = m_Entries.begin(); entry != m_Entries.end();)
			entry = assets.Find(entry->first) ? std::next(entry) : drop(entry);
	while (m_Entries.size() > s_MostKept)
	{
		const auto oldest =
			std::ranges::min_element(m_Entries, {}, [](const auto& entry) { return entry.second.LastSeen; });
		if (oldest->second.LastSeen + 1 >= m_Now) // All of them can be seen.
			break;
		drop(oldest);
	}
}

} // namespace Engine::Editor::Ui
