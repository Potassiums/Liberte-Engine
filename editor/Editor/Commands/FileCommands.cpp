#include "Editor/Commands/FileCommands.h"

#include "Editor/Commands/Answers.h"
#include "Editor/Session.h"
#include "Engine/Core/File.h"

#include <format>

namespace Engine::Editor
{

namespace
{

constexpr std::string_view s_PathNote =
	"Relative to the project's folder: Models/Crate.glb, or Models for a whole folder";

struct FolderArguments
{
	std::string Path;
};
void Describe(StructBuilder<FolderArguments>& type)
{
	type.Name("FolderArguments");
	type.Field(
		"Path", &FolderArguments::Path, {.Note = "Relative to the project's folder: Models/Trees", .IsRequired = true});
}

struct FromToArguments
{
	std::string Path;
	std::string To;
};
void Describe(StructBuilder<FromToArguments>& type)
{
	type.Name("FromToArguments");
	type.Field("Path", &FromToArguments::Path, {.Note = s_PathNote, .IsRequired = true});
	type.Field("To", &FromToArguments::To,
		{.Note = "Its new path including its name. Missing folders are created", .IsRequired = true});
}

struct PathsArguments
{
	std::vector<std::string> Paths;
};
void Describe(StructBuilder<PathsArguments>& type)
{
	type.Name("PathsArguments").Field("Paths", &PathsArguments::Paths, {.Note = s_PathNote, .IsRequired = true});
}

Result<Json> MakeFolder(Session& session, const FolderArguments& arguments)
{
	const Result<std::filesystem::path> folder = session.PlaceOfFile(arguments.Path);
	if (!folder)
		return folder.GetError();
	std::error_code code;
	if (std::filesystem::exists(*folder, code))
		return Error{"already exists", arguments.Path};
	std::filesystem::create_directories(*folder, code);
	if (code)
		return Error{"cannot be created: " + code.message(), arguments.Path};
	return Json::MakeObject({{"Path", session.NameFile(*folder)}});
}

} // namespace

void AddFileCommands(CommandRegistry& commands, Session& session)
{
	commands.AddAction<FolderArguments>(
		{"File.MakeFolder", "New folder", "Creates a folder in the project, including missing parent folders."},
		[&](const FolderArguments& arguments) { return MakeFolder(session, arguments); });
	commands.AddAction<FromToArguments>(
		{"File.Move", "Move or rename",
			"Moves or renames a file or a whole folder inside the project. All references to its assets stay valid. "
			"This is not a step of the undo history: to undo it, move it back."},
		[&](const FromToArguments& arguments) { return EmptyOr(session.MoveFile(arguments.Path, arguments.To)); });
	commands.AddAction<FromToArguments>({"File.Copy", "Copy",
											"Copies a file or a whole folder inside the project, including import "
											"settings. The copies are separate assets."},
		[&](const FromToArguments& arguments) { return EmptyOr(session.CopyFile(arguments.Path, arguments.To)); });
	commands.AddAction<PathsArguments>(
		{"File.Delete", "Delete",
			"Moves files and folders of the project to the system's Recycle Bin, where the user can restore them. "
			"References to assets in them will be missing. The open scene cannot be deleted."},
		[&](const PathsArguments& arguments) { return EmptyOr(session.DeleteFiles(arguments.Paths)); });
}

} // namespace Engine::Editor
