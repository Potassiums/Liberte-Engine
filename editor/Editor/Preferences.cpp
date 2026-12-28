#include "Editor/Preferences.h"

#include "Engine/Animation/Animation.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Log.h"
#include "Engine/Interface/InterfaceComponents.h"
#include "Engine/Reflect/Value.h"

#include <algorithm>
#include <chrono>
#include <functional>
#include <optional>
#include <thread>

namespace Engine::Editor
{

void Describe(StructBuilder<ViewportOverlays>& type)
{
	type.Name("ViewportOverlays");
	type.Field("Handles", &ViewportOverlays::Handles,
		{.Note = "The gizmos and outlines of the selection, icons for items without a surface, and everything that "
				 "plugins show in the viewport"});
	type.Field("Grid", &ViewportOverlays::Grid);
	type.Field("Colliders", &ViewportOverlays::Colliders, {.Note = "Green for solid colliders, yellow for triggers"});
	type.Field("NavigationGizmo", &ViewportOverlays::NavigationGizmo);
	type.Field("Compass", &ViewportOverlays::Compass);
	type.Field("CameraPreview", &ViewportOverlays::CameraPreview,
		{.Note = "The view of the selected camera, in a corner of the viewport"});
	type.Field("CameraPreviewWidth", &ViewportOverlays::CameraPreviewWidth,
		{.Note = "Its share of the viewport's width, if there is enough space. 0: the default size",
			.Min = 0,
			.Max = 0.7}); // WidestCameraPreview, as it is written in a file.
	type.Field("CameraPreviewShape", &ViewportOverlays::CameraPreviewShape,
		{.Note = "Its width divided by its height, such as 1.33 for 4:3. 0: 16:9",
			.Min = 0,
			.Max = ViewportOverlays::LongestCameraPreview});
	type.Field("FrameTime", &ViewportOverlays::FrameTime);
	type.Field("HiddenParts", &ViewportOverlays::HiddenParts,
		{.Note = "The viewport parts of plugins that are hidden, each as <plugin>/<Part>. Plugin.Read lists them as "
				 "ViewportParts"});
}

float ViewportOverlays::ShapeOfCameras() const
{
	return CameraPreviewShape > 0 ? CameraPreviewShape : Canvas::UsualSize.x / Canvas::UsualSize.y;
}

void Describe(EnumBuilder<EditMode>& type)
{
	type.Name("EditMode")
		.Value("Selection", EditMode::Selection, "For selecting and changing what is there")
		.Value("Modelling", EditMode::Modelling, "For making shapes and meshes")
		.Value("Tiles", EditMode::Tiles, "For painting tile maps")
		.Value("Terrain", EditMode::Terrain, "For sculpting and painting terrain. Not available in a flat scene");
}

void Describe(EnumBuilder<PlayMode>& type)
{
	type.Name("PlayMode")
		.Value("Viewport", PlayMode::Viewport,
			"Through the game's camera, with the keyboard and the mouse controlling the game")
		.Value("Window", PlayMode::Window, "The same in a separate window, whose size is in the project's settings")
		.Value("Simulate", PlayMode::Simulate, "The game runs without a player, while the user flies around in it");
}

void Describe(EnumBuilder<WindowPage>& type)
{
	type.Name("WindowPage")
		.Value("General", WindowPage::General, "The Content Browser, the Output Log and the History")
		.Value("Shader", WindowPage::Shader, "The Shader Editor")
		.Value("Animation", WindowPage::Animation, "The Timeline, the Animation Graph and the State Machine")
		.Value("Interface", WindowPage::Interface, "What the game shows on the screen: menus, bars and texts")
		.Value("Effects", WindowPage::Effects, "VFX: particle effects");
}

void Describe(EnumBuilder<TextEditor>& type)
{
	type.Name("TextEditor")
		.Value("Automatic", TextEditor::Automatic,
			"The program that this computer uses for .lua files, otherwise a known editor")
		.Value("VisualStudioCode", TextEditor::VisualStudioCode)
		.Value("VisualStudio", TextEditor::VisualStudio)
		.Value("Rider", TextEditor::Rider)
		.Value("Other", TextEditor::Other, "The program that ScriptProgram names");
}

void Describe(StructBuilder<CanvasSettings>& type)
{
	type.Name("CanvasSettings");
	type.Field("Grid", &CanvasSettings::Grid);
	type.Field("Snap", &CanvasSettings::Snap, {.Note = "Snaps nodes to the grid while they are moved"});
	type.Field("Step", &CanvasSettings::Step,
		{.Note = "The distance between two grid lines", .Unit = "points", .Min = 5, .Max = 100});
	type.Field("Minimap", &CanvasSettings::Minimap);
	type.Field("Side", &CanvasSettings::Side, {.Note = "The preview and the parameters beside the nodes"});
	type.Field("Code", &CanvasSettings::Code, {.Note = "The HLSL that is generated from the nodes"});
}

void Describe(StructBuilder<InterfaceSettings>& type)
{
	type.Name("InterfaceSettings");
	type.Field("Snap", &InterfaceSettings::Snap,
		{.Note = "Snaps items to the following targets while they are moved, resized or drawn"});
	type.Field("SnapItems", &InterfaceSettings::SnapItems, {.Note = "The edges and centers of other items"});
	type.Field("SnapCanvas", &InterfaceSettings::SnapCanvas, {.Note = "The edges and the center of the Canvas"});
	type.Field("SnapGrid", &InterfaceSettings::SnapGrid, {.Note = "A grid, where no other target is near"});
	type.Field("GridStep", &InterfaceSettings::GridStep,
		{.Note = "The distance between two lines of that grid, in units of the Canvas", .Min = 1, .Max = 1000});
	type.Field("OutlinerWidth", &InterfaceSettings::OutlinerWidth,
		{.Note = "The width of the page's own outliner",
			.Unit = "points",
			.Min = InterfaceSettings::LeastOutliner,
			.Max = InterfaceSettings::MostOutliner});
}

void Describe(StructBuilder<EffectSettings>& type)
{
	type.Name("EffectSettings");
	type.Field("Side", &EffectSettings::Side, {.Note = "The properties of the selection, beside the emitters"});
}

void Describe(StructBuilder<TerrainSettings>& type)
{
	type.Name("TerrainSettings");
	type.Field("Size", &TerrainSettings::Size,
		{.Note = "The radius of the brush",
			.Unit = "m",
			.Min = TerrainSettings::SmallestSize,
			.Max = TerrainSettings::LargestSize});
	type.Field("Falloff", &TerrainSettings::Falloff,
		{.Note = "The share of the brush over which it fades out, from the edge inward", .Min = 0, .Max = 1});
	type.Field("Strength", &TerrainSettings::Strength,
		{.Note = "How quickly the brush changes heights", .Min = 0.01, .Max = 1});
	type.Field("PaintStrength", &TerrainSettings::PaintStrength,
		{.Note = "How quickly the brush paints a layer", .Min = 0.01, .Max = 1});
	type.Field("SmoothScale", &TerrainSettings::SmoothScale,
		{.Note = "Smooth removes bumps that are narrower than this. 0: narrower than a quarter of the brush",
			.Unit = "m",
			.Min = 0});
	type.Field("NoiseScale", &TerrainSettings::NoiseScale,
		{.Note = "The width of the bumps that Noise makes", .Unit = "m", .Min = 0.1});
}

void Describe(StructBuilder<TimelineSettings>& type)
{
	type.Name("TimelineSettings");
	type.Field("Clips", &TimelineSettings::Clips, {.Note = "The list of clips on the left"});
	type.Field("Side", &TimelineSettings::Side, {.Note = "The character and the values of the joint on the right"});
	type.Field(
		"Snap", &TimelineSettings::Snap, {.Note = "Snaps keys to the following three targets while they are moved"});
	type.Field("SnapFrames", &TimelineSettings::SnapFrames, {.Note = "Whole frames"});
	type.Field("SnapKeys", &TimelineSettings::SnapKeys, {.Note = "The times of other keys"});
	type.Field("SnapValues", &TimelineSettings::SnapValues, {.Note = "The values of the keys beside them"});
	type.Field("Keys", &TimelineSettings::Keys,
		{.Note = "The height of the keyframe area above the curves", .Unit = "points", .Min = 60});
}

void Describe(StructBuilder<GraphSettings>& type)
{
	type.Name("GraphSettings");
	type.Field("GraphSide", &GraphSettings::GraphSide,
		{.Note = "The character and the settings of a node, beside the Animation Graph"});
	type.Field("StatesSide", &GraphSettings::StatesSide,
		{.Note = "The character and the settings of a state or a transition, beside the State Machine"});
	type.Field("Parameters", &GraphSettings::Parameters, {.Note = "Whether the box with the parameters is expanded"});
}

void Describe(StructBuilder<WindowPlace>& type)
{
	type.Name("WindowPlace");
	type.Field("X", &WindowPlace::X);
	type.Field("Y", &WindowPlace::Y);
	type.Field("Width", &WindowPlace::Width, {.Min = 0});
	type.Field("Height", &WindowPlace::Height, {.Min = 0});
	type.Field("IsMaximized", &WindowPlace::IsMaximized);
}

void Describe(StructBuilder<FolderMark>& type)
{
	type.Name("FolderMark");
	type.Field("Folder", &FolderMark::Folder, {.Note = "Relative to the project's folder"});
	type.Field("Icon", &FolderMark::Icon);
	type.Field("Color", &FolderMark::Color, {.Note = "#c86432. Empty: gray"});
}

void Describe(StructBuilder<KnownProject>& type)
{
	type.Name("KnownProject");
	type.Field("Folder", &KnownProject::Folder, {.Note = "The full path"});
	type.Field("Name", &KnownProject::Name);
	type.Field("LastScene", &KnownProject::LastScene, {.Note = "Relative to the project's folder"});
	type.Field("ExportFolder", &KnownProject::ExportFolder,
		{.Note = "The last folder that the game was exported to, as a full path"});
	type.Field("Opened", &KnownProject::Opened, {.Note = "When it was last opened, in seconds since 1970", .Min = 0});
	type.Field("Marks", &KnownProject::Marks,
		{.Note = "How the project's folders look in the Content Browser", .KeyedBy = "Folder"});
	type.Field("Favorites", &KnownProject::Favorites, {.AssetKind = AnyAssetKind});
	type.Field("RecentAssets", &KnownProject::RecentAssets, {.AssetKind = AnyAssetKind});
}

void Describe(StructBuilder<LockedClip>& type)
{
	type.Name("LockedClip");
	type.Field("Folder", &LockedClip::Folder, {.Note = "The full path of the project's folder"});
	type.Field("Clip", &LockedClip::Clip, {.AssetKind = Animation::s_AssetKind});
}

void Describe(StructBuilder<Preferences>& type)
{
	type.Name("Preferences");
	type.Field("InterfaceSize", &Preferences::InterfaceSize,
		{.Note = "The size of the interface, relative to the size that suits the screen", .Min = 0.5, .Max = 3});
	type.Field("Mode", &Preferences::Mode, {.Note = "The current editor mode"});
	type.Field("Tool", &Preferences::Tool, {.Note = "The current gizmo tool in the viewport"});
	type.Field("Axes", &Preferences::Axes, {.Note = "The directions of the gizmo's axes"});
	type.Field("Pivot", &Preferences::Pivot, {.Note = "The point that several items are rotated and scaled around"});
	type.Field("Snapping", &Preferences::Snapping);
	type.Field("AllLighting", &Preferences::AllLighting);
	type.Field("FlightSpeed", &Preferences::FlightSpeed,
		{.Note = "How fast the camera flies through the scene",
			.Unit = "m/s",
			.Min = Preferences::SlowestFlight,
			.Max = Preferences::FastestFlight});
	type.Field("Overlays", &Preferences::Overlays);
	type.Field("Play", &Preferences::Play);
	type.Field("MutesGames", &Preferences::MutesGames,
		{.Note = "Mutes games that are played in the editor. Sounds that are previewed can still be heard"});
	type.Field("BadNetwork", &Preferences::BadNetwork,
		{.Note = "The network problems that are simulated for games in the editor. Network.SetConditions sets them"});
	type.Field("ScriptEditor", &Preferences::ScriptEditor, {.Note = "The program that scripts are opened with"});
	type.Field("ScriptProgram", &Preferences::ScriptProgram,
		{.Note = "The full path of a program. Only used if ScriptEditor is Other"});
	type.Field("TileSize", &Preferences::TileSize,
		{.Note = "The size of the thumbnails in the Content Browser", .Unit = "points", .Min = 48, .Max = 256});
	type.Field(
		"HasTiles", &Preferences::HasTiles, {.Note = "Whether the Content Browser shows thumbnails instead of a list"});
	type.Field("FoldersWidth", &Preferences::FoldersWidth,
		{.Note = "The width of the folder tree in the Content Browser", .Unit = "points", .Min = 80, .Max = 800});
	type.Field("NamesWidth", &Preferences::NamesWidth,
		{.Note = "The share of a panel's width that property names take up", .Min = 0.15, .Max = 0.8});
	type.Field("Page", &Preferences::Page, {.Note = "The height of the panels below the viewport"});
	type.Field("PluginPage", &Preferences::PluginPage,
		{.Note = "A page of a plugin, as <plugin>/<Page>. It is shown instead of Page while the plugin is active"});
	type.Field("Canvas", &Preferences::Canvas, {.Note = "The view settings of every canvas with nodes or states"});
	type.Field("Interface", &Preferences::Interface);
	type.Field("Effects", &Preferences::Effects);
	type.Field("Terrain", &Preferences::Terrain);
	type.Field("Timeline", &Preferences::Timeline);
	type.Field("Graph", &Preferences::Graph);
	type.Field("Window", &Preferences::Window);
	type.Field("Layout", &Preferences::Layout, {.Note = "Where the panels are. Empty: the default layout"});
	type.Field("ClosedPanels", &Preferences::ClosedPanels,
		{.Note = "Closed plugin panels, each as <plugin>/<Panel>. All others are open"});
	type.Field("Projects", &Preferences::Projects, {.Note = "The most recent one first", .KeyedBy = "Folder"});
	type.Field(
		"LockedClips", &Preferences::LockedClips, {.Note = "Clips in model files that the Timeline leaves unchanged"});
}

KnownProject& Preferences::Remember(const std::filesystem::path& folder, const std::string& name)
{
	const std::string path = PathToUtf8(folder);
	const auto found = std::ranges::find(Projects, path, &KnownProject::Folder);
	KnownProject project = found == Projects.end() ? KnownProject{.Folder = path} : std::move(*found);
	project.Name = name;
	project.Opened =
		std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
	if (found != Projects.end())
		Projects.erase(found);
	Projects.insert(Projects.begin(), std::move(project));
	if (Projects.size() > MostProjects)
		Projects.resize(MostProjects);
	return Projects.front();
}

// Without the fields that its type does not have.
static Json OnlyKnown(const Type& type, const Json& value)
{
	if (type.Kind == TypeKind::List && value.IsArray())
	{
		Json out = Json::MakeArray();
		for (const Json& one : value.AsArray())
			out.Append(OnlyKnown(*type.Element, one));
		return out;
	}
	if (type.Kind != TypeKind::Struct || !value.IsObject())
		return value;
	Json out = Json::MakeObject();
	for (const Json::Member& member : value.AsObject())
		if (const Field* field = type.FindField(member.Name))
			out.Set(member.Name, OnlyKnown(*field->ValueType, member.Value));
	return out;
}

// What was wrong in the file, as if it had been set: so the next time it is saved it is replaced.
static void AddRefused(Json& saved, const Json& refused)
{
	for (const Json::Member& member : refused.AsObject())
	{
		Json& there = *saved.Find(member.Name);
		if (there.IsObject() && member.Value.IsObject())
			AddRefused(there, member.Value);
		else if (there.IsArray() && member.Value.IsArray())
			for (const Json& one : member.Value.AsArray())
				there.Append(one);
		else
			there = member.Value;
	}
}

// Several editors that save at once would write over each other. It is a folder because only one of them can make it.
class SettingsLock
{
public:
	explicit SettingsLock(const std::filesystem::path& file)
		: m_Folder(file)
	{
		m_Folder += ".lock";
		std::error_code code;
		std::filesystem::create_directories(file.parent_path(), code);
		// Whoever has it needs a few milliseconds. It is better to save without it than to keep the user waiting.
		for (int i = 0, refusals = 0; i < 50 && refusals < 5; i++)
		{
			m_IsHeld = std::filesystem::create_directory(m_Folder, code);
			if (m_IsHeld)
				return;
			const auto made = std::filesystem::last_write_time(m_Folder, code);
			if (code) // It has just gone, or nothing can be made here at all.
				refusals++;
			else if (std::filesystem::file_time_type::clock::now() - made > std::chrono::seconds(10))
				std::filesystem::remove(m_Folder, code); // Its editor has crashed.
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		}
	}
	~SettingsLock()
	{
		std::error_code code;
		if (m_IsHeld)
			std::filesystem::remove(m_Folder, code);
	}
	SettingsLock(const SettingsLock&) = delete;
	SettingsLock& operator=(const SettingsLock&) = delete;

private:
	std::filesystem::path m_Folder;
	bool m_IsHeld = false;
};

// Nothing if there is no file yet. Others may have it open for a moment, for example to look for viruses.
static Result<std::optional<std::string>> ReadSettings(const std::filesystem::path& path)
{
	std::error_code code;
	for (int i = 0;; i++)
	{
		if (path.empty() || (!std::filesystem::exists(path, code) && !code))
			return std::optional<std::string>();
		Result<std::string> text = ReadTextFile(path);
		if (text)
			return std::optional(text.Take());
		if (i == 10)
			return text.GetError();
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}
}

Preferences LoadPreferences(const std::filesystem::path& path, Json* saved)
{
	Preferences preferences;
	Json refused = Json::MakeObject();
	const Type& type = TypeOf<Preferences>();
	const auto read = [&](const Json& json)
	{
		// One by one, so that a single one that is wrong does not take the others with it. Those that this editor does
		// not know, because it is older or newer than the one that wrote them, are nothing the user has to hear of.
		const auto set = [&](const std::string& name, const Json& value)
		{
			const Result<void> good = SetFields(type, &preferences, Json::MakeObject({{name, value}}), "Preferences");
			if (!good)
				Log::Warning("Editor", "One of your settings was ignored: {}", good.GetError().Describe());
			return good.IsOk();
		};
		for (const Json::Member& member : json.AsObject())
		{
			const Field* field = type.FindField(member.Name);
			if (!field)
				continue;
			if (member.Name == "Projects" && member.Value.IsArray())
			{
				Json wrong = Json::MakeArray();
				for (const Json& one : member.Value.AsArray())
				{
					Result<KnownProject> project =
						FromJson<KnownProject>(OnlyKnown(TypeOf<KnownProject>(), one), "Projects");
					if (project)
					{
						preferences.Projects.push_back(project.Take());
						continue;
					}
					Log::Warning(
						"Editor", "One of your recent projects was ignored: {}", project.GetError().Describe());
					wrong.Append(one);
				}
				refused.Set(field->Name, std::move(wrong));
			}
			else if (field->ValueType->Kind != TypeKind::Struct || !member.Value.IsObject())
			{
				if (!set(member.Name, member.Value))
					refused.Set(field->Name, member.Value);
			}
			else // Those that belong together, such as all of one page.
			{
				Json wrong = Json::MakeObject();
				for (const Json::Member& part : member.Value.AsObject())
					if (const Field* own = field->ValueType->FindField(part.Name);
						own && !set(member.Name + "." + part.Name, part.Value))
						wrong.Set(own->Name, part.Value);
				refused.Set(field->Name, std::move(wrong));
			}
		}
	};

	const Result<std::optional<std::string>> text = ReadSettings(path);
	const Result<Json> json = text ? ReadJson(text->value_or("{}"), PathToUtf8(path)) : Result<Json>(text.GetError());
	if (!json)
		Log::Warning(
			"Editor", "Your settings could not be read, so the defaults are used. {}", json.GetError().Describe());
	else if (json->IsObject())
		read(*json);
	if (saved)
	{
		*saved = ToJson(preferences);
		AddRefused(*saved, refused);
	}
	return preferences;
}

Result<void> SavePreferences(const std::filesystem::path& path, const Preferences& preferences)
{
	return WriteJsonFile(path, ToJson(preferences));
}

static void TakeChanges(const Type& type, Json& file, const Json& now, const Json& before);

// The same thing in a list: what has the same key, or else what is equal.
static const Json* FindSame(const Json& list, const Json& element, const std::string& key)
{
	const Json* name = element.Find(key);
	const auto found = std::ranges::find_if(list.AsArray(),
		[&](const Json& one)
		{
			const Json* own = one.Find(key);
			return name && own ? *own == *name : one == element;
		});
	return found == list.AsArray().end() ? nullptr : &*found;
}

// A list whose elements were added, changed and removed by this editor as well as by others.
static Json JoinLists(const Field& field, const Json& file, const Json& now, const Json& before)
{
	const Type& element = *field.ValueType->Element;
	Json out = Json::MakeArray();
	for (const Json& one : now.AsArray())
	{
		const Json *was = FindSame(before, one, field.KeyedBy), *other = FindSame(file, one, field.KeyedBy);
		if (!other)
		{
			if (!was || *was != one) // Else another editor has removed it.
				out.Append(one);
			continue;
		}
		Json joined = *other;
		if (one.IsObject())
			TakeChanges(element, joined, one, was ? *was : ToJson(element, AnyValue(element).Data()));
		out.Append(std::move(joined));
	}
	for (const Json& one : file.AsArray())
	{
		if (FindSame(now, one, field.KeyedBy))
			continue;
		// It was removed here. It stays all the same if another editor has changed it since.
		const Json* was = FindSame(before, one, field.KeyedBy);
		const auto isOther = [&](const Json::Member& member)
		{
			const Json* there = one.Find(member.Name);
			return there && *there != member.Value;
		};
		if (!was || (was->IsObject() && std::ranges::any_of(was->AsObject(), isOther)))
			out.Append(one);
	}
	return out;
}

// Puts into `file` what is not as it was `before`.
static void TakeChanges(const Type& type, Json& file, const Json& now, const Json& before)
{
	for (const Json::Member& member : now.AsObject())
	{
		const Field& field = *type.FindField(member.Name);
		const Json* was = before.Find(member.Name);
		Json* there = file.Find(member.Name);
		const TypeKind kind = field.ValueType->Kind;
		if (!was || !there)
			file.Set(member.Name, member.Value);
		else if (*was == member.Value)
			continue;
		else if (kind == TypeKind::List && was->IsArray() && there->IsArray())
			*there = JoinLists(field, *there, member.Value, *was);
		// Half of one window's place and half of another's would be one that no window ever had.
		else if (kind == TypeKind::Struct && field.ValueType != &TypeOf<WindowPlace>() && was->IsObject() &&
				 there->IsObject())
			TakeChanges(*field.ValueType, *there, member.Value, *was);
		else
			*there = member.Value;
	}
}

// Several editors together may know more projects than one of them.
static void ShortenLists(Json& file)
{
	Json* projects = file.Find("Projects");
	if (!projects || !projects->IsArray())
		return;
	Json::Array& all = projects->AsArray();
	std::ranges::stable_sort(all, std::greater(),
		[](const Json& project)
		{
			const Json* opened = project.Find("Opened");
			return opened && opened->IsInteger() ? opened->AsInteger() : int64_t(0);
		});
	all.resize(std::min(all.size(), Preferences::MostProjects));
	for (Json& project : all)
		if (Json* recent = project.Find("RecentAssets"); recent && recent->IsArray())
			recent->AsArray().resize(std::min(recent->AsArray().size(), Preferences::MostRecentAssets));
}

Result<void> SaveChangedPreferences(const std::filesystem::path& path, const Json& now, const Json& before)
{
	const SettingsLock lock(path);
	const Result<std::optional<std::string>> text = ReadSettings(path);
	if (!text) // There may be a lot in it that others have set.
		return text.GetError();
	Result<Json> file = text->has_value() ? ReadJson(**text) : Json();
	if (!file || !file->IsObject()) // There is none yet, or nobody can make anything of it.
		return WriteJsonFile(path, now);
	TakeChanges(TypeOf<Preferences>(), *file, now, before);
	ShortenLists(*file);
	return WriteJsonFile(path, *file);
}

} // namespace Engine::Editor
