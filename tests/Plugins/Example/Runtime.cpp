#include "Buoys.h"
#include "Engine/Animation/Animation.h"
#include "Engine/Animation/Animator.h"
#include "Engine/Assets/Material.h"
#include "Engine/Assets/Mesh.h"
#include "Engine/Assets/Model.h"
#include "Engine/Core/File.h"
#include "Engine/Interface/Font.h"
#include "Engine/Interface/InterfaceComponents.h"
#include "Engine/Network/MemoryTransport.h"
#include "Engine/Particles/EmitterStarters.h"
#include "Engine/Particles/ParticleModules.h"
#include "Engine/Particles/ParticleSource.h"
#include "Engine/PluginApi/PluginExport.h"
#include "Engine/Reflect/Value.h"
#include "Engine/Render/BakedLight.h"
#include "Engine/Render/Cloud.h"
#include "Engine/Render/Components.h"
#include "Engine/Render/GlobalIllumination.h"
#include "Engine/Render/SpriteComponents.h"
#include "Engine/Script/Script.h"
#include "Engine/ShaderGraph/ShaderGraph.h"
#include "Engine/World/PrefabAsset.h"
#include "Engine/World/Transform.h"

#include <cmath>
#include <format>
#include <map>
#include <utility>

namespace Buoys
{

namespace
{

constexpr float s_Circle = 6.2831853f;

// `from`: the pack of an exported game, which has no such file on the disk.
Result<void> ReadWave(const std::filesystem::path& path, void* wave, const FileSource* from = nullptr)
{
	const Result<Json> json = ReadJsonFile(path, from);
	return json ? FromJson(TypeOf<Wave>(), wave, *json, "wave") : json.GetError();
}

Result<void> WriteWave(const std::filesystem::path& path, const void* wave)
{
	return WriteJsonFile(path, ToJson(TypeOf<Wave>(), wave));
}

class WaveFile final : public AssetFile
{
public:
	explicit WaveFile(const AssetSource& source)
		: m_Path(source.Path),
		  m_Files(source.Files)
	{
	}
	Result<std::shared_ptr<const void>> Read(const AssetPart*) override
	{
		const auto wave = std::make_shared<Wave>();
		if (const Result<void> good = ReadWave(m_Path, wave.get(), m_Files); !good)
			return good.GetError();
		return std::shared_ptr<const void>(wave);
	}

private:
	std::filesystem::path m_Path;
	const FileSource* m_Files;
};

// Four cones around a buoy, written as in a file. The versions are those that this was written for, so the engine can
// bring it up to date when its components change.
Prefab MakeRing()
{
	const std::string ring = "00000000000000a0", cone = ProvidedId("example.buoys", "Cones", "Mesh", "4").ToText();
	Prefab prefab;
	prefab.Versions = Json::MakeObject({{"Transform", 1}, {"MeshRenderer", 1}, {"example.buoys/Buoy", 2}});
	prefab.Entities.Append(Json::MakeObject({{"id", ring}, {"name", "Ring"}, {"components", Json::MakeObject()}}));
	const auto add = [&](const char* name, vec3 position, Json components)
	{
		components.Set("Transform", Json::MakeObject({{"Position", ToJson(position)}}));
		prefab.Entities.Append(
			Json::MakeObject({{"id", std::format("{:016x}", 0xa0 + prefab.Entities.AsArray().size())}, {"name", name},
				{"parent", ring}, {"components", std::move(components)}}));
	};
	add("Buoy", vec3(0), Json::MakeObject({{"example.buoys/Buoy", ToJson(Buoy())}}));
	for (int i = 0; i < 4; i++)
	{
		const float angle = s_Circle * static_cast<float>(i) / 4;
		add("Cone", {3 * std::cos(angle), 0, 3 * std::sin(angle)},
			Json::MakeObject({{"MeshRenderer", Json::MakeObject({{"Mesh", cone}})}}));
	}
	return prefab;
}

// Waves of light and dark, put together from nodes.
ShaderGraph MakeStripes()
{
	ShaderGraph graph;
	ShaderNode wave = MakeShaderNode(ShaderNodeKind::WaveTexture, {-240, 0});
	wave.Id = graph.FreeId();
	const ShaderWire wire{wave.Id, "Factor", graph.Output().Id, "BaseColor"};
	graph.Nodes.push_back(std::move(wave));
	[[maybe_unused]] const Result<void> good = graph.Connect(wire); // The test looks at it.
	return graph;
}

// Red light from the left and blue light from above, as if somebody had baked it.
BakedLight MakeDusk()
{
	BakedLight light{.Count = {2, 1, 2}, .Spacing = vec3(2)};
	MakeRoom(light);
	std::vector<vec4> around(s_ProbeDirections);
	for (uint32_t i = 0; i < s_ProbeDirections; i++)
	{
		const vec3 direction = ProbeDirection(i);
		around[i] = {std::max(-direction.x, 0.0f), 0, std::max(direction.y, 0.0f), 0};
	}
	for (uint32_t probe = 0; probe < light.Probes(); probe++)
		SetProbe(light, {probe % 2, 0, probe / 2}, around);
	return light;
}

// A fountain whose drops fall slowly, as fast as the source says.
ParticleEffect MakeSpray()
{
	ParticleEffect spray;
	spray.Parameters.push_back({.Name = "Weight", .Kind = ParticleParameterKind::Vector, .Vector = {0, -2, 0}});
	ParticleEmitter& drops = spray.Emitters.emplace_back(MakeEmitter(EmitterStart::Fountain));
	drops.Update.front() = MakeParticleModule(
		ParticleModuleKind::Force, ForceModule{{.Kind = ParticleValueKind::Parameter, .Parameter = "Weight"}});
	return spray;
}

constexpr const char* s_Nod = R"(local Nod = {}
function Nod:Create() Shared.Nods = 1 end
return Nod
)";

// Cones with three sides, four sides, ... some of them as a prefab, and one as a model that has its mesh and its paint
// as parts. None of them is in a file: they are calculated when somebody wants one.
class Cones final : public AssetProvider
{
public:
	explicit Cones(std::function<int()> most)
		: m_Most(std::move(most))
	{
	}
	std::string Name() const override { return "Cones"; }
	bool MayExport() const override { return true; }
	Result<std::vector<ProvidedAsset>> List() override
	{
		std::vector<ProvidedAsset> all = {{"Ring", "Prefab", "Cones/Ring"}, {"Stripes", "Shader", "Cones/Stripes"},
			{"Dusk", "BakedLight", "Cones/Dusk"}, {"Nod", "Script", "Cones/Nod"},
			{"Spray", "ParticleEffect", "Cones/Spray"}, {"Letters", "Font", "Cones/Letters"},
			{"Hat", "Model", "Cones/Hat", {{"HatMesh", "Mesh", "Felt"}, {"HatPaint", "Material", "Paint"}}},
			{.Key = "Shade",
				.Kind = "Material",
				.Path = "Cones/Shade",
				.MadeFrom = {ProvidedId("example.buoys", "Cones", "Material", "HatPaint")}}};
		for (int sides = 3; sides <= m_Most(); sides++)
			all.push_back({std::to_string(sides), "Mesh", std::format("Cones/With {} sides", sides)});
		return all;
	}
	// The shade is the paint, half as bright, also when the user has put another one in the place of that.
	Result<std::shared_ptr<const void>> Read(const ProvidedAsset& asset, AssetView& assets) override
	{
		if (asset.MadeFrom.empty())
			return Read(asset);
		const Result<std::shared_ptr<const Material>> paint = assets.Load<Material>(asset.MadeFrom.front());
		if (!paint)
			return paint.GetError();
		const auto shade = std::make_shared<Material>(**paint);
		shade->Color = {vec3(shade->Color) / 2.0f, shade->Color.a};
		return std::shared_ptr<const void>(shade);
	}
	Result<std::shared_ptr<const void>> Read(const ProvidedAsset& asset) override
	{
		if (asset.Kind == Prefab::s_AssetKind)
			return std::shared_ptr<const void>(std::make_shared<Prefab>(MakeRing()));
		if (asset.Kind == ShaderGraph::s_AssetKind)
			return std::shared_ptr<const void>(std::make_shared<ShaderGraph>(MakeStripes()));
		if (asset.Kind == BakedLight::s_AssetKind)
			return std::shared_ptr<const void>(std::make_shared<BakedLight>(MakeDusk()));
		if (asset.Kind == ParticleEffect::s_AssetKind)
			return std::shared_ptr<const void>(std::make_shared<ParticleEffect>(MakeSpray()));
		if (asset.Kind == Font::s_AssetKind)
		{
			Result<std::vector<std::byte>> bytes = ReadFile(PathFromUtf8(EXAMPLE_FONT));
			if (!bytes)
				return bytes.GetError();
			Result<Font> letters = Font::Parse(bytes.Take());
			return letters ? Result(std::shared_ptr<const void>(std::make_shared<Font>(letters.Take())))
						   : letters.GetError();
		}
		if (asset.Kind == Script::s_AssetKind)
			return std::shared_ptr<const void>(std::make_shared<Script>(Script{.Text = s_Nod, .Code = {}}));
		const auto id = [](const char* kind, const char* key)
		{ return ProvidedId("example.buoys", "Cones", kind, key); };
		if (asset.Kind == Model::s_AssetKind)
		{
			const auto hat = std::make_shared<Model>();
			hat->Nodes.push_back({.Name = "Felt", .Mesh = id("Mesh", "HatMesh")});
			return std::shared_ptr<const void>(hat);
		}
		if (asset.Kind == Material::s_AssetKind)
		{
			const auto paint = std::make_shared<Material>();
			paint->Color = {0.1f, 0.2f, 0.6f, 1};
			return std::shared_ptr<const void>(paint);
		}
		const bool isHat = asset.Key == "HatMesh";
		const auto mesh = std::make_shared<Mesh>();
		const uint32_t sides = isHat ? 12 : static_cast<uint32_t>(std::stoi(asset.Key));
		mesh->Positions = {{0, 1, 0}, {0, 0, 0}};
		for (uint32_t i = 0; i < sides; i++)
		{
			const float angle = s_Circle * static_cast<float>(i) / static_cast<float>(sides);
			mesh->Positions.emplace_back(0.5f * std::cos(angle), 0, -0.5f * std::sin(angle));
			const uint32_t here = 2 + i, next = 2 + (i + 1) % sides;
			mesh->Indices.insert(mesh->Indices.end(), {0, here, next, 1, next, here});
		}
		mesh->Parts.push_back({.FirstIndex = 0,
			.IndexCount = sides * 6,
			.Material = isHat ? id("Material", "HatPaint") : AssetId(),
			.Box = {}});
		mesh->Complete();
		return std::shared_ptr<const void>(mesh);
	}

private:
	std::function<int()> m_Most;
};

} // namespace

