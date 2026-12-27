#include "Editor/SessionFixture.h"
#include "Engine/Core/File.h"
#include "TemporaryFolder.h"

using namespace Engine;
using namespace Engine::Editor;

namespace
{

struct PlayFixture : SessionFixture
{
	explicit PlayFixture(std::vector<System> systems = {MakeMover()})
		: SessionFixture(std::move(systems))
	{
		Run("Project.Create", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(Temporary / "Game")}})));
		Run("Project.Set", R"({"Values": {"Input.Actions": [
			{"Name": "Move", "Kind": "Vector", "Bindings": [
				{"Control": "D"}, {"Control": "W", "Part": "Y"}, {"Control": "GamepadLeftX"}]},
			{"Name": "Look", "Kind": "Vector", "Bindings": [{"Control": "MouseX"}, {"Control": "MouseY", "Part": "Y"}]},
			{"Name": "Jump", "Bindings": [{"Control": "Space"}]}]}})");
		Mover = Create("Mover");
	}
	Json Read(std::string_view id) { return Run("Entity.Read", With(R"({"Entities": [$1]})", {std::string(id)})); }
	double PlaceOf(std::string_view id, size_t axis)
	{
		return Read(id).Find("Entities")->AsArray()[0].Find("InWorld")->Find("Position")->AsArray()[axis].AsReal();
	}
	Json ActionOf(std::string_view name) { return *Run("Play.Read").Find("Actions")->Find(name); }

	Tests::TemporaryFolder Temporary;
	std::string Mover;
};

struct NetworkFixture : PlayFixture
{
	NetworkFixture()
		: PlayFixture(MakeEngineSystems())
	{
	}
};

bool Contains(const std::string& text, std::string_view part)
{
	return text.find(part) != std::string::npos;
}

} // namespace

TEST_SUITE_BEGIN("Playing");

TEST_CASE_FIXTURE(PlayFixture, "Injected pads have distinct local actions")
{
	Run("Project.Set", R"({"Values":{"Input.Players":2}})");
	Run("Play.Start", R"({"Paused":true})");
	Run("Play.Press", R"({"Controls":[{"Device":3,"Control":"GamepadLeftX","Value":-1},
		{"Device":4,"Control":"GamepadLeftX","Value":1}]})");
	Run("Play.Step");
	const Json read = Run("Play.Read");
	const auto& players = read.Find("Players")->AsArray();
	REQUIRE_EQ(players.size(), 2);
	CHECK_EQ(*read.Find("Actions"), *players.front().Find("Actions"));
	CHECK_EQ(players[0].Find("Actions")->Find("Move")->Find("Value")->AsArray()[0].AsReal(), -1);
	CHECK_EQ(players[1].Find("Actions")->Find("Move")->Find("Value")->AsArray()[0].AsReal(), 1);
}

TEST_CASE_FIXTURE(PlayFixture, "A game is stepped with input, read while it runs, and leaves the scene as it was")
{
	const std::string before = Text();
	const uint64_t state = Editor->GetHistory().State();
	Run("Play.Start", R"({"Paused": true})");
	Editor->Advance(10); // It is paused.
	CHECK_EQ(Run("Play.Read").Find("Step")->AsInteger(), 0);
	Run("Play.Press", R"({"Controls": [{"Control": "W"}]})");
	CHECK_EQ(Run("Play.Step", R"({"Frames": 60})").Find("Step")->AsInteger(), 60);
	CHECK_EQ(PlaceOf(Mover, 2), doctest::Approx(-3));
	Run("Play.Press", R"({"Controls": [{"Control": "W", "Value": 0}, {"Control": "GamepadLeftX", "Value": 1}]})");
	Run("Play.Step", R"({"Frames": 20})");
	CHECK_EQ(PlaceOf(Mover, 2), doctest::Approx(-3));
	CHECK_EQ(PlaceOf(Mover, 0), doctest::Approx(1));
	CHECK_EQ(Run("Play.Read").Find("Seconds")->AsReal(), doctest::Approx(80.0 / 60));

	CHECK_EQ(Text(), before); // Even now: it is a copy that is played.
	Run("Play.Stop");
	CHECK_EQ(Text(), before);
	CHECK_EQ(Editor->GetHistory().State(), state);
	CHECK_EQ(PlaceOf(Mover, 0), 0);
	CHECK_EQ(Run("Play.Read").Find("State")->AsString(), "Stopped");
}

