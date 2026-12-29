#include "Engine/Game/Project.h"

#include "Engine/Assets/Texture.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Product.h"
#include "Engine/Reflect/Value.h"

#include <algorithm>
#include <format>
#include <unordered_set>

namespace Engine
{

void Describe(StructBuilder<PluginUse>& type)
{
	type.Name("PluginUse");
	type.Field("Id", &PluginUse::Id, {.Note = "Plugin.List returns the available ones", .IsRequired = true});
	type.Field("Version", &PluginUse::Version, {.Note = "The minimum version"});
	type.Field("SettingsVersion", &PluginUse::SettingsVersion, {.Min = 1});
	type.Field("Settings", &PluginUse::Settings,
		{.Note = "Plugin.SetForProject changes them, and Plugin.Read describes them"});
}

void Describe(StructBuilder<WindowSettings>& type)
{
	type.Name("WindowSettings");
	type.Field("Width", &WindowSettings::Width,
		{.Note = "It is scaled by the display scaling of the player's screen",
			.Unit = "pixels",
			.Min = 160,
			.Max = 16384});
	type.Field("Height", &WindowSettings::Height, {.Unit = "pixels", .Min = 90, .Max = 16384});
	type.Field("IsFullScreen", &WindowSettings::IsFullScreen,
		{.Note = "Starts in full screen. Alt and Enter switch it at any time"});
	type.Field("IsResizable", &WindowSettings::IsResizable, {.Note = "Whether the player can resize it"});
	type.Field("VerticalSync", &WindowSettings::VerticalSync,
		{.Note = "Limits the frame rate to that of the screen. Otherwise it is as high as the graphics card allows. "
				 "Not used in the editor"});
	type.Field("Icon", &WindowSettings::Icon,
		{.Note = "A square image for the program and its window. Without one the engine's icon is used",
			.AssetKind = Texture::s_AssetKind});
}

void Describe(StructBuilder<ProjectSettings>& type)
{
	type.Name("ProjectSettings");
	type.Field("Name", &ProjectSettings::Name, {.Note = "The name of the game", .IsRequired = true});
	type.Field("StartScene", &ProjectSettings::StartScene,
		{.Note = "The scene that the game starts with, as its path in the project: Scenes/Main.scene"});
	type.Field("StepsPerSecond", &ProjectSettings::StepsPerSecond,
		{.Note = "The number of simulation steps per second, regardless of the frame rate", .Min = 1, .Max = 1000});
	type.Field("Window", &ProjectSettings::Window,
		{.Note = "The window of the game when it is exported, or played in a new window"});
	type.Field("Input", &ProjectSettings::Input);
	type.Field("CollisionLayers", &ProjectSettings::CollisionLayers,
		{.Note = "The layers for Collider.Layer: define here what collides with what"});
	type.Field("Audio", &ProjectSettings::Audio, {.Note = "The overall volume, and the groups for SoundSource.Group"});
	type.Field("Graphics", &ProjectSettings::Graphics,
		{.Note = "The graphics settings. Scripts can change them with Graphics.Set while the game is running"});
	type.Field("Network", &ProjectSettings::Network, {.Note = "Settings for playing together over the network"});
	type.Field("Replacements", &ProjectSettings::Replacements,
		{.Note = "Assets that others take the place of, wherever they are used. Asset.Replace changes them"});
	type.Field("Plugins", &ProjectSettings::Plugins, {.Note = "The plugins that it needs. Plugin.Use changes them"});
	type.Check(
		[](const ProjectSettings& settings) -> Result<void>
		{
			if (settings.Name.empty())
				return Error{"Name cannot be empty"};
			for (auto at = settings.Plugins.begin(); at != settings.Plugins.end(); ++at)
				if (std::find_if(
						settings.Plugins.begin(), at, [&](const PluginUse& use) { return use.Id == at->Id; }) != at)
					return Error{std::format("Plugins contains '{}' twice", at->Id)};
			std::unordered_set<AssetId> replaced;
			for (const AssetReplacement& one : settings.Replacements)
				if (!replaced.insert(one.Asset).second)
					return Error{std::format("Replacements contains the asset {} twice", one.Asset.ToText())};
			return CheckLayers(settings.CollisionLayers);
		});
}

static Result<ProjectFile> ReadProject(const Json& json)
{
	const auto member = [&](const char* name) { return json.Find(name) ? *json.Find(name) : Json(); };
	if (!json.IsObject() || member("kind") != Json("Project"))
		return json.ErrorHere("this is not a project file: \"kind\" has to be \"Project\"");
	const Json format = member("format"), version = member("version");
	if (!format.IsInteger() || format.AsInteger() < 1)
		return json.ErrorHere("\"format\" has to be a whole number of at least 1");
	if (format.AsInteger() > s_ProjectFormat)
		return format.ErrorHere(std::format(
			"the project has format {}, but this program reads up to {}", format.AsInteger(), s_ProjectFormat));
	if (!version.IsInteger() || version.AsInteger() < 1 || version.AsInteger() > 1'000'000)
		return json.ErrorHere("\"version\" has to be a whole number of at least 1");
	const Json engine = member("engine");
	if (json.Find("engine") && !engine.IsString())
		return engine.ErrorHere("\"engine\" has to be a text: the version that wrote the file");
	for (const Json::Member& known : json.AsObject())
		if (known.Name != "kind" && known.Name != "format" && known.Name != "engine" && known.Name != "version" &&
			known.Name != "settings")
			return known.Value.ErrorHere(std::format("\"{}\" is not allowed here", known.Name));
	ProjectFile file;
	if (engine.IsString())
		file.EngineVersion = engine.AsString();
	const Result<void> good = FromVersionedJson(TypeOf<ProjectSettings>(), &file.Settings,
		static_cast<int>(version.AsInteger()), member("settings"), "settings");
	if (!good)
		return good.GetError();
	return file;
}

Result<ProjectFile> ReadProjectFile(const std::filesystem::path& path, const FileSource* from)
{
	const Result<Json> json = ReadJsonFile(path, from);
	if (!json)
		return json.GetError();
	Result<ProjectFile> file = ReadProject(*json);
	if (file)
		return file;
	Error error = file.GetError();
	error.File = PathToUtf8(path);
	return error;
}

Result<ProjectSettings> LoadProjectFile(const std::filesystem::path& path)
{
	Result<ProjectFile> file = ReadProjectFile(path);
	if (!file)
		return file.GetError();
	return std::move(file->Settings);
}

Json MakeProjectFile(const ProjectSettings& settings)
{
	return Json::MakeObject({{"format", s_ProjectFormat}, {"kind", "Project"}, {"engine", ProductVersion},
		{"version", TypeOf<ProjectSettings>().Version}, {"settings", ToJson(settings)}});
}

Result<void> SaveProjectFile(const std::filesystem::path& path, const ProjectSettings& settings)
{
	return WriteJsonFile(path, MakeProjectFile(settings));
}

std::vector<std::string> FindScenes(const std::filesystem::path& project)
{
	std::vector<std::string> scenes;
	std::error_code code;
	std::filesystem::recursive_directory_iterator at(
		project, std::filesystem::directory_options::skip_permission_denied, code);
	for (const std::filesystem::recursive_directory_iterator end; !code && at != end; at.increment(code))
	{
		std::error_code ignored;
		const std::string name = PathToUtf8(at->path().filename());
		if ((name.starts_with('.') || (at.depth() == 0 && name == s_PluginsFolder)) && at->is_directory(ignored))
			at.disable_recursion_pending();
		else if (at->path().extension() == ".scene")
			scenes.push_back(PathToUtf8(at->path().lexically_relative(project)));
	}
	std::ranges::sort(scenes);
	return scenes;
}

} // namespace Engine
