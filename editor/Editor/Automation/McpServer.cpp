#include "Editor/Automation/McpServer.h"

#include "Editor/Automation/JsonRpc.h"
#include "Editor/Commands/CommandRegistry.h"
#include "Engine/Core/Product.h"
#include "Engine/Platform/Process.h"

#include <algorithm>
#include <cstdio>
#include <format>
#include <iostream>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

namespace Engine::Editor
{

namespace
{

constexpr const char* s_Version = "2026-07-28";
constexpr const char* s_HandshakeVersions[] = {"2025-11-25", "2025-06-18", "2025-03-26", "2024-11-05"};
constexpr int s_UnsupportedVersion = -32022;

constexpr const char* s_Instructions =
	"The editor of a game engine for 3D and 2D games. A project is a folder with settings, scenes and assets. A scene "
	"is a tree of entities; components define what an entity is, and its Transform sets where it is relative to its "
	"parent.\n"
	"Start with Editor_State. Project_Create or Project_Open opens a project. Component_Types lists the components and "
	"their valid values. Entity_Create, Component_Set and the other edits change the open scene, each as one step that "
	"Edit_Undo undoes. Entity_Find and Entity_Read show the contents of the scene. Scene_Save writes the scene: "
	"nothing is saved automatically.\n"
	"Asset_Import copies models and images into the project, Asset_List and Asset_Read describe the assets, "
	"Asset_Create makes a material, and Model_Place adds a model to the scene. A MeshRenderer with one of the built-in "
	"shapes (Asset_List with Kind Mesh) needs no file at all. Render_Screenshot shows the scene: look at it after "
	"every step that changes how the scene looks. A scene needs light: an Atmosphere provides sun, moon and sky for "
	"the time of day (Atmosphere_SetSun places the sun); alternatively, use a DirectionalLight or other lights, and a "
	"Sky for ambient light.\n"
	"Meshes can also be built here, without any file: Mesh_EditCubes makes rooms, doorways, ramps and whole levels out "
	"of blocks, Mesh_CreateShape makes a shape from its dimensions, Mesh_Extrude and Mesh_ExtrudePath make floors and "
	"walls, and Mesh_Combine cuts one mesh out of another.\n"
	"A solid object has a Collider, a falling object also has a RigidBody, and a controlled character has a Character "
	"instead of a RigidBody. Collider_Fit gives a collider the size or the mesh of the visible object, and "
	"Render_Screenshot with Colliders shows it. A Joint connects one RigidBody to another or to the world: doors, "
	"chains, bridges, elevators, wheels.\n"
	"A 2D game starts with a scene that is Flat, for Project_Create or Scene_New: images are shown by a SpriteRenderer "
	"or in the cells of a TileMap, and everything collides in one plane.\n"
	"Missing images and sounds can be made here: Sheet_Draw draws small images from letters, and Sound_Create makes "
	"sounds and tunes from tones.\n"
	"Scripts in Lua define what happens in a game: Script_Create creates one, Script_Attach attaches it to an entity, "
	"and Script_Api lists what scripts can call. Script_Check finds errors without playing, and Script_Problems lists "
	"those that only occur while the game is running.\n"
	"To test the game: call Play_Start with Paused true, then Play_Press and Play_Step, which advances it by an exact "
	"number of frames, Entity_Read to see the results, and Play_Stop, which restores the scene. Project_Export makes a "
	"folder with the game that others can play, and explains how to test that one with simulated key presses as well.\n"
	"Lengths are in meters, +Y is up, forward is -Z, angles are in degrees. Entities are identified by their ids, 16 "
	"hexadecimal digits. An error says what was wrong and what would be valid; in that case nothing was changed. Texts "
	"refer to a command as Edit.Undo; its tool is Edit_Undo.";

Json AboutServer()
{
	return Json::MakeObject({{"name", ProductFileName}, {"title", ProductName}, {"version", ProductVersion}});
}

Json Capabilities(bool tellsOfChanges)
{
	Json tools = Json::MakeObject();
	if (tellsOfChanges)
		tools.Set("listChanged", true);
	return Json::MakeObject({{"tools", std::move(tools)}});
}

Json MakeTool(const Json& command)
{
	const std::string& kind = command.Find("Kind")->AsString();
	Json hints = Json::MakeObject({{"readOnlyHint", kind == "Query"}, {"openWorldHint", false}});
	if (kind == "Edit")
		hints.Set("destructiveHint", false); // It can be undone.
	return Json::MakeObject({{"name", ToolNameOf(command.Find("Id")->AsString())}, {"title", *command.Find("Label")},
		{"description", *command.Find("Note")}, {"inputSchema", *command.Find("Arguments")},
		{"annotations", std::move(hints)}});
}

Json MakeText(std::string_view text, bool isError)
{
	return Json::MakeObject(
		{{"content", Json::MakeArray({Json::MakeObject({{"type", "text"}, {"text", text}})})}, {"isError", isError}});
}

// A picture among the answer is taken out of the text and given as one, so that the agent sees it.
Json MakeContent(Json answer)
{
	const Json* picture = answer.IsObject() ? answer.Find("Picture") : nullptr;
	const Json* data = picture ? picture->Find("Data") : nullptr;
	const Json* mime = picture ? picture->Find("MimeType") : nullptr;
	if (!data || !mime)
		return MakeText(WriteJson(answer, JsonStyle::Compact), false);
	Json image = Json::MakeObject({{"type", "image"}, {"data", *data}, {"mimeType", *mime}});
	answer.Remove("Picture");
	return Json::MakeObject(
		{{"content", Json::MakeArray({std::move(image),
						 Json::MakeObject({{"type", "text"}, {"text", WriteJson(answer, JsonStyle::Compact)}})})},
			{"isError", false}});
}

Json SupportedVersions()
{
	Json versions = Json::MakeArray({s_Version});
	for (const char* version : s_HandshakeVersions)
		versions.Append(version);
	return versions;
}

} // namespace

std::string McpServer::Answer(std::string_view message)
{
	const Result<Json> request = ReadJson(message);
	Json answer;
	if (!request)
		answer = MakeRpcError(nullptr, RpcCode::NoJson, request.GetError().Message);
	else
	{
		const Json* id = request->Find("id");
		const Json* method = request->Find("method");
		const Json* parameters = request->Find("params");
		if (request->IsObject() && !id)
			return ""; // A notification. None of them asks for anything here.
		if (!method || !method->IsString() || !(id->IsString() || id->IsInteger()))
			answer = MakeRpcError(nullptr, RpcCode::NoRequest, "a request needs an id and the name of a method");
		else
			answer = AnswerRequest(*id, method->AsString(), parameters ? *parameters : Json::MakeObject());
	}
	// An answer to nobody in particular has no id in this protocol, instead of the null of JSON-RPC.
	if (answer.Find("id")->IsNull())
		answer.Remove("id");
	return WriteJson(answer, JsonStyle::Compact);
}

Json McpServer::AnswerRequest(const Json& id, const std::string& method, const Json& parameters)
{
	const Json* meta = parameters.Find("_meta");
	const Json* version = meta ? meta->Find("io.modelcontextprotocol/protocolVersion") : nullptr;
	if (version && *version != Json(s_Version))
		return MakeRpcError(id, s_UnsupportedVersion, "Unsupported protocol version",
			Json::MakeObject({{"supported", SupportedVersions()}, {"requested", *version}}));
	if (version ? !meta->Find("io.modelcontextprotocol/clientCapabilities") : method == "server/discover")
		return MakeRpcError(id, RpcCode::WrongArguments,
			"_meta has to have io.modelcontextprotocol/protocolVersion and io.modelcontextprotocol/clientCapabilities");

	Json answer;
	if (method == "server/discover")
		answer = MakeRpcAnswer(
			id, Json::MakeObject({{"supportedVersions", SupportedVersions()}, {"capabilities", Capabilities(false)},
					{"instructions", s_Instructions}, {"ttlMs", 0}, {"cacheScope", "private"}}));
	else if (method == "initialize" && !version)
	{
		m_HasShakenHands = true;
		const Json* wanted = parameters.Find("protocolVersion");
		const bool isKnown = wanted && std::ranges::any_of(s_HandshakeVersions,
										   [&](const char* known) { return *wanted == Json(known); });
		answer =
			MakeRpcAnswer(id, Json::MakeObject({{"protocolVersion", isKnown ? *wanted : Json(s_HandshakeVersions[0])},
								  {"capabilities", Capabilities(true)}, {"serverInfo", AboutServer()},
								  {"instructions", s_Instructions}}));
	}
	else if (method == "ping" && !version)
		answer = MakeRpcAnswer(id, Json::MakeObject());
	else if (method == "tools/list")
	{
		Result<Json> tools = ListTools();
		if (!tools)
			return MakeRpcError(id, RpcCode::Failed, tools.GetError().Message);
		m_ToldRevision = m_Revision;
		Json result = Json::MakeObject({{"tools", tools.Take()}});
		if (version)
		{
			// Opening a project with other plugins changes the list.
			result.Set("ttlMs", 0);
			result.Set("cacheScope", "private");
		}
		answer = MakeRpcAnswer(id, std::move(result));
	}
	else if (method == "tools/call")
		answer = CallTool(id, parameters);
	else
		return MakeRpcError(id, RpcCode::UnknownMethod, std::format("there is no method '{}'", method));

	if (Json* result = answer.Find("result"); result && version)
	{
		result->Set("resultType", "complete");
		result->Set("_meta", Json::MakeObject({{"io.modelcontextprotocol/serverInfo", AboutServer()}}));
	}
	return answer;
}

Result<Json> McpServer::ListTools()
{
	const Result<Json> commands = m_Ask("Editor.Commands", Json::MakeObject());
	if (!commands)
		return commands.GetError();
	Json tools = Json::MakeArray();
	m_Commands.clear();
	m_Revision = commands->Find("Revision")->AsInteger();
	for (const Json& command : commands->Find("Commands")->AsArray())
	{
		tools.Append(MakeTool(command));
		m_Commands[ToolNameOf(command.Find("Id")->AsString())] = command.Find("Id")->AsString();
	}
	return tools;
}

std::string McpServer::TakeNotice()
{
	if (!m_HasShakenHands || m_ToldRevision == 0 || m_IsOver)
		return "";
	const Result<Json> state = m_Ask("Editor.State", Json::MakeObject());
	if (!state || state->Find("CommandsRevision")->AsInteger() == m_ToldRevision)
		return "";
	m_ToldRevision = 0; // Until it has asked for the new one.
	return R"({"jsonrpc":"2.0","method":"notifications/tools/list_changed"})";
}

Json McpServer::CallTool(const Json& id, const Json& parameters)
{
	const Json* name = parameters.Find("name");
	const Json* arguments = parameters.Find("arguments");
	if (!name || !name->IsString())
		return MakeRpcError(id, RpcCode::WrongArguments, "the name of a tool is missing");
	// A client may have the list from an earlier run, or a project with other plugins may have been opened since.
	if (!m_Commands.contains(name->AsString()))
		if (const Result<Json> tools = ListTools(); !tools)
			return MakeRpcAnswer(id, MakeText(tools.GetError().Message, true));
	const auto command = m_Commands.find(name->AsString());
	if (command == m_Commands.end())
		return MakeRpcError(id, RpcCode::WrongArguments, std::format("Unknown tool: {}", name->AsString()));

	// Its failure is part of the answer, not an error of the protocol: that way the agent gets to read it.
	const Result<Json> result = m_Ask(command->second, arguments ? *arguments : Json::MakeObject());
	if (result && command->second == "Editor.Quit")
		m_IsOver = true;
	return MakeRpcAnswer(id, result ? MakeContent(*result) : MakeText(result.GetError().Describe(), true));
}

void RunMcpServer(McpServer& server)
{
#ifdef _WIN32
	// Else every \n would become \r\n, and a byte 26 would end the input.
	_setmode(_fileno(stdin), _O_BINARY);
#endif
	std::string line;
	while (!server.IsOver() && std::getline(std::cin, line))
	{
		if (line.find_first_not_of(" \t\r") == std::string::npos)
			continue;
		for (const std::string& message : {server.Answer(line), server.TakeNotice()})
		{
			if (!message.empty())
				PrintAnswer(message);
		}
	}
}

} // namespace Engine::Editor