TEST_CASE_FIXTURE(PlayFixture, "Presses and the mouse arrive as a person's would")
{
	Run("Play.Start", R"({"Paused": true})");
	Run("Play.Press", R"({"Controls": [{"Control": "Space"}, {"Control": "Space", "Value": 0}]})");
	Run("Play.Step");
	CHECK_EQ(WriteJson(ActionOf("Jump"), JsonStyle::Compact),
		R"({"Value":0,"IsDown":false,"WasPressed":true,"WasReleased":true})");
	Run("Play.MovePointer", R"({"Position": [100, 50]})");
	Run("Play.MovePointer", R"({"Position": [110, 45]})");
	Run("Play.Step");
	CHECK_EQ(WriteJson(*Run("Play.Read").Find("Pointer"), JsonStyle::Compact), "[110,45]");
	CHECK_EQ(WriteJson(*ActionOf("Look").Find("Value"), JsonStyle::Compact), "[110,-45]");
	Run("Play.Step");
	CHECK_EQ(WriteJson(*ActionOf("Look").Find("Value"), JsonStyle::Compact), "[0,0]");
}

TEST_CASE_FIXTURE(PlayFixture, "A running game takes the time that passes")
{
	Run("Play.Start");
	CHECK_EQ(Run("Play.Read").Find("State")->AsString(), "Playing");
	for (int i = 0; i < 10; i++)
		Editor->Advance(0.0501);
	CHECK_EQ(Editor->Game()->StepCount(), 30);
	Run("Play.Pause");
	Editor->Advance(0.1);
	CHECK_EQ(Editor->Game()->StepCount(), 30);
	Run("Play.Resume");
	Editor->Advance(0.1);
	CHECK_EQ(Editor->Game()->StepCount(), 36);
	Run("Play.Step");
	CHECK(Editor->IsPaused());
}

TEST_CASE_FIXTURE(PlayFixture, "What would be lost with the game is refused while it is played")
{
	const std::string refused =
		"the game is being played, and what is changed now would be gone with it. Play.Stop has "
		"to come before ";
	CHECK_EQ(FailureOf("Play.Step"), "no game is being played. Play.Start starts it");
	CHECK_EQ(FailureOf("Play.Press", R"({"Controls": [{"Control": "W"}]})"),
		"no game is being played. Play.Start starts it");
	Run("Edit.BeginGroup", R"({"Label": "Forest"})");
	CHECK_EQ(FailureOf("Play.Start"),
		"the group \"Forest\" is still open. Close it with Edit.EndGroup or Edit.CancelGroup before playing");
	Run("Edit.EndGroup");
	Run("Play.Start");
	CHECK_EQ(FailureOf("Play.Start"), "the game is already being played. Play.Stop ends it");
	CHECK_EQ(FailureOf("Entity.Create"), refused + "Entity.Create");
	CHECK_EQ(FailureOf("Project.Set", R"({"Values": {}})"), refused + "Project.Set");
	CHECK_EQ(FailureOf("Edit.Undo"), refused + "undoing");
	CHECK_EQ(FailureOf("Scene.New", R"({"DiscardChanges": true})"), refused + "beginning a new scene");
	CHECK_EQ(FailureOf("Play.Press", R"({"Controls": [{"Control": "Spase"}]})").substr(0, 40),
		"Play.Press.Controls[0].Control has to be");
	Run("Scene.Save", R"({"Path": "Main.scene"})"); // Harmless: it is the scene that is saved, not the game.
	Run("Play.Stop");
	CHECK_EQ(Tree(), "Mover");
	Run("Edit.Undo");
}