// Flags on a mast, which everybody in this program sees. There is somebody at every mast who is glad of company.
class Flags final : public LobbyService
{
public:
	using Mast = std::map<const Flags*, std::pair<LobbyGame, Lobby>>;

	explicit Flags(std::shared_ptr<Mast> mast)
		: m_Mast(std::move(mast))
	{
	}
	~Flags() override { Flags::Close(); }
	Result<void> Open(const LobbyGame& game, const Lobby& lobby) override
	{
		if (const Result<void> good = CheckLobbyData(lobby.Data); !good)
			return good;
		(*m_Mast)[this] = {game, lobby};
		return {};
	}
	void Close() override { m_Mast->erase(this); }
	Result<void> Find(const LobbyGame& game, const LobbyData& where) override
	{
		m_Answer.emplace();
		for (const auto& [flags, shown] : *m_Mast)
			if (shown.first == game && HasAll(shown.second.Data, where))
				m_Answer->Lobbies.push_back(shown.second);
		return {};
	}
	std::optional<LobbyAnswer> Update(double) override { return std::exchange(m_Answer, {}); }
	std::string MyName() override { return "Buoy"; }
	std::vector<LobbyFriend> Friends() override { return {{.Id = "gull", .Name = "Gull", .IsOnline = true}}; }
	Result<void> Invite(const std::string& id) override
	{
		if (id != "gull")
			return Error{"only the gull sees these flags"};
		m_Invitation = m_Mast->at(this).second; // It sits on the same mast, and says yes for whoever is there.
		return {};
	}
	std::optional<Lobby> TakeInvitation(const LobbyGame&) override { return std::exchange(m_Invitation, {}); }

private:
	std::shared_ptr<Mast> m_Mast;
	std::optional<LobbyAnswer> m_Answer;
	std::optional<Lobby> m_Invitation;
};

