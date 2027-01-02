#include "Editor/Window/Workspace.h"

#include "Editor/Commands/Names.h"
#include "Editor/Window/AssetPictures.h"
#include "Editor/Window/Modelling/Modeller.h"
#include "Editor/Window/Panel.h"
#include "Editor/Window/PanelParts.h"
#include "Editor/Window/Terrain/TerrainTools.h"
#include "Editor/Window/Tiles/SheetPictures.h"
#include "Editor/Window/Tiles/TileTools.h"
#include "Engine/Core/File.h"
#include "Engine/Script/Script.h"
#include "Engine/World/Prefab.h"
#include "Engine/World/Transform.h"

#include <algorithm>
#include <cctype>

namespace Engine::Editor::Ui
{

Workspace::Workspace(Session& session)
	: Edited(session),
	  m_Modeller(std::make_unique<Modeller>(*this)),
	  m_TileTools(std::make_unique<TileTools>(*this)),
	  m_TerrainTools(std::make_unique<TerrainTools>(*this)),
	  m_Sheets(std::make_unique<SheetPictures>(session)),
	  m_Pictures(std::make_unique<AssetPictures>(*this))
{
	const auto& closed = Settings().ClosedPanels;
	for (size_t i = 0; i < s_PanelCount; i++)
		IsOpen[i] = std::ranges::find(closed, TextOf(static_cast<PanelId>(i)).Name) == closed.end();
}

Workspace::~Workspace() = default;

KnownProject* Workspace::Known()
{
	const std::string folder = PathToUtf8(Edited.ProjectFolder());
	if (!Edited.Project())
		return nullptr;
	std::vector<KnownProject>& projects = Settings().Projects;
	if (projects.empty() || projects.front().Folder != folder)
		return &Settings().Remember(Edited.ProjectFolder(), Edited.Project()->Name);
	return &projects.front();
}

std::optional<Json> Workspace::Run(std::string_view command, const Json& arguments, const RunOptions& options)
{
	StayAwake();
	Result<Json> answer = Edited.Run(command, arguments, options);
	if (answer)
		return answer.Take();
	Say(answer.GetError().Describe(), LogLevel::Warning);
	return {};
}

void Workspace::Say(std::string text, LogLevel level)
{
	if (level >= LogLevel::Warning)
		Log::Write(level, "Editor", text);
	LastRemark = {std::move(text), level, ImGui::GetTime()};
	StayAwake();
}

void Workspace::Select(std::vector<EntityId> entities)
{
	Edited.Select(std::move(entities));
	IsAssetInDetails = false;
	StayAwake();
}

void Workspace::SelectByClick(EntityId hit)
{
	const ImGuiIO& io = ImGui::GetIO();
	std::vector<EntityId> selected;
	if (io.KeyCtrl || io.KeyShift)
	{
		if (!hit)
			return; // Missed: no reason to lose the others.
		selected = Selected();
		const bool wasSelected = std::erase(selected, hit) > 0;
		if (!wasSelected || io.KeyShift)
			selected.push_back(hit);
	}
	else if (hit)
		selected = {hit};
	Select(std::move(selected));
}

Workspace::RagdollChoice* Workspace::PartInUse()
{
	if (!m_Part)
		return nullptr;
	const std::vector<EntityId> selected = Selected();
	const World& world = Edited.Shown();
	const Entity figure = world.Find(m_Part->Figure);
	if (selected.size() != 1 || selected[0] != m_Part->Figure || figure == Entity::None || !world.Has<Ragdoll>(figure))
		m_Part.reset();
	return m_Part ? &*m_Part : nullptr;
}

void Workspace::ChoosePart(EntityId figure, std::string joint)
{
	StayAwake();
	if (joint.empty())
	{
		m_Part.reset();
		return;
	}
	const bool isBend = m_Part && m_Part->IsBend;
	m_Part = {figure, std::move(joint), isBend};
}

void Workspace::Show(PanelId panel)
{
	IsOpen[static_cast<size_t>(panel)] = true;
	ToFront = panel;
	StayAwake();
}

void Workspace::ShowPluginPanel(const std::string& id)
{
	OpenPluginPanel(id);
	PluginToFront = id;
	StayAwake();
}

void Workspace::OpenPluginPanel(const std::string& id, bool isOpen)
{
	std::vector<std::string>& closed = Settings().ClosedPanels;
	std::erase(closed, id);
	if (!isOpen)
		closed.push_back(id);
}

bool Workspace::IsPluginPanelOpen(const std::string& id) const
{
	const std::vector<std::string>& closed = Edited.UserPreferences().ClosedPanels;
	return std::ranges::find(closed, id) == closed.end();
}

void Workspace::OpenOnPage(AssetId asset)
{
	const AssetEntry* entry = Edited.Assets().Find(asset);
	const PluginPage* page = entry ? Edited.ForWindow().PageFor(entry->Kind) : nullptr;
	if (page)
	{
		ToOpen = {.Page = page->Id, .Asset = asset};
		StayAwake();
		return;
	}
	if (!entry || !OpenInPluginPanel(*entry))
		Show(PanelId::Details);
}

bool Workspace::OpenInPluginPanel(const AssetEntry& asset)
{
	for (const PluginPanel& panel : Edited.ForWindow().Panels())
	{
		bool can = false;
		const auto ask = [&]() -> Result<void>
		{
			const Result<bool> answer = panel.CanOpen ? panel.CanOpen(asset) : Result<bool>(false);
			if (!answer)
				return answer.GetError();
			can = *answer;
			return {};
		};
		Result<void> good = Edited.CallPlugin(ask);
		if (good && !can)
			continue;
		if (good)
			good = Edited.CallPlugin([&] { return panel.Open(asset.Id); });
		if (good)
			ShowPluginPanel(panel.Id);
		else
			Say(Sentence(good.GetError().Describe()), LogLevel::Error);
		return static_cast<bool>(good);
	}
	return false;
}

void Workspace::ShowAsset(AssetId asset)
{
	AssetToShow = asset;
	Show(PanelId::Browser);
}

void Workspace::NoteUse(AssetId asset)
{
	KnownProject* project = Known();
	if (!project || !Edited.Assets().Find(asset))
		return;
	std::erase(project->RecentAssets, asset);
	project->RecentAssets.insert(project->RecentAssets.begin(), asset);
	if (project->RecentAssets.size() > Preferences::MostRecentAssets)
		project->RecentAssets.pop_back();
}

bool Workspace::CanOpenScript(AssetId script) const
{
	const AssetEntry* entry = Edited.Assets().Find(script);
	return Dialogs.OpenText && entry && entry->Kind == Script::s_AssetKind && !entry->Path.empty() &&
		   entry->Provider.empty();
}

void Workspace::OpenScript(AssetId script, int line)
{
	if (!CanOpenScript(script))
		return;
	const std::filesystem::path file = Edited.ProjectFolder() / PathFromUtf8(Edited.Assets().Find(script)->Path);
	NoteUse(script);
	Run("Script.WriteHints");
	Dialogs.OpenText(file, line);
}

Workspace::NewPlace Workspace::PlaceOfNew(const Transform& inWorld) const
{
	const World& world = Edited.Scene();
	const std::vector<Entity>& tops = world.ChildrenOf(Entity::None);
	if (tops.size() != 1 || !Edited.OpenPrefab())
		return {{}, inWorld};
	const mat4 root = WorldMatrix(world, tops[0]);
	Transform local = inWorld;
	local.Position = vec3(glm::inverse(root) * vec4(inWorld.Position, 1));
	local.Rotation = glm::normalize(glm::conjugate(FromMatrix(root).Rotation) * inWorld.Rotation);
	return {world.IdOf(tops[0]), local};
}

std::string FreePath(const Session& session, const std::string& folder, const std::string& name)
{
	return Editor::FreePath(session.ProjectFolder(), folder, name);
}

bool IsFileName(Workspace& workspace, const std::string& name)
{
	if (name.find_first_of("/\\:*?\"<>|") == std::string::npos)
		return true;
	workspace.Say("A name cannot contain any of these characters: / \\ : * ? \" < > |", LogLevel::Warning);
	return false;
}

bool CanBegin(Workspace& workspace, const Type& type, const void* content, const std::string& kind,
	const Result<void>& good, const void* before)
{
	const Result<void> can = !workspace.IsEditing()
								 ? Error{"The game is running, so nothing can be changed. Stop it first"}
							 : !good ? good
									 : workspace.Edited.Assets().ExpectAllIn(type, content, kind, before);
	if (!can)
		workspace.Say(can.GetError().Describe(), LogLevel::Warning);
	return can.IsOk();
}

namespace
{

// What other programs call it, where the name that files and scripts have would have to be explained.
constexpr std::pair<std::string_view, std::string_view> s_Shown[] = {
	{"AlignToVelocity", "Align to Velocity"},
	{"Aside", "Side Swing"},
	{"BlendsFrames", "Blend Frames"},
	{"BottomEdge", "Stretch Bottom"},
	{"BrightestExposure", "Max Exposure"},
	{"CastsShadows", "Cast Shadows"},
	{"DarkestExposure", "Min Exposure"},
	{"DepthOfField", "Depth of Field"},
	{"DetailOnSecondUv", "Detail Uses UV2"},
	{"DetailUsesVertexAlpha", "Detail Uses Vertex Alpha"},
	{"Everything", "Stretch All"},
	{"FadeSeconds", "Fade Time"},
	{"FieldOfView", "Field of View"},
	{"IsInSpace", "Spatial"},
	{"Kind", "Type"},
	{"LeftEdge", "Stretch Left"},
	{"MaxMembers", "Max Players"},
	{"MiddleColumn", "Stretch Center"},
	{"MiddleRow", "Stretch Middle"},
	{"MoonBehind", "Moon Angle"},
	{"MovesTiles", "Animate Tiles"},
	{"OcclusionOnSecondUv", "Occlusion Uses UV2"},
	{"RealTime", "Real-Time"},
	{"ReceivesDecals", "Receive Decals"},
	{"RightEdge", "Stretch Right"},
	{"ShownAt", "Preview Time"},
	{"SizeToContent", "Size to Content"},
	{"SortsByHeight", "Sort by Height"},
	{"TopEdge", "Stretch Top"},
	{"Towards", "Limit Center"},
};

} // namespace

std::string WordsOf(std::string_view name)
{
	const auto shown = std::ranges::find(s_Shown, name, &std::pair<std::string_view, std::string_view>::first);
	if (shown != std::end(s_Shown))
		return std::string(shown->second);
	// Without one that is 0. What stands in brackets is a name that somebody gave.
	name.remove_prefix(name.substr(0, name.find('[')).rfind('/') + 1);
	// "IsOrthographic", but not "Island".
	for (const std::string_view first : {"Is", "Has"})
		if (name.size() > first.size() && name.starts_with(first) &&
			std::isupper(static_cast<unsigned char>(name[first.size()])))
			name.remove_prefix(first.size());
	std::string words;
	for (size_t i = 0; i < name.size(); i++)
	{
		const auto isLarge = [&](size_t at) { return std::isupper(static_cast<unsigned char>(name[at])) != 0; };
		const auto isSmall = [&](size_t at)
		{ return at < name.size() && std::islower(static_cast<unsigned char>(name[at])); };
		const bool isNumber = name.find_first_not_of("0123456789", i) == std::string_view::npos;
		// Between "s" and "S" of CastsShadows, before the "R" of UVRect, and before the number at the end of Layer2.
		if (i > 0 && name[i - 1] != ' ' &&
			((isLarge(i) && (!isLarge(i - 1) || isSmall(i + 1))) || (isNumber && isSmall(i - 1))))
			words += ' ';
		words += name[i];
	}
	return words;
}

std::string WordsAmong(std::string_view name, const std::vector<std::string_view>& all)
{
	const std::string words = WordsOf(name);
	const size_t plugin = name.rfind('/');
	const bool isAlone =
		std::ranges::none_of(all, [&](std::string_view other) { return other != name && WordsOf(other) == words; });
	return isAlone || plugin == std::string_view::npos ? words : std::format("{} ({})", words, name.substr(0, plugin));
}

namespace
{

struct AssetLook
{
	std::string_view Kind;
	Icon Look;
	ImU32 Color; // All of one lightness, so that none shouts.
};
constexpr AssetLook s_AssetLooks[] = {
	{"Model", Icon::Cube, IM_COL32(88, 162, 198, 255)},
	{"Mesh", Icon::Mesh, IM_COL32(79, 167, 156, 255)},
	{"Material", Icon::Sphere, IM_COL32(98, 168, 111, 255)},
	{"Shader", Icon::Nodes, IM_COL32(120, 158, 206, 255)},
	{"Texture", Icon::Texture, IM_COL32(194, 95, 92, 255)},
	{"Skeleton", Icon::Person, IM_COL32(161, 127, 99, 255)},
	{"Animation", Icon::Animation, IM_COL32(201, 138, 75, 255)},
	{"AnimationGraph", Icon::States, IM_COL32(196, 118, 150, 255)},
	{"Sound", Icon::Sound, IM_COL32(201, 176, 85, 255)},
	{"ParticleEffect", Icon::Effect, IM_COL32(206, 112, 76, 255)},
	{"Terrain", Icon::Terrain, IM_COL32(168, 146, 104, 255)},
	{"Script", Icon::Script, IM_COL32(147, 174, 88, 255)},
	{"Scene", Icon::World, IM_COL32(140, 121, 206, 255)},
	{"Prefab", Icon::Prefab, IM_COL32(186, 122, 198, 255)},
	{"BakedLight", Icon::Bounce, IM_COL32(214, 178, 104, 255)},
};

const AssetLook* LookOfAsset(std::string_view kind)
{
	const auto found = std::ranges::find(s_AssetLooks, kind, &AssetLook::Kind);
	return found == std::end(s_AssetLooks) ? nullptr : found;
}

// Of the window that is drawn, as the colours are.
const WindowRegistry* s_FromPlugins = nullptr;

Icon IconFromPlugin(std::string_view name) // None: there is none.
{
	return s_FromPlugins && name.find('/') != std::string_view::npos ? IconOf(s_FromPlugins->IconFor(name))
																	 : Icon::None;
}

} // namespace

void TakeIconsFrom(const WindowRegistry* registry)
{
	s_FromPlugins = registry;
}

Icon IconOfAsset(std::string_view kind)
{
	if (const Icon own = IconFromPlugin(kind); own != Icon::None)
		return own;
	const AssetLook* look = LookOfAsset(kind);
	return look ? look->Look : Icon::File;
}

ImU32 ColorOfAsset(std::string_view kind)
{
	const AssetLook* look = LookOfAsset(kind);
	return look ? look->Color : IM_COL32(150, 154, 160, 255);
}

namespace
{

struct Telling
{
	std::string_view Component;
	Icon Look;
	const char* Kind;
};
// The first one that an entity has says what it is.
constexpr Telling s_Tellings[] = {
	{"Camera", Icon::Camera, "Camera"},
	{"Volume", Icon::Region, "Volume"},
	{"Cloud", Icon::Cloud, "Cloud"},
	{"DirectionalLight", Icon::DirectionalLight, "Directional Light"},
	{"PointLight", Icon::PointLight, "Point Light"},
	{"SpotLight", Icon::SpotLight, "Spot Light"},
	{"Atmosphere", Icon::Sun, "Atmosphere"},
	{"Sky", Icon::Sky, "Sky"},
	{"GlobalIllumination", Icon::Bounce, "Global Illumination"},
	{"PostProcessing", Icon::Contrast, "Post Processing"},
	{"Fog", Icon::Fog, "Fog"},
	{"Animator", Icon::Animation, "Animated Mesh"},
	{"Character", Icon::Person, "Character"},
	{"TileMap", Icon::Grid, "Tile Map"},
	{"Terrain", Icon::Terrain, "Terrain"},
	{"SpriteAnimator", Icon::Film, "Animated Sprite"},
	{"SpriteRenderer", Icon::Picture, "Sprite"},
	{"MeshRenderer", Icon::Mesh, "Mesh"},
	{"Decal", Icon::Decal, "Decal"},
	{"Canvas", Icon::Screen, "Canvas"},
	{"CanvasFolder", Icon::Folder, "Folder"},
	{"InputField", Icon::InputField, "Input Field"},
	{"Button", Icon::PushButton, "Button"},
	{"Text", Icon::Letters, "Text"},
	{"Stack", Icon::Column, "Stack"},
	{"Image", Icon::Picture, "Image"},
	{"ParticleSource", Icon::Effect, "Particles"},
	{"SoundSource", Icon::Sound, "Sound"},
	{"SoundListener", Icon::Sound, "Listener"},
	{"Splines", Icon::DrawSpline, "Spline"},
	{"RigidBody", Icon::Target, "Rigid Body"},
	{"Collider", Icon::Region, "Collider"},
	{"Joint", Icon::Pin, "Joint"},
	{"PhysicsRules", Icon::Gear, "Physics Rules"},
	{"Box", Icon::Frame, "Box"},
	{"Scripts", Icon::Script, "Script"},
	{"Transform", Icon::Axes, "Empty"},
};

const Telling* TellingOf(const World& world, Entity entity)
{
	const std::vector<std::string> components = world.ComponentsOf(entity);
	for (const Telling& telling : s_Tellings)
		if (std::ranges::binary_search(components, telling.Component))
			return telling.Component == "Transform" && components.size() > 1 ? nullptr : &telling;
	return nullptr;
}

// Before those of the engine: that it is a buoy says more than that it has a mesh. Of several the first one by name.
const PluginIcon* TellingFromPlugin(const World& world, Entity entity) // Null: there is none.
{
	const PluginIcon* first = nullptr;
	if (s_FromPlugins)
		for (const PluginIcon& icon : s_FromPlugins->Icons())
			if (const ComponentType* type = world.Registry().Find(icon.Name);
				type && world.TryGet(entity, *type) && (!first || icon.Name < first->Name))
				first = &icon;
	return first;
}

} // namespace

Icon IconOfComponent(std::string_view name)
{
	if (const Icon own = IconFromPlugin(name); own != Icon::None)
		return own;
	const auto found = std::ranges::find(s_Tellings, name, &Telling::Component);
	return found == std::end(s_Tellings) ? Icon::Gear : found->Component == "Transform" ? Icon::Move : found->Look;
}

Icon IconOfEntity(const World& world, Entity entity)
{
	if (const PluginIcon* own = TellingFromPlugin(world, entity))
		return IconOf(own->Icon);
	const Telling* telling = TellingOf(world, entity);
	if (telling && telling->Component != "Transform")
		return telling->Look;
	return world.ChildrenOf(entity).empty() ? telling ? telling->Look : Icon::Gear : Icon::Folder;
}

std::string KindOfEntity(const World& world, Entity entity)
{
	if (const PrefabLink* const link = world.LinkOf(entity))
		return link->Content ? link->Content->Name : "Missing Prefab";
	if (const PluginIcon* own = TellingFromPlugin(world, entity))
		return WordsOf(own->Name);
	const Telling* telling = TellingOf(world, entity);
	if (telling && telling->Component != "Transform")
		return telling->Kind;
	if (!world.ChildrenOf(entity).empty())
		return "Group";
	if (telling)
		return telling->Kind;
	const std::vector<std::string> components = world.ComponentsOf(entity);
	for (const std::string& component : components)
		if (component != "Transform")
			return WordsOf(component);
	return "Empty";
}

} // namespace Engine::Editor::Ui
