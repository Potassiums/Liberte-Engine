#pragma once
// Somebody who has nothing but the tools of the automation interface, and the games in tests/Proof that such a one
// made.
#include "Editor/Automation/McpServer.h"
#include "Editor/SessionFixture.h"
#include "Engine/Core/File.h"
#include "Engine/Platform/Process.h"
#include "TemporaryFolder.h"

#include <doctest/doctest.h>

#include <charconv>
#include <map>
#include <string>
#include <vector>

namespace Engine::Editor
{

struct Agent : SessionFixture
{
	Agent()
		: SessionFixture(MakeEngineSystems()),
		  Server([this](std::string_view command, const Json& arguments) { return Editor->Run(command, arguments); })
	{
	}
	Json Use(const std::string& tool, const std::string& arguments)
	{
		INFO(tool << " " << arguments.substr(0, 1000));
		const std::string answer = Server.Answer(R"({"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":")" +
												 tool + R"(","arguments":)" + arguments + "}}");
		const Json whole = *ReadJson(answer);
		const Json* const found = whole.Find("result");
		REQUIRE_MESSAGE(found, answer); // Else there is no such tool.
		const Json result = *found;
		const std::string text = result.Find("content")->AsArray()[0].Find("text")->AsString();
		if (const Json* isError = result.Find("isError"); isError && isError->AsBool())
			FAIL(text);
		return *ReadJson(text);
	}
	std::string Make(const std::string& arguments)
	{
		return Use("Entity_Create", arguments).Find("Entity")->AsString();
	}
	Json Ask(const std::string& lua)
	{
		return *Use("Script_Run", WriteJson(Json::MakeObject({{"Text", lua}}))).Find("Value");
	}
	McpServer Server;
};

// What tools/ProofGames makes. "$Name" stands for what an earlier step was told to keep, "@File" for the text of a
// file.
struct ProofGame : Agent
{
	explicit ProofGame(const std::string& name)
		: Files(PathFromUtf8(TESTS_FOLDER) / "Proof" / name)
	{
		m_Kept.emplace("Folder", PathToUtf8(Temporary / name));
		const Result<std::string> steps = ReadTextFile(Files / "Build.json");
		REQUIRE_MESSAGE(steps.IsOk(), steps.GetError().Describe());
		const Result<Json> all = ReadJson(*steps);
		REQUIRE_MESSAGE(all.IsOk(), all.GetError().Describe());
		for (const Json& step : all->AsArray())
		{
			const Json* const with = step.Find("With");
			const Json answer = Use(step.Find("Tool")->AsString(), WriteJson(with ? Fill(*with) : Json::MakeObject()));
			if (const Json* const keep = step.Find("Keep"))
				for (const auto& [name_, path] : keep->AsObject())
					m_Kept.insert_or_assign(name_, At(answer, path.AsString()));
		}
	}
	// Returns the program.
	std::string Export(const std::filesystem::path& folder)
	{
		const Json exported =
			Use("Project_Export", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(folder)}, {"Overwrite", true}})));
		return exported.Find("Program")->AsString();
	}
	// Plays Play.json and returns what the scripts said, one line each. `pictures`: what to take on the way, as in a
	// recording, into the folder Temporary.
	std::string Play(const std::string& program, Json pictures = Json::MakeArray()) const
	{
		Json recording = Fill(*ReadJson(*ReadTextFile(Files / "Play.json")));
		recording.Set("Pictures", std::move(pictures));
		REQUIRE(WriteTextFile(Temporary / "Play.json", WriteJson(recording)));
		const Result<ProgramEnd> end =
			RunToEnd(PathFromUtf8(program), {"--replay", PathToUtf8(Temporary / "Play.json")}, 280);
		REQUIRE_MESSAGE(end.IsOk(), end.GetError().Describe());
		REQUIRE_MESSAGE(end->Code == 0, end->Errors);
		const Json played = *ReadJson(end->Output);
		CHECK(played.Find("HasEnded")->AsBool()); // All of them are left by their own menu.
		CHECK_EQ(played.Find("StoppedScripts")->AsInteger(), 0);
		CHECK_EQ(WriteJson(*played.Find("Problems"), JsonStyle::Compact), "[]");
		std::string said;
		for (const Json& line : played.Find("Said")->AsArray())
			if (const std::string source = "Script: "; line.AsString().starts_with(source))
				said += line.AsString().substr(source.size()) + "\n";
		return said;
	}
	std::string Expected() const { return *ReadTextFile(Files / "Said.txt"); }

	Tests::TemporaryFolder Temporary;
	std::filesystem::path Files;

private:
	Json Fill(const Json& value) const
	{
		if (value.IsObject())
		{
			Json filled = Json::MakeObject();
			for (const auto& [name, part] : value.AsObject())
				filled.Set(name, Fill(part));
			return filled;
		}
		if (value.IsArray())
		{
			Json filled = Json::MakeArray();
			for (const Json& part : value.AsArray())
				filled.Append(Fill(part));
			return filled;
		}
		if (!value.IsString() || value.AsString().empty())
			return value;
		const std::string rest = value.AsString().substr(1);
		if (value.AsString()[0] == '@')
			return *ReadTextFile(Files / PathFromUtf8(rest));
		if (value.AsString()[0] != '$')
			return value;
		REQUIRE_MESSAGE(m_Kept.contains(rest), rest);
		return m_Kept.at(rest);
	}
	static Json At(const Json& answer, std::string_view path) // As in "Entities.0.Id".
	{
		Json at = answer;
		while (!path.empty())
		{
			const std::string part(path.substr(0, path.find('.')));
			path.remove_prefix(std::min(path.size(), part.size() + 1));
			size_t index = 0;
			if (at.IsArray())
				std::from_chars(part.data(), part.data() + part.size(), index);
			const Json next = at.IsArray() ? at.AsArray().at(index) : *at.Find(part);
			at = next;
		}
		return at;
	}

	std::map<std::string, Json> m_Kept;
};

} // namespace Engine::Editor