class BuoysPlugin final : public Plugin
{
public:
	Result<void> Register(PluginRegistrar& registrar) override
	{
		if (const Result<void> good = registrar.AddComponent<Buoy>(); !good)
			return good;
		if (const Result<void> good = registrar.AddSettings<ProjectChoices>(SettingsScope::Project); !good)
			return good;
		if (const Result<void> good = registrar.AddSettings<UserChoices>(SettingsScope::User); !good)
			return good;
		if (const Result<void> good = registrar.AddImporter({
				.Kind = Wave::s_AssetKind,
				.Extensions = {".wave"},
				.Open = [](const AssetSource& source) -> Result<std::unique_ptr<AssetFile>>
				{ return std::unique_ptr<AssetFile>(std::make_unique<WaveFile>(source)); },
				.Content = &TypeOf<Wave>(),
				.ReadContent = [](const std::filesystem::path& path, void* wave) { return ReadWave(path, wave); },
				.WriteContent = WriteWave,
			});
			!good)
			return good;
		if (const Result<void> good =
				registrar.AddProvider(std::make_unique<Cones>([this] { return Choices().MostSides; }));
			!good)
			return good;
		if (const Result<void> good = registrar.AddFunction<Lift, Lifted>(
				"Raise", "Lifts a buoy at once, and tells where it is then.", Raise);
			!good)
			return good;
		if (const Result<void> good = registrar.AddFunction<Waves, ScriptWait>("WaitForWaves",
				"Waits until so many more waves have come to the shore.",
				[this](PluginStep&, const Waves& waves) -> Result<ScriptWait>
				{
					return ScriptWait(
						[this, end = m_Waves + static_cast<uint64_t>(waves.Count)] { return m_Waves >= end; });
				});
			!good)
			return good;
		// A bottle reaches only who swims in the same water: another game in this program.
		if (const Result<void> good = registrar.AddTransport({
				.Name = "bottle",
				.Note = "Messages in bottles, between games in one program.",
				.Open = [this, water = std::make_shared<MemoryNetwork>()]() -> Result<std::unique_ptr<Transport>>
				{
					if (m_Waves == 0)
						return Error{"the sea is not there yet"};
					return std::unique_ptr<Transport>(std::make_unique<MemoryTransport>(water, "bottle"));
				},
			});
			!good)
			return good;
		if (const Result<void> good = registrar.AddLobbyService({
				.Name = "flags",
				.Note = "On a mast, for games in one program.",
				.Open = [mast = std::make_shared<Flags::Mast>()]
				{ return Result(std::unique_ptr<LobbyService>(std::make_unique<Flags>(mast))); },
			});
			!good)
			return good;
		if (const Result<void> good = registrar.AddInputAction(
				{.Name = "DropRing", .Bindings = {{.Control = InputControl::Insert}, {.Control = InputControl::F9}}});
			!good)
			return good;
		// After what came from other players, which decides about this very step.
		return registrar.AddSystem({.Name = "Float",
			.Run = [this, ahead = 0.0f](PluginStep& step) mutable { Float(step, ahead); },
			.After = "NetworkReceive"});
	}
	Result<void> Start(PluginHost& host) override
	{
		m_Host = &host;
		host.Log(PluginHost::Level::Info, host.Settings<UserChoices>(SettingsScope::User).Greeting);
		// As libraries like to do. It must not get between what a program answers to another one.
		std::printf("Buoys float");
		std::fflush(stdout);
		// What takes long to work out would be kept here.
		return WriteTextFile(host.CacheFolder() / "Waves.txt", "none yet");
	}
	void Update() override { m_Waves++; }
	void SettingsChanged() override
	{
		m_Host->Log(
			PluginHost::Level::Info, "now it is " + m_Host->Settings<UserChoices>(SettingsScope::User).Greeting);
	}

private:
	static Result<Lifted> Raise(PluginStep& step, const Lift& lift)
	{
		const Entity which = step.World.Find(lift.Which);
		const bool isThere = which != Entity::None;
		const Buoy* buoy = isThere ? step.World.TryGet<Buoy>(which) : nullptr;
		Transform* transform = isThere ? step.World.TryGet<Transform>(which) : nullptr;
		if (!buoy || !transform)
			return Error{"Which has to be an entity with a Buoy and a Transform"};
		transform->Position.y += lift.Height;
		return Lifted{transform->Position, buoy->Height};
	}
	ProjectChoices Choices() const
	{
		return m_Host ? m_Host->Settings<ProjectChoices>(SettingsScope::Project) : ProjectChoices();
	}
	// All in a session have the waves of its host. How far those are ahead of this game's own.
	static float FollowTide(PluginStep& step, float ahead)
	{
		const float own = static_cast<float>(step.Step) * step.Seconds;
		if (step.Network.IsHost())
			static_cast<void>(step.Network.SendValue(NetworkAccess::All, SendWay::Newest, Tide{own + ahead}));
		for (const SessionEvent& event : step.Network.Arrived())
			if (event.What == SessionEvent::Kind::Joined && event.IsMe && step.Network.IsHost())
				static_cast<void>(step.Network.OpenLobby("local", {{"sea", "calm"}})); // So that others find it.
			else if (event.Peer == NetworkAccess::Host && NetworkAccess::Holds<Tide>(event))
				if (const Result<Tide> tide = NetworkAccess::ReadValue<Tide>(event))
					ahead = tide->Seconds - own;
		return ahead;
	}
	// A sign on a Canvas is seen where the first buoy of the world is, until somebody clicks it.
	static void HangSigns(PluginStep& step)
	{
		std::optional<vec3> buoy;
		step.World.Each<Buoy, Transform>(
			[&](Entity entity, const Buoy&, const Transform&)
			{
				if (!buoy)
					buoy = vec3(step.World.PlaceOf(entity)[3]);
			});
		step.World.Each<Buoy, Box>(
			[&](Entity sign, const Buoy&, Box& box)
			{
				const std::optional<vec2> at =
					buoy ? step.Interface.FromWorld(*buoy, step.World.ParentOf(sign)) : std::nullopt;
				box.IsShown = box.IsShown && at && !step.Interface.WasClicked(sign);
				box.Position = at.value_or(box.Position);
			});
	}
	// Another ring of cones, 2 m over every buoy that is a root.
	static void DropRings(PluginStep& step)
	{
		std::vector<vec3> places; // Nothing may be put into the world while it is looked through.
		step.World.Each<Buoy, Transform>(
			[&](Entity entity, const Buoy&, const Transform& transform)
			{
				if (step.World.ParentOf(entity) == Entity::None)
					places.push_back(transform.Position);
			});
		for (const vec3& place : places)
			if (const Result<Entity> ring = step.World.Spawn(
					ProvidedId("example.buoys", "Cones", "Prefab", "Ring"), {.Position = place + vec3(0, 2, 0)}))
				if (Buoy* buoy = step.World.TryGet<Buoy>(step.World.ChildrenOf(*ring).front()))
					buoy->Height = 0; // A ring lies still.
	}