TEST_CASE_FIXTURE(NetworkFixture, "An agent lets a game host and join, and makes the way bad")
{
	CHECK_EQ(FailureOf("Network.Host", R"({"Address": "memory:a"})"),
		"a session belongs to a game, and none is being played. Play.Start starts one");
	CHECK_EQ(Run("Network.Read").Find("IsPlaying")->AsBool(), false);
	Run("Project.Set", R"({"Values": {"Network.Game": "test.duel", "Network.MostMembers": 2}})");
	Run("Play.Start", R"({"Paused": true})");
	CHECK(
		Contains(FailureOf("Network.Host", R"({"Address": "steam:1"})"), "An address begins with 'memory:' or 'udp:'"));
	CHECK_EQ(Run("Network.Read").Find("State")->AsString(), "Idle");
	Run("Network.Host", R"({"Address": "memory:a", "Name": "Ann"})");
	const auto connect = [&]
	{
		auto guest = std::make_unique<NetworkSession>(OpenTransport(Editor->Transports(), "memory:", 0).Take(),
			SessionSettings{.Game = "test.duel", .Name = "Ben"});
		REQUIRE(guest->Join("memory:a"));
		return guest;
	};
	const std::unique_ptr<NetworkSession> guest = connect(), late = connect();
	const auto step = [&](int count)
	{
		std::vector<SessionEvent> all;
		for (int i = 0; i < count; i++)
		{
			Run("Play.Step");
			for (SessionEvent& event : guest->Receive(1.0 / 60)) // Before the other one, who finds it full then.
				all.push_back(std::move(event));
			guest->Flush();
			static_cast<void>(late->Receive(1.0 / 60));
			late->Flush();
		}
		return all;
	};
	step(60);
	CHECK(late->State() == SessionState::Ended); // Two are all.
	const Json read = Run("Network.Read");
	CHECK_EQ(read.Find("State")->AsString(), "Running");
	CHECK(read.Find("IsHost")->AsBool());
	CHECK_EQ(read.Find("Address")->AsString(), "memory:a");
	const auto& members = read.Find("Members")->AsArray();
	REQUIRE_EQ(members.size(), 2);
	CHECK_EQ(members[0].Find("Name")->AsString(), "Ann");
	CHECK_FALSE(members[0].Find("Ping")); // Oneself is not far.
	CHECK_EQ(members[1].Find("Name")->AsString(), "Ben");
	CHECK_LT(members[1].Find("Ping")->AsReal(), 0.1);
	CHECK_EQ(read.Find("Ways")->AsArray()[0].Find("Address")->AsString(), "memory:");

	Run("Network.SetConditions", R"({"Delay": 200})");
	CHECK_EQ(Editor->UserPreferences().BadNetwork.Delay, 200);
	const auto countMessages = [](const std::vector<SessionEvent>& events)
	{ return std::ranges::count(events, SessionEvent::Kind::Message, &SessionEvent::What); };
	Run("Script.Run", R"-({"Text": "Network.Send('Late')"})-");
	CHECK_EQ(countMessages(step(10)), 0);
	CHECK_EQ(countMessages(step(10)), 1);
	CHECK(Contains(FailureOf("Network.SetConditions", R"({"Loss": 2})"), "0.9"));
	Run("Network.SetConditions"); // Good again.
	CHECK(ToJson(Editor->UserPreferences().BadNetwork) == ToJson(NetworkConditions()));

	Run("Network.Leave");
	step(60);
	CHECK_EQ(Run("Network.Read").Find("State")->AsString(), "Ended");
	CHECK(guest->State() == SessionState::Ended);
	Run("Play.Stop");
	CHECK_EQ(FailureOf("Network.Leave"), "no game is being played, so there is no session");
}

