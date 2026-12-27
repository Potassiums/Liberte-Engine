#include "Editor/Commands/ProjectCommands.h"

#include "Editor/Commands/Answers.h"
#include "Editor/Session.h"
#include "Engine/Core/File.h"
#include "Engine/Reflect/Schema.h"

#include <format>

namespace Engine::Editor
{

namespace
{

constexpr std::string_view s_DiscardNote = "True: unsaved changes are discarded";
constexpr std::string_view s_PathNote =
	"Relative to the project's folder: Scenes/Main.scene. Without a project it can be anywhere on the computer";

struct CreateProjectArguments
{
	std::string Folder;
	std::string Name;
	ProjectStart Scene = ProjectStart::Empty;
	bool DiscardChanges = false;
};
void Describe(StructBuilder<CreateProjectArguments>& type)
{
	type.Name("CreateProjectArguments");
	type.Field("Folder", &CreateProjectArguments::Folder,
		{.Note = "The full path of its folder. It is created if it does not exist", .IsRequired = true});
	type.Field("Name", &CreateProjectArguments::Name, {.Note = "Empty: the folder's name"});
	type.Field("Scene", &CreateProjectArguments::Scene,
		{.Note = "The initial contents. All except Empty have a start scene, Scenes/Main.scene"});
	type.Field("DiscardChanges", &CreateProjectArguments::DiscardChanges, {.Note = s_DiscardNote});
}

struct OpenProjectArguments
{
	std::string Folder;
	bool DiscardChanges = false;
};
void Describe(StructBuilder<OpenProjectArguments>& type)
{
	type.Name("OpenProjectArguments");
	type.Field("Folder", &OpenProjectArguments::Folder, {.Note = "The full path of its folder", .IsRequired = true});
	type.Field("DiscardChanges", &OpenProjectArguments::DiscardChanges, {.Note = s_DiscardNote});
}

struct SetProjectArguments
{
	Json Values;
};
void Describe(StructBuilder<SetProjectArguments>& type)
{
	type.Name("SetProjectArguments");
	type.Field("Values", &SetProjectArguments::Values,
		{.Note = "An object: the path of each setting to change with its new value, as in {\"StartScene\": "
				 "\"Scenes/Main.scene\", \"Input.Actions[0].DeadZone\": 0.2}",
			.IsRequired = true});
}

struct NewSceneArguments
{
	SceneStart Start = SceneStart::Empty;
	bool DiscardChanges = false;
};
void Describe(StructBuilder<NewSceneArguments>& type)
{
	type.Name("NewSceneArguments");
	type.Field("Start", &NewSceneArguments::Start, {.Note = "The initial contents"});
	type.Field("DiscardChanges", &NewSceneArguments::DiscardChanges, {.Note = s_DiscardNote});
}

struct OpenSceneArguments
{
	std::string Path;
	bool DiscardChanges = false;
};
void Describe(StructBuilder<OpenSceneArguments>& type)
{
	type.Name("OpenSceneArguments");
	type.Field("Path", &OpenSceneArguments::Path, {.Note = s_PathNote, .IsRequired = true});
	type.Field("DiscardChanges", &OpenSceneArguments::DiscardChanges, {.Note = s_DiscardNote});
}

struct SaveSceneArguments
{
	std::string Path;
	bool Overwrite = false;
};
void Describe(StructBuilder<SaveSceneArguments>& type)
{
	type.Name("SaveSceneArguments");
	type.Field("Path", &SaveSceneArguments::Path,
		{.Note = "Relative to the project's folder, ending in .scene. If left out: the file that the scene was opened "
				 "from or last saved to"});
	type.Field("Overwrite", &SaveSceneArguments::Overwrite, {.Note = "True: another file at Path is replaced"});
}

Result<void> CheckSceneIsSaved(const Session& session, bool mayDiscard, std::string_view command)
{
	if (session.IsModified() && !mayDiscard)
		return Error{std::format(
			"the scene has unsaved changes. Save it with Scene.Save, or call {} with DiscardChanges: true", command)};
	return {};
}

Result<Json> CreateProject(Session& session, const CreateProjectArguments& arguments)
{
	if (const Result<void> good = CheckNothingIsLost(session, arguments.DiscardChanges, "Project.Create"); !good)
		return good.GetError();
	if (const Result<void> good =
			session.CreateProject(PathFromUtf8(arguments.Folder), arguments.Name, arguments.Scene);
		!good)
		return good.GetError();
	return Json::MakeObject({{"Folder", PathToUtf8(session.ProjectFolder())}});
}

Result<Json> OpenProject(Session& session, const OpenProjectArguments& arguments)
{
	if (const Result<void> good = CheckNothingIsLost(session, arguments.DiscardChanges, "Project.Open"); !good)
		return good.GetError();
	const Result<std::vector<Error>> problems = session.OpenProject(PathFromUtf8(arguments.Folder));
	if (!problems)
		return problems.GetError();
	return Json::MakeObject({{"Folder", PathToUtf8(session.ProjectFolder())}, {"Name", session.Project()->Name},
		{"Scene", session.ScenePath().empty() ? Json() : Json(session.NameFile(session.ScenePath()))},
		{"Problems", ToAnswer(*problems)}});
}

Result<Json> ReadProject(const Session& session)
{
	if (!session.Project())
		return Error{std::string(NoProjectIsOpen)};
	return Json::MakeObject({{"Folder", PathToUtf8(session.ProjectFolder())},
		{"IsModified", session.IsProjectModified()}, {"Settings", ToJson(*session.Project())}});
}

Result<Json> OpenScene(Session& session, const OpenSceneArguments& arguments)
{
	if (const Result<void> good = CheckSceneIsSaved(session, arguments.DiscardChanges, "Scene.Open"); !good)
		return good.GetError();
	const Result<std::filesystem::path> path = session.FindFile(arguments.Path);
	if (!path)
		return path.GetError();
	const Result<std::vector<Error>> problems = session.OpenScene(*path);
	if (!problems)
		return problems.GetError();
	return Json::MakeObject({{"Problems", ToAnswer(*problems)}});
}

Result<Json> SaveScene(Session& session, const SaveSceneArguments& arguments)
{
	std::filesystem::path path = session.ScenePath();
	if (!arguments.Path.empty())
	{
		Result<std::filesystem::path> found = session.FindFile(arguments.Path);
		if (!found)
			return found.GetError();
		path = found.Take();
	}
	if (path.empty())
		return Error{"the scene has no file yet, so Scene.Save needs a Path"};
	if (path.extension() != ".scene" && path.extension() != ".prefab")
		return Error{
			"the name of a scene file has to end in .scene, that of a prefab in .prefab", session.NameFile(path)};
	std::error_code code;
	if (path != session.ScenePath() && !arguments.Overwrite && std::filesystem::exists(path, code))
		return Error{"already exists and is not the open scene. Overwrite: true replaces it", session.NameFile(path)};
	if (const Result<void> good = session.SaveScene(path); !good)
		return good.GetError();
	return Json::MakeObject({{"Path", session.NameFile(path)}});
}

} // namespace

Result<void> CheckNothingIsLost(Session& session, bool mayDiscard, std::string_view command)
{
	if (const Result<void> good = session.SaveGrounds(); !good && !mayDiscard)
		return good;
	if (session.IsProjectModified() && !mayDiscard)
		return Error{std::format("the project's settings have unsaved changes. Save them with Project.Save, or call {} "
								 "with DiscardChanges: true",
			command)};
	return CheckSceneIsSaved(session, mayDiscard, command);
}

void AddProjectCommands(CommandRegistry& commands, Session& session)
{
	commands.AddAction<CreateProjectArguments>(
		{"Project.Create", "New project",
			"Creates a project in a folder and opens it with a new scene. All files of a project are in its folder."},
		[&](const CreateProjectArguments& arguments) { return CreateProject(session, arguments); });
	commands.AddAction<OpenProjectArguments>({"Project.Open", "Open project",
												 "Opens a project with its start scene. Problems lists what could not "
												 "be read; it is kept and saved unchanged."},
		[&](const OpenProjectArguments& arguments) { return OpenProject(session, arguments); });
	commands.AddAction<NoArguments>(
		{"Project.Save", "Save project", "Saves the project's settings. Scene.Save saves scenes."},
		[&](const NoArguments&) { return EmptyOr(session.SaveProject()); });
	commands.AddEdit<SetProjectArguments>(
		{"Project.Set", "Change project settings",
			"Changes settings of the project, all or none. Project.Describe lists them."},
		[](EditContext& edit, const SetProjectArguments& arguments)
		{ return EmptyOr(edit.SetProject(arguments.Values)); });
	commands.AddQuery<NoArguments>(
		{"Project.Read", "Project settings", "The open project: its Folder, its Settings and whether they are saved."},
		[&](const NoArguments&) { return ReadProject(session); });
	commands.AddQuery<NoArguments>(
		{"Project.Describe", "List project settings", "Returns all settings that a project has, as a JSON Schema."},
		[](const NoArguments&) -> Result<Json>
		{ return Json::MakeObject({{"Schema", MakeSchema(TypeOf<ProjectSettings>())}}); });

	commands.AddAction<NewSceneArguments>({"Scene.New", "New scene", "Starts a new scene, empty or for a 2D game."},
		[&](const NewSceneArguments& arguments) -> Result<Json>
		{
			if (const Result<void> good = CheckSceneIsSaved(session, arguments.DiscardChanges, "Scene.New"); !good)
				return good.GetError();
			return EmptyOr(session.NewScene(arguments.Start));
		});
	commands.AddAction<OpenSceneArguments>(
		{"Scene.Open", "Open scene",
			"Opens a scene file, or a prefab for editing: this works like a scene, but needs a single top entity. "
			"Problems lists what could not be read; it is kept and saved unchanged."},
		[&](const OpenSceneArguments& arguments) { return OpenScene(session, arguments); });
	commands.AddAction<SaveSceneArguments>(
		{"Scene.Save", "Save scene", "Saves the scene to its file, or to another one with Path."},
		[&](const SaveSceneArguments& arguments) { return SaveScene(session, arguments); });
}

} // namespace Engine::Editor
