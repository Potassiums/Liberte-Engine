#include "Engine/Game/Project.h"

#include "Engine/Assets/Texture.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Product.h"
#include "Engine/Reflect/Value.h"

#include <algorithm>
#include <format>

namespace Engine
{

void Describe(StructBuilder<PluginUse>& type)
{
	type.Name("PluginUse");
	type.Field("Id", &PluginUse::Id, {.Note = "Plugin.List has those there are", .IsRequired = true});
	type.Field("Version", &PluginUse::Version, {.Note = "At least this one is needed"});
	type.Field("SettingsVersion", &PluginUse::SettingsVersion, {.Min = 1});
	type.Field("Settings", &PluginUse::Settings,
		{.Note = "Plugin.SetForProject changes them, and Plugin.Read describes them"});
}

void Describe(StructBuilder<WindowSettings>& type)
{
	type.Name("WindowSettings");
	type.Field("Width", &WindowSettings::Width,
		{.Note = "It is as much larger as the player's screen shows everything larger",
			.Unit = "pixels",
			.Min = 160,
			.Max = 16384});
	type.Field("Height", &WindowSettings::Height, {.Unit = "pixels", .Min = 90, .Max = 16384});
	type.Field("IsFullScreen", &WindowSettings::IsFullScreen,
		{.Note = "Begins on the whole screen. Alt and Enter change that at any time"});
	type.Field("IsResizable", &WindowSettings::IsResizable, {.Note = "Whether the player can make it larger"});
	type.Field("VerticalSync", &WindowSettings::VerticalSync,
		{.Note = "Shows as many pictures as the screen does. Otherwise as many as the graphics card can draw. It does "
				 "not count in the editor"});
	type.Field("Icon", &WindowSettings::Icon,
		{.Note = "A square picture for the program and its window. Without one it has the engine's",
			.AssetKind = Texture::s_AssetKind});
}

void Describe(StructBuilder<ProjectSettings>& type)
{
	type.Name("ProjectSettings");
	type.Field("Name", &ProjectSettings::Name, {.Note = "What the game is called", .IsRequired = true});
	type.Field("StartScene", &ProjectSettings::StartScene,
		{.Note = "The scene the game begins with, as its path in the project: Scenes/Main.scene"});
	type.Field("StepsPerSecond", &ProjectSettings::StepsPerSecond,
		{.Note = "How often the simulation takes a step, whatever the frame rate is", .Min = 1, .Max = 1000});
	type.Field(
		"Window", &ProjectSettings::Window, {.Note = "Of the game when it is exported, or played in a new window"});
	type.Field("Input", &ProjectSettings::Input);
	type.Field("CollisionLayers", &ProjectSettings::CollisionLayers,
		{.Note = "What Collider.Layer can name: say here what passes through what"});
	type.Field("Audio", &ProjectSettings::Audio, {.Note = "How loud it is, and what SoundSource.Group can name"});
	type.Field("Graphics", &ProjectSettings::Graphics,
		{.Note = "What it asks of the graphics card. Scripts change it with Graphics.Set while the game is played"});
	type.Field("Network", &ProjectSettings::Network, {.Note = "Who can play together over the network"});
	type.Field("Plugins", &ProjectSettings::Plugins, {.Note = "What it needs. Plugin.Use changes that"});
	type.Check(
		[](const ProjectSettings& settings) -> Result<void>
		{
			if (settings.Name.empty())
				return Error{"Name must not be empty"};
			for (auto at = settings.Plugins.begin(); at != settings.Plugins.end(); ++at)
				if (std::find_if(
						settings.Plugins.begin(), at, [&](const PluginUse& use) { return use.Id == at->Id; }) != at)
					return Error{std::format("Plugins names '{}' twice", at->Id)};
			return CheckLayers(settings.CollisionLayers);
		});
}

static Result<ProjectFile> ReadProject(const Json& json)
{
	const auto member = [&](const char* name) { return json.Find(name) ? *json.Find(name) : Json(); };
	if (!json.IsObject() || member("kind") != Json("Project"))
		return json.ErrorHere("this is no project file: \"kind\" has to be \"Project\"");
	const Json format = member("format"), version = member("version");
	if (!format.IsInteger() || format.AsInteger() < 1)
		return json.ErrorHere("\"format\" has to be a whole number of at least 1");
	if (format.AsInteger() > s_ProjectFormat)
		return format.ErrorHere(
			std::format("the project has format {}; this program reads up to {}", format.AsInteger(), s_ProjectFormat));
	if (!version.IsInteger() || version.AsInteger() < 1 || version.AsInteger() > 1'000'000)
		return json.ErrorHere("\"version\" has to be a whole number of at least 1");
	const Json engine = member("engine");
	if (json.Find("engine") && !engine.IsString())
		return engine.ErrorHere("\"engine\" has to be a text: the version that wrote the file");
	for (const Json::Member& known : json.AsObject())
		if (known.Name != "kind" && known.Name != "format" && known.Name != "engine" && known.Name != "version" &&
			known.Name != "settings")
			return known.Value.ErrorHere(std::format("\"{}\" does not belong here", known.Name));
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