TEST_CASE_FIXTURE(NetworkFixture, "An agent lets others find a game in the local network, and finds one")
{
	CHECK_EQ(FailureOf("Network.OpenLobby"), "no game is being played, so there is no session to find");
	Run("Project.Set", R"({"Values": {"Network.Game": "test.duel", "Network.Port": 0}})");
	Run("Play.Start", R"({"Paused": true})");
	CHECK(Contains(FailureOf("Network.OpenLobby"), "only its host can have one"));
	Run("Network.Host", R"({"Address": "udp:", "Name": "Ann"})");
	const std::string address = Run("Network.Read").Find("Address")->AsString();
	CHECK(Contains(address, "udp:127.0.0.1:"));
	CHECK(Contains(FailureOf("Network.OpenLobby", R"({"Texts": {"code": 5}})"), "an object of texts"));
	CHECK(Contains(FailureOf("Network.OpenLobby", R"({"Service": "steam"})"), "There is 'local'"));
	const std::string texts = R"({"Texts": {"code": ")" + EntityId::Make().ToText() + "\"}}";
	Run("Network.OpenLobby", texts);
	CHECK_EQ(Run("Network.Read").Find("Lobby")->Find("Service")->AsString(), "local");

	const auto look = [&]
	{
		Run("Network.FindLobbies", texts);
		CHECK(Run("Network.Read").Find("IsLooking")->AsBool());
		Run("Play.Step", R"({"Frames": 60})");
		const Json read = Run("Network.Read");
		CHECK_FALSE(read.Find("IsLooking")->AsBool());
		CHECK(read.Find("FindProblem")->IsNull());
		return *read.Find("Found");
	};
	const Json found = look();
	REQUIRE_EQ(found.AsArray().size(), 1);
	CHECK_EQ(found.AsArray()[0].Find("Address")->AsString(), address);
	CHECK_EQ(found.AsArray()[0].Find("Name")->AsString(), "Ann");
	CHECK_EQ(found.AsArray()[0].Find("Members")->AsInteger(), 1);
	CHECK_EQ(found.AsArray()[0].Find("Most")->AsInteger(), 8);
	Run("Network.CloseLobby");
	CHECK(Run("Network.Read").Find("Lobby")->IsNull());
	CHECK_EQ(look().AsArray().size(), 0);
	Run("Network.OpenLobby", texts);
	Run("Network.Leave");
	Run("Play.Step");
	CHECK(Run("Network.Read").Find("Lobby")->IsNull()); // It is gone with the session.
	Run("Play.Stop");
}

TEST_CASE_FIXTURE(NetworkFixture, "An agent tries what a game does with an invitation")
{
	const char* local = R"({"Service": "local"})";
	for (const char* command : {"Network.ConnectLobbies", "Network.ReadFriends"})
		CHECK(Contains(FailureOf(command, local), "none is being played"));
	CHECK(Contains(FailureOf("Network.Invite", R"({"Service": "local", "Friend": "1"})"), "no game is being played"));
	CHECK(Contains(FailureOf("Network.BeInvited", R"({"Address": "memory:a"})"), "none is being played"));
	Run("Play.Start", R"({"Paused": true})");
	CHECK(Contains(FailureOf("Network.ConnectLobbies", R"({"Service": "steam"})"), "There is 'local'"));
	Run("Network.ConnectLobbies", local);
	CHECK_EQ(WriteJson(Run("Network.ReadFriends", local), JsonStyle::Compact), R"({"Name":null,"Friends":[]})");
	Run("Network.Host", R"({"Address": "memory:a"})");
	CHECK(Contains(FailureOf("Network.Invite", R"({"Service": "local", "Friend": "1"})"), "no lobby open in 'local'"));
	Run("Network.OpenLobby");
	CHECK(Contains(FailureOf("Network.Invite", R"({"Service": "local", "Friend": "1"})"), "knows no friends"));
	CHECK(Contains(FailureOf("Network.BeInvited", R"({"Address": "memory:a", "Texts": []})"), "an object of texts"));

	Run("Network.BeInvited", R"({"Address": "memory:b", "Name": "Ann", "Texts": {"map": "Harbour"}})");
	CHECK(Editor->Game()->Network().InvitedTo() == nullptr); // Until its next step.
	Run("Play.Step");
	const Lobby* lobby = Editor->Game()->Network().InvitedTo();
	REQUIRE(lobby);
	CHECK(*lobby == Lobby{.Address = "memory:b", .Name = "Ann", .Data = {{"map", "Harbour"}}});
	Run("Play.Step");
	CHECK(Editor->Game()->Network().InvitedTo() == nullptr);
	Run("Play.Stop");
}

TEST_SUITE_END();
