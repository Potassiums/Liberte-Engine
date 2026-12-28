#include "Editor/Commands/ExportCommands.h"

#include "Editor/Commands/Answers.h"
#include "Editor/Export/Exporter.h"
#include "Editor/Session.h"
#include "Engine/Core/File.h"

namespace Engine::Editor
{

namespace
{

struct ExportArguments
{
	std::string Folder;
	bool Overwrite = false;
};
void Describe(StructBuilder<ExportArguments>& type)
{
	type.Name("ExportArguments");
	type.Field("Folder", &ExportArguments::Folder,
		{.Note = "The full path of the folder. It is created if it does not exist, otherwise it has to be empty. It "
				 "cannot be inside the project",
			.IsRequired = true});
	type.Field("Overwrite", &ExportArguments::Overwrite,
		{.Note = "True: a previously exported game there is replaced. Other files there are kept"});
}

} // namespace

void AddExportCommands(CommandRegistry& commands, Session& session)
{
	commands.AddAction<ExportArguments>(
		{"Project.Export", "Export game",
			"Creates a folder with a program that plays the project on any computer with this system, without the "
			"editor. Everything has to be saved, and all scripts and shaders have to be free of errors; otherwise the "
			"command lists the reasons and changes nothing. The exported game then opens all its files once, and "
			"Problems lists the errors. The answer's Program can be started with --replay <file>, which plays the "
			"input from the file without a window: {\"Seed\": 1, \"Steps\": 120, \"Input\": [{\"Step\": 30, "
			"\"Control\": \"Space\", \"Value\": 1}, {\"Step\": 31, \"Control\": \"Space\", \"Value\": 0}], "
			"\"Pictures\": [{\"Step\": 60, \"File\": \"After a jump.png\"}]}. It prints the result as one line of "
			"JSON."},
		[&](const ExportArguments& arguments) -> Result<Json>
		{
			const Result<ExportedGame> game =
				ExportProject(session, PathFromUtf8(arguments.Folder), arguments.Overwrite);
			if (!game)
				return game.GetError();
			return Json::MakeObject({{"Folder", PathToUtf8(game->Folder)}, {"Program", PathToUtf8(game->Program)},
				{"Files", game->Files}, {"Bytes", game->Bytes}, {"Problems", ToAnswer(game->Problems)}});
		});
}

} // namespace Engine::Editor
