#pragma once
// A project: a folder with a file of settings in it. Everything the project consists of lies in that folder, and is
// named by its path from there, with forward slashes.
#include "Engine/Assets/Replacement.h"
#include "Engine/Audio/AudioComponents.h"
#include "Engine/Input/InputMap.h"
#include "Engine/Network/GameNetwork.h"
#include "Engine/Physics/PhysicsComponents.h"
#include "Engine/Render/GraphicsSettings.h"

#include <filesystem>
#include <string>

namespace Engine
{

inline constexpr const char* s_ProjectFileName = "Project.json";
inline constexpr int s_ProjectFormat = 1;

// A plugin that the project needs.
struct PluginUse
{
	std::string Id;
	std::string Version; // The one it was last used with. An older one is not loaded, because it may not know the data.
	int SettingsVersion = 1;
	Json Settings; // What the plugin has set for this project; it alone knows what they are. Null: nothing.

	bool operator==(const PluginUse&) const = default;
};
void Describe(StructBuilder<PluginUse>& type);

// The window of an exported game, and of one that the editor plays in a window of its own. Its title is the project's
// name.
struct WindowSettings
{
	int Width = 1280, Height = 720;
	bool IsFullScreen = false;
	bool IsResizable = true;
	bool VerticalSync = true;
	AssetId Icon;
};
void Describe(StructBuilder<WindowSettings>& type);

struct ProjectSettings
{
	std::string Name;
	std::string StartScene;
	int StepsPerSecond = 60;
	WindowSettings Window;
	InputMap Input;
	std::vector<CollisionLayer> CollisionLayers;
	AudioSettings Audio;
	GraphicsSettings Graphics;
	NetworkSettings Network;
	std::vector<AssetReplacement> Replacements;
	std::vector<PluginUse> Plugins;
};
void Describe(StructBuilder<ProjectSettings>& type);

struct ProjectFile
{
	ProjectSettings Settings;
	std::string EngineVersion; // Of the engine that wrote it. Empty: one that did not say so yet.
};

Result<ProjectFile> ReadProjectFile(const std::filesystem::path& path, const FileSource* from = nullptr);
Result<ProjectSettings> LoadProjectFile(const std::filesystem::path& path); // Without the rest.
Json MakeProjectFile(const ProjectSettings& settings);                      // What is in the file.
Result<void> SaveProjectFile(const std::filesystem::path& path, const ProjectSettings& settings);

// All scenes that lie in a project, by their paths from its folder. As with assets, folders that begin with a dot and
// that of plugins do not count. It looks through the whole folder, so not in every picture.
std::vector<std::string> FindScenes(const std::filesystem::path& project);

} // namespace Engine
