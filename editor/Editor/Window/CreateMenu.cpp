#include "Editor/Window/CreateMenu.h"

#include "Editor/View/SceneLook.h"
#include "Editor/Window/Modelling/Modeller.h"
#include "Editor/Window/Terrain/TerrainTools.h"
#include "Editor/Window/Widgets.h"
#include "Engine/Assets/BuiltIn.h"
#include "Engine/Assets/Mesh.h"
#include "Engine/Audio/Sound.h"
#include "Engine/Interface/InterfaceComponents.h"
#include "Engine/Render/Cloud.h"
#include "Engine/Render/Volume.h"
#include "Engine/Script/Script.h"
#include "Engine/World/Transform.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>
#include <set>

namespace Engine::Editor::Ui
{

namespace
{

struct Creation
{
	const char* Name;
	Icon Look;
	const char* Group;
	const char* Note;
	const char* OtherWords; // By which it is found as well.
	float Height;           // Of its middle over the surface it is put on.
	bool HasPlace;
	Json (*Components)(); // Besides Transform. Null: it lies on the screen, and Interface.Create makes it.
	vec3 Degrees{0.0f};   // Lamps shine along -Z, which would be along the ground.
	void (*Other)(Workspace& workspace, const ScenePlace& place) = nullptr; // Makes it in a way of its own.
};

Json MeshOf(const char* shape)
{
	return Json::MakeObject({{"MeshRenderer", Json::MakeObject({{"Mesh", BuiltInMesh(shape).ToText()}})}});
}

Json Only(const char* component)
{
	return Json::MakeObject({{component, Json::MakeObject()}});
}

Json MusicOf(AssetId sound)
{
	return Json::MakeObject(
		{{"Sound", ToJson(sound)}, {"Loops", true}, {"Group", "Music"}, {"IsInSpace", false}, {"Priority", 100}});
}

constexpr const char* s_BounceBox = "Global Illumination";

// Where the first stroke of its mode would make one, ready to be worked on.
void MakeTerrain(Workspace& workspace, const ScenePlace& place)
{
	workspace.EndDrag();
	if (workspace.TerrainPainter().Make("Create terrain", place.Position))
		workspace.Actions.Run(ActionId::TerrainMode);
	workspace.EndDrag();
	workspace.Show(PanelId::Viewport);
}

void SelectMade(Workspace& workspace, const Json& answer)
{
	const Json* entity = answer.Find("Entity");
	const std::optional<EntityId> id =
		entity && entity->IsString() ? EntityId::Parse(entity->AsString()) : std::nullopt;
	if (!id)
		return;
	workspace.Select({*id});
	// What was in hand would do nothing with it.
	if (workspace.Settings().Tool == GizmoTool::Select)
		workspace.Settings().Tool = GizmoTool::Move;
	workspace.Show(PanelId::Viewport);
}

void MakeEntity(Workspace& workspace, const std::string& name, Json components, const std::optional<Transform>& place)
{
	const Workspace::NewPlace at = workspace.PlaceOfNew(place.value_or(Transform()));
	if (place)
		components.Set("Transform", ToJson(at.At));
	const std::optional<Json> made =
		workspace.Run("Entity.Create", Json::MakeObject({{"Name", FreeName(workspace.Edited.Scene(), name)},
										   {"Parent", ToJson(at.Parent)}, {"Components", std::move(components)}}));
	if (made)
		SelectMade(workspace, *made);
}

// One of the numbers that people would choose, which is hardly any larger or smaller.
float RoundNumber(float number)
{
	const float power = std::pow(10.0f, std::floor(std::log10(number)));
	float best = power;
	for (const float digit : {1.5f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 8.0f, 10.0f})
		if (std::abs(digit * power - number) < std::abs(best - number))
			best = digit * power;
	return best;
}

// Of a size that can be seen as a whole from where the user stands: before the surface that they point at, or far away
// in the sky.
void MakeCloud(Workspace& workspace, const ScenePlace& place)
{
	vec3 position = place.Position;
	float seen = place.Seen;
	const float distance = glm::distance(place.From.From, position);
	const bool isFarAway = place.Normal == vec3(0) && !workspace.Edited.View().IsOrthographic && distance > 0;
	if (isFarAway)
	{
		// The ground may still come before that: a place only counts as one on the ground if it is near.
		const float down = -place.From.From.y / place.From.Direction.y;
		const float far = down > 0 ? std::min(down, 150.0f) : 150.0f;
		position = place.From.From + place.From.Direction * far;
		seen *= far / distance;
	}
	const float wide = RoundNumber(std::clamp(0.55f * seen, 0.1f, 20000.0f)), high = 0.45f * wide;
	const vec3 size(wide, high, wide);
	position += place.Normal * 0.75f * glm::dot(glm::abs(place.Normal), size); // Clear of the surface.
	if (isFarAway && place.From.From.y > 0)
		position.y = std::max(position.y, 0.75f * high);
	// In a prefab it lies below the root, whose scale would make it another size.
	vec3 scale(1);
	if (const Entity parent = workspace.Edited.Scene().Find(workspace.PlaceOfNew({}).Parent); parent != Entity::None)
		for (int i = 0; i < 3; i++)
			if (const float ofParent = FromMatrix(WorldMatrix(workspace.Edited.Scene(), parent)).Scale[i];
				ofParent != 0)
				scale[i] = 1 / ofParent;
	// Each looks different from those that are there.
	std::set<int> seeds;
	workspace.Edited.Scene().Each<Cloud>([&](Entity, const Cloud& cloud) { seeds.insert(cloud.Seed); });
	int seed = 0;
	while (seeds.contains(seed))
		seed++;
	MakeEntity(workspace, "Cloud",
		Json::MakeObject({{"Cloud", Json::MakeObject({{"Size", ToJson(size)}, {"Seed", ToJson(seed)}})}}),
		Transform{.Position = position, .Scale = scale});
}

// It begins as what is seen already and applies everywhere, over all others: so nothing jumps, and whatever is changed
// in it is seen at once. Where it applies can be narrowed down after that.
void MakeEffectsVolume(Workspace& workspace, const ScenePlace& place)
{
	const World& world = workspace.Edited.Scene();
	constexpr const char* effects = "PostProcessing";
	const Entity now = SeenFrom(world, *world.Registry().Find(effects), workspace.Edited.View().Position);
	const std::optional<ComponentData> like =
		now != Entity::None ? world.Read(now, effects) : std::optional<ComponentData>();
	Json volume = Json::MakeObject({{"IsEverywhere", true}});
	std::optional<int> highest;
	for (const World::OutlineEntry& entry : world.Outline())
		if (const Volume* other = world.TryGet<Volume>(entry.At))
			highest = std::max(highest.value_or(other->Priority), other->Priority);
	if (highest)
		volume.Set("Priority", *highest == std::numeric_limits<int>::max() ? *highest : *highest + 1);
	MakeEntity(workspace, "Post Process Volume",
		Json::MakeObject({{"Volume", std::move(volume)}, {effects, like ? like->Fields : Json::MakeObject()}}),
		Transform{.Position = place.Position + place.Normal * 2.0f});
}

const Creation s_Creations[] = {
	{"Directional Light", Icon::DirectionalLight, "Lights", "Light with the same direction everywhere, like the sun",
		"sun parallel", 3, true, [] { return Only("DirectionalLight"); }, vec3(-50, 30, 0)},
	{"Point Light", Icon::PointLight, "Lights", "Shines in all directions, like a bulb", "bulb lamp omni", 2, true,
		[] { return Only("PointLight"); }},
	{"Spot Light", Icon::SpotLight, "Lights", "Shines in a cone, like a flashlight", "flashlight torch lamp", 3, true,
		[] { return Only("SpotLight"); }, vec3(-90, 0, 0)},
	{"Atmosphere", Icon::Sun, "Lights", "A sky with sun, moon and clouds that follow the time of day",
		"sky sun weather day night", 3, true, [] { return Only("Atmosphere"); }},
	{"Cloud", Icon::Cloud, "Lights", "A single cloud, wherever it is needed", "sky weather smoke steam", 0, true,
		nullptr, vec3(0), MakeCloud},
	{"Plain Sky", Icon::Sky, "Lights", "One color or an image all around the scene", "background ambient hdri", 0,
		false, [] { return Only("Sky"); }},
	{s_BounceBox, Icon::Bounce, "Lights", "Light that bounces off walls and floors, in a box around the scene",
		"gi bounce indirect ambient probes radiosity", 2, true, [] { return Only("GlobalIllumination"); }},
	{"Fog", Icon::Fog, "Lights", "Hides what is far away behind a color", "mist haze distance", 0, false,
		[] { return Only("Fog"); }},
	{"Volume", Icon::Region, "Lights", "A box in which the scene has other fog, exposure or sunlight",
		"area zone room post processing", 2, true, [] { return Only("Volume"); }},
	{"Camera", Icon::Camera, "Cameras", "The view that the player sees", "view", 1.6f, true,
		[] { return Only("Camera"); }},
	{"Post Processing", Icon::Contrast, "Cameras", "Exposure, bloom, ambient occlusion and tone mapping",
		"bloom exposure tone", 0, false, [] { return Only("PostProcessing"); }},
	{"Post Process Volume", Icon::Region, "Cameras",
		"Other exposure, bloom and tone mapping, everywhere or only inside a box",
		"post processing bloom exposure tone area zone room", 2, true, nullptr, vec3(0), MakeEffectsVolume},
	{"Cube", Icon::Cube, "Shapes", "A cube with sides of one meter", "box block primitive", 0.5f, true,
		[] { return MeshOf("Cube"); }},
	{"Sphere", Icon::SolidSphere, "Shapes", "A ball one meter across", "ball primitive", 0.5f, true,
		[] { return MeshOf("Sphere"); }},
	{"Cylinder", Icon::SolidCylinder, "Shapes", "One meter high and one meter across", "pillar tube primitive", 0.5f,
		true, [] { return MeshOf("Cylinder"); }},
	{"Cone", Icon::SolidCone, "Shapes", "One meter high and one meter across", "spike primitive", 0.5f, true,
		[] { return MeshOf("Cone"); }},
	{"Plane", Icon::SolidPlane, "Shapes", "A flat square with sides of one meter", "floor ground square primitive", 0,
		true, [] { return MeshOf("Plane"); }},
	{"Terrain", Icon::Terrain, "Shapes", "Ground with hills and valleys, as wide as a level",
		"landscape ground hills mountains heightmap", 0, true, nullptr, vec3(0), MakeTerrain},
	{"Sprite", Icon::Picture, "2D", "A flat image", "image", 0, true, [] { return Only("SpriteRenderer"); }},
	{"Tile Map", Icon::Tiles, "2D", "A grid whose cells are filled with tiles", "grid level", 0, true,
		[] { return Only("TileMap"); }},
	{"Sound", Icon::Sound, "Sounds", "Comes from its position and gets quieter with distance", "audio noise source", 1,
		true, [] { return Only("SoundSource"); }},
	{"Music", Icon::Sound, "Sounds", "Equally loud everywhere, and looped", "audio track background", 0, false,
		[] { return Json::MakeObject({{"SoundSource", MusicOf({})}}); }},
	{"Listener", Icon::Sound, "Sounds", "The game is heard from here instead of from its camera", "audio ears", 1.6f,
		true, [] { return Only("SoundListener"); }},
	{"Decal", Icon::Decal, "Other", "Projects a material onto surfaces, such as dirt, cracks, blood or signs",
		"sticker splat stain projector", 0, true, [] { return Only("Decal"); }, vec3(-90, 0, 0)},
	{"Particles", Icon::Effect, "Other", "Plays a particle effect, such as fire, smoke or sparks",
		"effect emitter vfx fire smoke sparks", 0.5f, true, [] { return Only("ParticleSource"); }},
	{"Canvas", Icon::Screen, "Interface", "A menu or the HUD. All other interface items are on one",
		"canvas hud ui menu", 0, false, nullptr},
	{"Panel", Icon::Panel, "Interface", "An area with rounded corners on the screen", "ui box window", 0, false,
		nullptr},
	{"Image", Icon::Picture, "Interface", "Shows a texture on the screen", "ui image icon", 0, false, nullptr},
	{"Text", Icon::Letters, "Interface", "Text on the screen", "ui label font title", 0, false, nullptr},
	{"Button", Icon::PushButton, "Interface", "Can be clicked, or selected with the keyboard or a gamepad",
		"ui menu press", 0, false, nullptr},
	{"Input Field", Icon::InputField, "Interface", "The player can type a text into it",
		"ui text box entry chat name form", 0, false, nullptr},
	{"Bar", Icon::Bar, "Interface", "For health or loading progress. Scripts set how full it is", "ui progress health",
		0, false, nullptr},
	{"Row", Icon::Row, "Interface", "Arranges its items side by side", "ui stack layout", 0, false, nullptr},
	{"Column", Icon::Column, "Interface", "Arranges its items one below the other", "ui stack layout list", 0, false,
		nullptr},
	{"Empty", Icon::Axes, "Other", "Only a position: to group other items, or as a marker for scripts",
		"group folder parent", 0, true, [] { return Json::MakeObject(); }},
};

struct Group
{
	const char* Name;
	Icon Look;
};
constexpr Group s_Groups[] = {{"Lights", Icon::PointLight}, {"Cameras", Icon::Camera}, {"Shapes", Icon::Cube},
	{"2D", Icon::Picture}, {"Interface", Icon::Screen}, {"Sounds", Icon::Sound}, {"Other", Icon::Axes}};

std::function<ScenePlace(std::optional<ImVec2>)> s_PlaceOf;

struct Menu
{
	bool IsAsked = false;
	std::optional<ImVec2> At;
	std::optional<ImVec2> Pointer; // Where things come.
	std::string Search;
	int Row = 0; // Lit, while something is searched for.
	std::vector<const Creation*> Recent;
};
Menu s_Menu;

ScenePlace PlaceFor(const std::optional<ImVec2>& pointer)
{
	return s_PlaceOf ? s_PlaceOf(pointer) : ScenePlace();
}

// Into what is selected if that lies on a Canvas, and beside it if that is a text.
void MakeOnCanvas(Workspace& workspace, std::string kind)
{
	const World& world = workspace.Edited.Scene();
	std::erase(kind, ' ');
	Json arguments = Json::MakeObject({{"Kind", kind}});
	if (const std::vector<EntityId> selected = workspace.Selected(); !selected.empty())
	{
		Entity at = world.Find(selected.back());
		if (at != Entity::None && world.Has<Label>(at))
			at = world.ParentOf(at);
		if (at != Entity::None && (world.Has<Box>(at) || world.Has<Canvas>(at)) && kind != "Canvas")
			arguments.Set("Parent", world.IdOf(at).ToText());
	}
	const std::optional<Json> made = workspace.Run("Interface.Create", std::move(arguments));
	const std::optional<EntityId> id = made ? EntityId::Parse(made->Find("Entity")->AsString()) : std::nullopt;
	if (!id)
		return;
	workspace.Select({*id});
	workspace.Show(PanelId::GameInterface);
}

void Make(Workspace& workspace, const Creation& what)
{
	workspace.ModelTools().Begin(ToolId::None); // One selects what is new now.
	if (what.Other)
		what.Other(workspace, PlaceFor(s_Menu.Pointer));
	else if (!what.Components)
		MakeOnCanvas(workspace, what.Name);
	else if (what.Name == s_BounceBox)
		AddBounceBox(workspace);
	else
	{
		const ScenePlace place = PlaceFor(s_Menu.Pointer);
		std::optional<Transform> at;
		if (what.HasPlace)
			at = Transform{
				.Position = place.Position + place.Normal * what.Height, .Rotation = FromEulerDegrees(what.Degrees)};
		MakeEntity(workspace, what.Name, what.Components(), at);
	}
	std::erase(s_Menu.Recent, &what);
	s_Menu.Recent.insert(s_Menu.Recent.begin(), &what);
	if (s_Menu.Recent.size() > 5)
		s_Menu.Recent.pop_back();
}

// First those with a word in their name that begins so, then those that are found by another word.
std::vector<const Creation*> FoundBy(const std::string& words)
{
	const auto begins = [&](std::string_view text)
	{
		for (size_t at = 0; at != std::string_view::npos; at = text.find(' ', at + 1))
			if (HasWords(text.substr(at + (at > 0 ? 1 : 0)).substr(0, words.size()), words))
				return true;
		return false;
	};
	const auto rankOf = [&](const Creation& creation)
	{
		const std::string more = std::format("{} {}", creation.Group, creation.OtherWords);
		return begins(creation.Name)                                                            ? 0
			   : begins(more)                                                                   ? 1
			   : words.size() > 2 && HasWords(std::format("{} {}", creation.Name, more), words) ? 2
																								: 3;
	};
	std::vector<const Creation*> found;
	for (int rank = 0; rank < 3; rank++)
		for (const Creation& creation : s_Creations)
			if (rankOf(creation) == rank)
				found.push_back(&creation);
	return found;
}

} // namespace

void OpenCreateMenu(std::optional<ImVec2> at)
{
	s_Menu.IsAsked = true;
	s_Menu.At = at;
	s_Menu.Pointer = at ? std::nullopt : std::optional(ImGui::GetIO().MousePos);
}

void SetCreationPlace(std::function<ScenePlace(std::optional<ImVec2>)> placeOf)
{
	s_PlaceOf = std::move(placeOf);
}

void AddBounceBox(Workspace& workspace)
{
	Session& session = workspace.Edited;
	session.BeginGroup("Add Global Illumination");
	const std::vector<EntityId> before = workspace.Selected();
	MakeEntity(workspace, s_BounceBox, Only("GlobalIllumination"), Transform{.Position = vec3(0, 2, 0)});
	// In an empty scene it stays as it is.
	if (const std::vector<EntityId> made = workspace.Selected(); !made.empty() && made != before)
		static_cast<void>(session.Run("GlobalIllumination.Fit", Json::MakeObject({{"Entity", made.back().ToText()}})));
	static_cast<void>(session.EndGroup());
}

void CreateItems(Workspace& workspace)
{
	for (const Group& group : s_Groups)
	{
		if (!BeginMenu(group.Name, group.Look))
			continue;
		for (const Creation& creation : s_Creations)
		{
			if (std::string_view(creation.Group) != group.Name)
				continue;
			if (MenuItem(creation.Name, creation.Look))
			{
				s_Menu.Pointer.reset();
				Make(workspace, creation);
			}
			Hint(creation.Note);
		}
		EndMenu();
	}
}

void DrawCreateMenu(Workspace& workspace)
{
	ImGui::PushID("create menu");
	if (std::exchange(s_Menu.IsAsked, false))
	{
		if (!s_Menu.At)
			s_Menu.At = ImGui::IsMousePosValid() ? ImGui::GetIO().MousePos : ImGui::GetMainViewport()->GetCenter();
		s_Menu.Search.clear();
		s_Menu.Row = 0;
		ImGui::OpenPopup("create");
	}
	if (!BeginPopupMenu("create", s_Menu.At.value_or(ImVec2(0, 0))))
	{
		ImGui::PopID();
		return;
	}
	const float width = Pixels(214);
	// The search has the keyboard all the time.
	if (ImGui::IsWindowAppearing() || (!ImGui::IsAnyItemActive() && !ImGui::IsMouseDown(0)))
		ImGui::SetKeyboardFocusHere();
	if (SearchField("create search", "Search...", s_Menu.Search, width))
		s_Menu.Row = 0;
	const Creation* chosen = nullptr;
	const bool isSearching = s_Menu.Search.find_first_not_of(' ') != std::string::npos;
	if (isSearching)
	{
		const std::vector<const Creation*> found = FoundBy(s_Menu.Search);
		const int count = static_cast<int>(found.size());
		if (count > 0)
		{
			const int by = int(ImGui::IsKeyPressed(ImGuiKey_DownArrow)) - int(ImGui::IsKeyPressed(ImGuiKey_UpArrow));
			s_Menu.Row = (std::min(s_Menu.Row, count - 1) + by + count) % count;
			if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false))
				chosen = found[static_cast<size_t>(s_Menu.Row)];
		}
		for (int i = 0; i < count; i++)
			if (ChoiceRow(found[static_cast<size_t>(i)]->Name, found[static_cast<size_t>(i)]->Look, i == s_Menu.Row,
					found[static_cast<size_t>(i)]->Note, width))
				chosen = found[static_cast<size_t>(i)];
		if (count == 0)
			ImGui::TextDisabled("No matches");
	}
	else
	{
		MenuHeading("Add to Scene");
		for (const Group& group : s_Groups)
		{
			if (!BeginMenu(group.Name, group.Look))
				continue;
			for (const Creation& creation : s_Creations)
			{
				if (std::string_view(creation.Group) != group.Name)
					continue;
				if (MenuItem(creation.Name, creation.Look))
					chosen = &creation;
				Hint(creation.Note);
			}
			EndMenu();
		}
		if (!s_Menu.Recent.empty())
			MenuHeading("Recently Used");
		for (const Creation* creation : s_Menu.Recent)
			if (ChoiceRow(
					std::format("{}##last", creation->Name).c_str(), creation->Look, false, creation->Note, width))
				chosen = creation;
	}
	if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
		ImGui::CloseCurrentPopup();
	if (chosen)
	{
		ImGui::CloseCurrentPopup();
		Make(workspace, *chosen);
	}
	EndPopupMenu();
	ImGui::PopID();
}

