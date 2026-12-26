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
		{.Note =
				"Its whole path. It is made if it is not there, must be empty otherwise, and cannot lie in the project",
			.IsRequired = true});
	type.Field("Overwrite", &ExportArguments::Overwrite,
		{.Note = "True: a game that was exported there before may be replaced. Other files there stay"});
}

} // namespace

void AddExportCommands(CommandRegistry& commands, Session& session)
{
	commands.AddAction<ExportArguments>(
		{"Project.Export", "Export game",
			"Makes a folder with a program that plays the project on any computer with this system, without the "
			"editor. "
			"Everything has to be saved, and all scripts and shaders without mistakes; otherwise it says what is not, "
			"and "
			"changes nothing. The game then opens all it has once, and Problems names what is wrong with it. "
			"The answer's Program can be started with --replay <file>, which plays unseen what the file says was "
			"pressed: "
			"{\"Seed\": 1, \"Steps\": 120, \"Input\": [{\"Step\": 30, \"Control\": \"Space\", \"Value\": 1}, "
			"{\"Step\": 31, "
			"\"Control\": \"Space\", \"Value\": 0}], \"Pictures\": [{\"Step\": 60, \"File\": \"After a jump.png\"}]}. "
			"It "
			"prints how that went as one line of JSON."},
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