	// How a mast leans in the waves: a clip that the plugin samples itself. `share`: 0 to one side, 1 to the other.
	static mat4 Lean(float share)
	{
		const Skeleton skeleton{.Joints = {{.Name = "Mast"}}};
		Animation clip{.Seconds = 1};
		AnimationTrack& track = clip.Tracks.emplace_back();
		track.Joint = "Mast";
		track.Position = {.Times = {0, 1}, .Values = {vec3(-1, 0, 0), vec3(1, 0, 0)}};
		return ToMatrix(Sample(clip, skeleton.Joints.front(), BindTracks(clip, skeleton).front(), share));
	}
	// By setting where all of its vertices are, as cloth, hair or whatever else a plugin works out itself does.
	static void Squeeze(MeshRenderer& renderer, float much, AssetView& assets)
	{
		const Result<std::shared_ptr<const Mesh>> mesh = assets.Load<Mesh>(renderer.Mesh);
		if (!mesh)
			return;
		const vec3 scale(1 + much, 1 - much, 1 + much);
		MeshShape& shape = renderer.Shape; // As large as in the step before, so it need not be made anew.
		shape.Positions = (*mesh)->Positions;
		shape.Normals = (*mesh)->Normals;
		for (vec3& position : shape.Positions)
			position *= scale;
		for (vec3& normal : shape.Normals)
			normal /= scale;
	}
	void Float(PluginStep& step, float& ahead)
	{
		if (const ActionState* drop = step.Input.Find("DropRing"); drop && drop->WasPressed)
			DropRings(step);
		if (const auto* second = step.Input.ForPlayer(2); second && second->ValueOf(InputControl::GamepadStart) > 0)
			return; // The second player can hold the buoys still.
		const float usual = Choices().WaveSeconds;
		const float own = static_cast<float>(step.Step) * step.Seconds, last = own - step.Seconds + ahead;
		ahead = FollowTide(step, ahead);
		const float time = own + ahead;
		step.World.Each<Buoy, Transform>(
			[&](Entity entity, Buoy& buoy, Transform& transform)
			{
				float seconds = usual;
				if (buoy.Wave)
					if (const Result<std::shared_ptr<const Wave>> wave = step.Assets.Load<Wave>(buoy.Wave))
						seconds = (*wave)->Seconds;
				const float before = std::sin(s_Circle * last / seconds);
				const float now = std::sin(s_Circle * time / seconds);
				transform.Position.y += buoy.Height * (now - before);
				if (Cloud* spray = step.World.TryGet<Cloud>(entity)) // Thinner, the higher it is.
					spray->Density = 1 - 0.5f * now;
				if (buoy.Splash && !step.Audio.IsPlaying(buoy.Splashing))
					buoy.Splashing = step.Audio.Play({.Sound = buoy.Splash, .At = transform.Position, .Volume = 0.5f});
				step.Audio.Move(buoy.Splashing, transform.Position);
			});
		// What falls onto one that is solid is thrown up again at 4 m/s, unless it would hit its head. If the buoy has
		// a script with OnHit, that is called.
		for (const Touch& touch : step.Physics.Touches())
		{
			if (touch.Phase == TouchPhase::Begins && step.World.TryGet<Buoy>(touch.Thing) &&
				step.Scripts.Has(touch.Thing, "OnHit"))
				step.Scripts.Run(touch.Thing, "OnHit");
			RigidBody* body = step.World.TryGet<RigidBody>(touch.Other);
			if (body && touch.Phase == TouchPhase::Begins && step.World.TryGet<Buoy>(touch.Thing) &&
				!step.Physics.CastRay(touch.Position, {0, 1, 0}, 3, {.Except = touch.Other}))
				body->Push({0, 4 * body->Mass, 0});
		}
		// What tears itself off goes on its way at once.
		for (const JointBreak& broken : step.Physics.Breaks())
			if (RigidBody* body = step.World.TryGet<RigidBody>(broken.Joint);
				body && step.World.TryGet<Buoy>(broken.Joint))
				body->GravityScale = -1;
		// One that is flat turns round with every wave, and one with a map leaves a tile on it for every second.
		step.World.Each<Buoy, SpriteRenderer>([&](Entity, const Buoy&, SpriteRenderer& sprite)
			{ sprite.IsFlippedX = std::cos(s_Circle * time / usual) < 0; });
		step.World.Each<Buoy, TileMap>([&](Entity, const Buoy&, TileMap& map)
			{ map.Put(ivec2(static_cast<int>(time), 0), Tile{.Frame = 3}.Pack()); });
		// One that is a text on the screen counts the waves.
		step.World.Each<Buoy, Label>(
			[&](Entity, const Buoy&, Label& label) { label.Text = std::format("{:.1f} waves", time / usual); });
		HangSigns(step);
		// One with an effect sprays the more, the faster the water carries it.
		step.World.Each<Buoy, ParticleSource>([&](Entity, const Buoy&, ParticleSource& spray)
			{ spray.Set("Speed", std::abs(std::cos(s_Circle * time / usual))); });
		// One with a mesh is squeezed by the waves, whatever that mesh is, and gets the wider for it.
		step.World.Each<Buoy, MeshRenderer>([&](Entity, const Buoy&, MeshRenderer& renderer)
			{ Squeeze(renderer, 0.3f * std::sin(s_Circle * time / usual), step.Assets); });
		// One with an animation leans to where the waves have it, whatever is played.
		step.World.Each<Buoy, Animator>([&](Entity, const Buoy&, Animator& mast)
			{ mast.Held = {Lean(0.5f + 0.5f * std::sin(s_Circle * time / usual))}; });
		// One with a box in which light bounces throws back as much of it as the waves let it.
		step.World.Each<Buoy, GlobalIllumination>([&](Entity, const Buoy&, GlobalIllumination& light)
			{ light.Intensity = std::abs(std::cos(s_Circle * time / usual)); });
		// Where one is near the ground, the water washes that away: a hand's breadth in every second, down to the sand.
		step.World.Each<Buoy>(
			[&](Entity entity, const Buoy&)
			{
				const vec3 place(step.World.PlaceOf(entity)[3]);
				const std::optional<vec3> ground = step.Terrain.PlaceAt(place);
				if (!ground || glm::distance(*ground, place) > 5)
					return;
				const BrushWay way{.Points = {place}, .Radius = 4};
				step.Terrain.Sculpt({.Tool = TerrainTool::Lower, .Way = way, .Amount = 0.1f * step.Seconds});
				step.Terrain.Paint({.Way = way, .Layer = 3});
			});
	}

	PluginHost* m_Host = nullptr;
	uint64_t m_Waves = 0; // That have come to the shore since it was started.
};

} // namespace Buoys

ENGINE_PLUGIN(Buoys::BuoysPlugin)