// --- assets ---

bool CanPlaceAsset(const Workspace& workspace, AssetId asset)
{
	const AssetEntry* entry = workspace.Edited.Assets().Find(asset);
	if (!entry || !workspace.IsEditing())
		return false;
	for (const std::string_view kind :
		{"Prefab", "Model", "Mesh", "Texture", "Material", "Sound", "Script", "ParticleEffect", "Terrain"})
		if (entry->Kind == kind)
			return true;
	return false;
}

void PlacePrefab(Workspace& workspace, AssetId prefab, EntityId parent, const Transform& at)
{
	const AssetEntry* const entry = workspace.Edited.Assets().Find(prefab);
	if (!entry)
		return;
	const std::optional<Json> made = workspace.Run("Prefab.Place",
		Json::MakeObject({{"Prefab", prefab.ToText()}, {"Name", FreeName(workspace.Edited.Scene(), entry->Name)},
			{"Parent", ToJson(parent)}, {"Position", ToJson(at.Position)}, {"Rotation", ToJson(at.Rotation)}}));
	if (!made)
		return;
	SelectMade(workspace, *made);
	if (const size_t problems = made->Find("Problems")->AsArray().size())
		workspace.Say(std::format("{} in the prefab could not be read. See the Output Log for details",
						  problems == 1 ? "Something" : std::format("{} items", problems)),
			LogLevel::Warning);
}

void GiveScript(Workspace& workspace, const std::vector<EntityId>& entities, AssetId script)
{
	const World& world = workspace.Edited.Scene();
	std::vector<EntityId> to;
	for (const EntityId id : entities)
	{
		const Scripts* own = world.TryGet<Scripts>(world.Find(id));
		if (!own || std::ranges::find(own->List, script, &ScriptUse::Script) == own->List.end())
			to.push_back(id);
	}
	if (to.empty())
	{
		workspace.Say("That script is already attached");
		return;
	}
	workspace.NoteUse(script);
	workspace.Run("Script.Attach", Json::MakeObject({{"Entities", ToJson(to)}, {"Script", script.ToText()}}));
}

void PlaceAsset(Workspace& workspace, AssetId asset, const ScenePlace& place, Entity thing)
{
	const AssetEntry* found = workspace.Edited.Assets().Find(asset);
	if (!found)
		return;
	const AssetEntry entry = *found; // Commands may change the list.
	workspace.ModelTools().Begin(ToolId::None);
	const World& world = workspace.Edited.Scene();
	workspace.NoteUse(asset);
	if (entry.Kind == "Prefab")
	{
		const Workspace::NewPlace at = workspace.PlaceOfNew({.Position = place.Position});
		PlacePrefab(workspace, asset, at.Parent, at.At);
	}
	else if (entry.Kind == "Model")
	{
		const Workspace::NewPlace at = workspace.PlaceOfNew({.Position = place.Position});
		const std::optional<Json> made = workspace.Run(
			"Model.Place", Json::MakeObject({{"Model", asset.ToText()}, {"Name", FreeName(world, entry.Name)},
							   {"Parent", ToJson(at.Parent)}, {"Position", ToJson(at.At.Position)}}));
		if (made)
			SelectMade(workspace, *made);
	}
	else if (entry.Kind == "Mesh")
		MakeEntity(workspace, entry.Name,
			Json::MakeObject({{"MeshRenderer", Json::MakeObject({{"Mesh", asset.ToText()}})}}),
			Transform{.Position = place.Position});
	else if (entry.Kind == "Texture")
	{
		Json components = Json::MakeObject({{"SpriteRenderer", Json::MakeObject({{"Texture", asset.ToText()}})}});
		// A figure that has something to do begins with the first of it.
		if (const std::vector<SpriteClip>& clips = workspace.Edited.Shapes().SheetOf(asset).Sheet.Clips; !clips.empty())
			components.Set("SpriteAnimator", Json::MakeObject({{"Playing", clips.front().Name}}));
		MakeEntity(workspace, entry.Name, std::move(components), Transform{.Position = place.Position});
	}
	else if (entry.Kind == "Sound")
	{
		// What is streamed is long, and mostly music. Anything else is heard from where it was put.
		const Result<std::shared_ptr<const Sound>> sound = workspace.Edited.Assets().Load<Sound>(asset);
		const bool isMusic = sound && (*sound)->IsStreamed();
		MakeEntity(workspace, entry.Name,
			Json::MakeObject(
				{{"SoundSource", isMusic ? MusicOf(asset) : Json::MakeObject({{"Sound", asset.ToText()}})}}),
			isMusic ? std::nullopt : std::optional(Transform{.Position = place.Position}));
	}
	else if (entry.Kind == "ParticleEffect")
		MakeEntity(workspace, entry.Name,
			Json::MakeObject({{"ParticleSource", Json::MakeObject({{"Effect", asset.ToText()}})}}),
			Transform{.Position = place.Position});
	else if (entry.Kind == "Script")
	{
		if (thing == Entity::None)
		{
			workspace.Say(std::format("Drop \"{}\" on an item to attach it", entry.Name), LogLevel::Warning);
			return;
		}
		const EntityId id = world.IdOf(thing);
		GiveScript(workspace, {id}, asset);
		workspace.Select({id});
	}
	else if (entry.Kind == "Terrain")
	{
		workspace.EndDrag();
		workspace.TerrainPainter().Make("Create terrain", place.Position, asset);
		workspace.EndDrag();
		workspace.Show(PanelId::Viewport);
	}
	else if (entry.Kind == "Material" && thing != Entity::None && world.Has<Terrain>(thing))
	{
		// It becomes that of the layer that is seen there most.
		Session& session = workspace.Edited;
		const std::optional<PlacedGround> ground = PlaceGround(
			*world.TryGet<Terrain>(thing), session.Assets(), WorldMatrix(world, thing, session.Animations()));
		const std::optional<LayerShares> shares = ground ? ground->SharesAt(place.Position) : std::nullopt;
		workspace.Select({world.IdOf(thing)});
		workspace.TerrainPainter().SetMaterial(shares ? StrongestLayer(*shares) : 0, asset);
	}
	else if (entry.Kind == "Material")
	{
		if (thing == Entity::None || !world.Has<MeshRenderer>(thing))
		{
			workspace.Say(std::format("Drop \"{}\" on an item that has a mesh", entry.Name), LogLevel::Warning);
			return;
		}
		// Onto all of its parts: which one is meant cannot be told from a place.
		const AssetId meshId = world.TryGet<MeshRenderer>(thing)->Mesh;
		size_t parts = 1;
		if (const Result<std::shared_ptr<const Mesh>> mesh =
				meshId ? workspace.Edited.Assets().Load<Mesh>(meshId) : Error{})
			parts = std::max(parts, (*mesh)->Parts.size());
		else if (const EditableMesh* edited = world.TryGet<EditableMesh>(thing))
			for (const EditTriangle& triangle : edited->Content->Triangles)
				parts = std::max<size_t>(parts, triangle.Material + size_t(1));
		Json materials = Json::MakeArray();
		for (size_t i = 0; i < parts; i++)
			materials.Append(asset.ToText());
		const EntityId id = world.IdOf(thing);
		workspace.Run("Component.Set",
			Json::MakeObject({{"Entities", Json::MakeArray({id.ToText()})}, {"Component", "MeshRenderer"},
				{"Values", Json::MakeObject({{"Materials", std::move(materials)}})}}));
		workspace.Select({id});
	}
}

} // namespace Engine::Editor::Ui
