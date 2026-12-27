// What games do with a session: their scripts talk, a recording of it is played again, and what others send does no
// harm.
#include "Engine/Interface/InterfaceComponents.h"
#include "Engine/Network/MemoryTransport.h"
#include "Unit/ScriptFixture.h"
#include "Unit/TransportContract.h"

#include <random>

namespace Engine
{

namespace
{

// Two plays the same project, each in a game of its own.
struct TwoPlayers : Scripted
{
	TwoPlayers() { Settings.Name = "Duel"; }

	NetworkOptions Connected(uint64_t seed = 1)
	{
		return {.Kinds = {{.Name = "memory",
					.Open = [this](uint16_t)
					{ return Result(std::unique_ptr<Transport>(std::make_unique<MemoryTransport>(Way))); }}},
			.Conditions = Conditions,
			.Seed = seed};
	}
	std::unique_ptr<Simulation> Make(NetworkOptions network, uint64_t seed = 1)
	{
		return std::make_unique<Simulation>(Scene.Copy(), Assets, Settings, MakeEngineSystems(),
			ScriptOptions{.Seed = seed, .Scene = "Scenes/First.scene"}, std::filesystem::path(), std::move(network));
	}
	static Json Ask(Simulation& game, const std::string& line)
	{
		const ScriptWorld::Answer answer = game.Scripts().Evaluate(line, {});
		INFO(line);
		if (!answer.Problem.empty())
			FAIL_CHECK(answer.Problem.front().Describe());
		return answer.Value;
	}
	static std::string Deny(Simulation& game, const std::string& line)
	{
		const ScriptWorld::Answer answer = game.Scripts().Evaluate(line, {});
		INFO(line);
		CHECK_FALSE(answer.Problem.empty());
		return answer.Problem.empty() ? "" : answer.Problem.front().What.Message;
	}
	static void ExpectGood(const Simulation& game)
	{
		for (const ScriptProblem& problem : game.Scripts().Problems())
			FAIL_CHECK(problem.What.Describe());
	}

	std::shared_ptr<MemoryNetwork> Way = std::make_shared<MemoryNetwork>();
	NetworkConditions Conditions;
};

// Lobbies that everybody in the test sees at once.
struct Board
{
	struct Service final : LobbyService
	{
		explicit Service(Board& on)
			: On(on)
		{
		}
		~Service() override { Service::Close(); }
		Result<void> Open(const LobbyGame&, const Lobby& lobby) override
		{
			if (lobby.Data.contains("forbidden"))
				return Error{"the board does not take that"};
			On.All[this] = lobby;
			return {};
		}
		void Close() override { On.All.erase(this); }
		Result<void> Find(const LobbyGame&, const LobbyData& where) override
		{
			Where = where;
			return {};
		}
		std::optional<LobbyAnswer> Update(double) override
		{
			if (!Where)
				return {};
			LobbyAnswer answer;
			for (const auto& [service, lobby] : On.All)
				if (HasAll(lobby.Data, *Where))
					answer.Lobbies.push_back(lobby);
			if (Where->contains("broken"))
				answer.Problem = "the board fell off the wall";
			Where.reset();
			return answer;
		}
		Result<void> Connect() override
		{
			if (On.IsClosed)
				return Error{"nobody is at the board"};
			IsConnected = true;
			return {};
		}
		std::string MyName() override { return IsConnected ? "Annabel" : ""; }
		std::vector<LobbyFriend> Friends() override { return IsConnected ? On.Friends : std::vector<LobbyFriend>(); }
		Result<void> Invite(const std::string& id) override
		{
			if (id != "ben")
				return Error{"nobody here is called that"};
			On.Invitations.push_back(On.All.at(this));
			return {};
		}
		std::optional<Lobby> TakeInvitation(const LobbyGame&) override
		{
			if (!IsConnected || On.All.contains(this) || On.Invitations.empty())
				return {};
			const Lobby lobby = On.Invitations.back();
			On.Invitations.pop_back();
			return lobby;
		}
		Board& On;
		std::optional<LobbyData> Where;
		bool IsConnected = false;
	};
	std::vector<LobbyKind> Kinds()
	{
		return {{.Name = "board",
			.Open = [this] { return Result(std::unique_ptr<LobbyService>(std::make_unique<Service>(*this))); }}};
	}
	std::map<const LobbyService*, Lobby> All;
	bool IsClosed = false;
	std::vector<LobbyFriend> Friends;
	std::vector<Lobby> Invitations; // That somebody has said yes to.
};

// Writes down all it hears.
constexpr const char* s_Listener = R"(
local Listener = {}
local function Tell(what) Shared.Log = (Shared.Log or "") .. what .. "\n" end
function Listener:OnSessionStart() Tell("in as " .. Network.Me()) end
function Listener:OnSessionEnd(reason, text) Tell("over: " .. reason .. (text ~= "" and ", " .. text or "")) end
function Listener:OnPeerJoined(peer) Tell("+" .. peer) end
function Listener:OnPeerLeft(peer, reason) Tell("-" .. peer .. " " .. reason) end
function Listener:OnMessage(peer, name, values)
	Tell(peer .. " " .. name)
	Shared.Last = values
	if name == "Leave!" then Network.Leave() end
end
return Listener
)";

struct Listening : TwoPlayers
{
	Listening()
	{
		Listener = Write("Listener", s_Listener);
		Put("Listener", {{.Script = Listener}});
	}
	void Connect()
	{
		Host = Make(Connected(1));
		Guest = Make(Connected(2));
		Both(1);
		CHECK_EQ(Ask(*Host, "Network.Host('memory:a', { Name = 'Ann' })"), Json(""));
		CHECK_EQ(Ask(*Guest, "Network.Join('memory:a', { Name = 'Ben' })"), Json(""));
		Both(5);
	}
	void Both(int steps)
	{
		for (int i = 0; i < steps; i++)
		{
			Host->Step();
			Guest->Step();
		}
	}
	static std::string TakeLog(Simulation& game)
	{
		const Json log = Ask(game, "local log = Shared.Log Shared.Log = nil return log or ''");
		return log.AsString();
	}

	AssetId Listener;
	std::unique_ptr<Simulation> Host, Guest;
};

} // namespace

TEST_SUITE_BEGIN("GameNetwork");

TEST_CASE("Two scripts play a match over a bad network, through another scene, and once more without a network")
{
	TwoPlayers stage;
	stage.Conditions = {.Delay = 60, .Jitter = 30, .Loss = 0.2f, .Doubled = 0.1f, .Swapped = 0.1f};
	// A ball goes to and fro until one misses. Who has three points takes both to the next scene, and there it ends.
	const AssetId script = stage.Write("Player", R"(
local Player = {}
Player.Values = { {"Joins", false} }
local function Tell(...) table.insert(Shared.Log, Game.Step() .. ": " .. table.concat({...}, " ")) end
function Player:Create()
	self.Mine, self.Theirs = 0, 0
	if Network.State() == "Running" then
		Tell("round 2 in", World.Scene(), "with", #Network.Peers(), "other")
		if Network.IsHost() then self:Hit() end
		return
	end
	Shared.Log = {}
	local problem = self.Joins and Network.Join("memory:table", { Name = "Ben" })
		or not self.Joins and Network.Host("memory:table", { Name = "Ann" })
	assert(problem == "", problem)
end
function Player:Hit()
	Network.Send("Ball", { At = Vec3(math.random(), 1, 0), Turn = Rotation.Degrees(0, 90, 0), Spin = { 1, 2.5, "left" } })
end
function Player:Miss()
	self.Theirs = self.Theirs + 1
	Network.Send("Missed", { Points = self.Theirs })
	Tell("missed", self.Mine, self.Theirs)
end
function Player:OnPeerJoined(peer)
	Tell("joined", peer, Network.Members()[1].Name, Network.Members()[2].Name)
	if Network.IsHost() then self:Hit() end
end
function Player:OnMessage(peer, name, values)
	if name == "Aim" then
		self.Entity.Transform.Position = values.At
		return
	end
	Tell(name, tostring(values.At), tostring(values.Points))
	if name == "Ball" then
		assert(values.Spin[2] == 2.5 and values.Spin[3] == "left" and values.Turn:Angle(Rotation.Degrees(0, 90, 0)) < 0.1)
		if math.random() < 0.3 then self:Miss() else self:Hit() end
	elseif name == "Missed" then
		self.Mine = values.Points
		if self.Mine < 3 then
			self:Hit()
		elseif World.Scene() == "Scenes/First.scene" then
			Network.Send("Next")
			World.Load("Scenes/Second.scene")
		else
			Network.Send("Bye", { Ping = Network.Ping(peer) or 0 })
			self:After(0.5, Network.Leave)
		end
	elseif name == "Next" then
		World.Load("Scenes/Second.scene")
	end
end
function Player:Update()
	local place = self.Entity.WorldPosition
	Tell("sees", tostring(place), tostring(Network.Ping(Network.IsHost() and 2 or 1)))
	Network.Send("Aim", { At = Vec3(Game.Step(), Network.Me(), 0) }, { Way = "Newest" })
end
function Player:OnSessionEnd(reason) Tell("over", reason) Shared.IsOver = true end
return Player
)");
	const Entity player = stage.Put("Player", {{.Script = script}});
	{
		World second(stage.Registry);
		const Entity entity = second.Create("Player");
		second.Add(entity, Transform());
		second.Add(entity, Scripts{{{.Script = script}}});
		REQUIRE(SaveSceneFile(stage.Folder / "Scenes/Second.scene", second));
	}
	const std::string readLog = "table.concat(Shared.Log, '\\n')";
	const auto join = [&](bool joins)
	{ stage.Scene.TryGet<Scripts>(player)->List[0].Values = {{.Name = "Joins", .Value = joins}}; };

	std::string before; // From the same seeds the same match comes out.
	for (int time = 0; time < 2; time++)
	{
		const auto ofHost = std::make_shared<NetworkRecording>(), ofGuest = std::make_shared<NetworkRecording>();
		NetworkOptions network = stage.Connected(1);
		network.Record = ofHost;
		join(false);
		const std::unique_ptr<Simulation> host = stage.Make(network, 3);
		network = stage.Connected(2);
		network.Record = ofGuest;
		join(true);
		const std::unique_ptr<Simulation> guest = stage.Make(network, 4);
		int steps = 0;
		const auto isOver = [&]
		{
			return stage.Ask(*host, "Shared.IsOver and true or false").AsBool() &&
				   stage.Ask(*guest, "Shared.IsOver and true or false").AsBool();
		};
		for (; steps < 20'000 && (steps % 10 || steps == 0 || !isOver()); steps++)
		{
			host->Step();
			guest->Step();
		}
		stage.ExpectGood(*host);
		stage.ExpectGood(*guest);
		CHECK(isOver());
		const std::string logs[] = {stage.Ask(*host, readLog).AsString(), stage.Ask(*guest, readLog).AsString()};
		for (const std::string& log : logs)
		{
			CHECK(Contains(log, "joined"));
			CHECK(Contains(log, "round 2 in Scenes/Second.scene with 1 other"));
			CHECK(Contains(log, "over"));
		}
		if (time == 1)
		{
			CHECK_EQ(logs[0] + logs[1], before);
			break;
		}
		before = logs[0] + logs[1];

		// Nobody is there now, and nothing connects them.
		for (const bool isGuest : {false, true})
		{
			CAPTURE(isGuest);
			join(isGuest);
			const std::unique_ptr<Simulation> again =
				stage.Make({.Replay = isGuest ? ofGuest : ofHost}, isGuest ? 4 : 3);
			for (int i = 0; i < steps; i++)
				again->Step();
			stage.ExpectGood(*again);
			CHECK_EQ(stage.Ask(*again, readLog), Json(logs[isGuest]));
			CHECK(again->Network().Session() == nullptr);
			CHECK_EQ(WriteJson(SaveScene(again->Content())), WriteJson(SaveScene((isGuest ? guest : host)->Content())));
		}
	}
}

TEST_CASE_FIXTURE(Listening, "Scripts hear who comes, who goes, and why it ends")
{
	Host = Make(Connected(1));
	Guest = Make(Connected(2));
	Both(1);
	CHECK_EQ(Ask(*Host, "Network.State()"), Json("Idle"));
	CHECK_EQ(Ask(*Host, "Network.Me()"), Json(0));
	CHECK_EQ(Ask(*Host, "Network.Send('Hello')"), Json(false));
	CHECK_CONTAINS(Ask(*Host, "Network.Host('steam:1')").AsString(), "An address begins with 'memory:'");
	CHECK_EQ(Ask(*Host, "Network.State()"), Json("Idle"));
	CHECK_CONTAINS(Ask(*Guest, "Network.Join('memory:')").AsString(), "memory:");

	Connect();
	CHECK_EQ(TakeLog(*Host), "in as 1\n+2\n");
	CHECK_EQ(TakeLog(*Guest), "in as 2\n+1\n");
	CHECK_EQ(Ask(*Host, "Network.IsHost() and Network.Address()"), Json("memory:a"));
	CHECK_EQ(Ask(*Guest, "Network.IsHost()"), Json(false));
	CHECK_EQ(WriteJson(Ask(*Guest, "Network.Members()"), JsonStyle::Compact),
		R"([{"Id":1,"Name":"Ann"},{"Id":2,"Name":"Ben"}])");
	CHECK_EQ(WriteJson(Ask(*Guest, "Network.Peers()"), JsonStyle::Compact), "[1]");
	CHECK_CONTAINS(Ask(*Host, "Network.Host('memory:b')").AsString(), "in a session already");
	Both(60);
	CHECK(Ask(*Guest, "Network.Ping(1)").AsReal() < 0.1);
	CHECK(Ask(*Guest, "Network.Ping(2)").IsNull());
	CHECK(Ask(*Guest, "Network.Ping(7)").IsNull());

	CHECK_EQ(Ask(*Guest, "Network.Remove(1)"), Json(false));
	CHECK_EQ(Ask(*Host, "Network.Remove(1)"), Json(false));
	CHECK_EQ(Ask(*Host, "Network.Remove(2, 'You sleep')"), Json(true));
	Both(3);
	CHECK_EQ(TakeLog(*Host), "-2 Removed\n");
	CHECK_EQ(TakeLog(*Guest), "over: Removed, You sleep\n");
	CHECK_EQ(Ask(*Guest, "Network.State()"), Json("Ended"));
	CHECK_EQ(Ask(*Host, "Network.Send('Hello', {}, { To = 2 })"), Json(false)); // Gone is no mistake of the script.

	CHECK_EQ(Ask(*Guest, "Network.Join('memory:a')"), Json(""));
	Both(3);
	CHECK_EQ(TakeLog(*Guest), "in as 3\n+1\n");
	TakeLog(*Host);
	// Once more at the same address, while the old session still says goodbye.
	CHECK_EQ(Ask(*Host, "Network.Leave() return Network.State()"), Json("Ended"));
	CHECK_EQ(Ask(*Host, "Network.Host('memory:a')"), Json(""));
	Both(3);
	CHECK_EQ(TakeLog(*Host), "over: Left\nin as 1\n");
	CHECK_EQ(TakeLog(*Guest), "over: HostLeft\n");

	CHECK_EQ(Ask(*Guest, "Network.Join('memory:nobody')"), Json(""));
	Both(3);
	CHECK_CONTAINS(TakeLog(*Guest), "over: Unreachable");
	Settings.Network.Version = 2;
	Guest = Make(Connected(2));
	Both(1);
	Ask(*Guest, "Network.Join('memory:a')");
	Both(3);
	CHECK_CONTAINS(TakeLog(*Guest), "over: OtherVersion");
	// Two projects that are called differently are the same game if they say so.
	Settings.Network = {.Game = "Duel"};
	Settings.Name = "Duel Deluxe";
	Guest = Make(Connected(2));
	Both(1);
	Ask(*Guest, "Network.Join('memory:a')");
	Both(3);
	CHECK_EQ(TakeLog(*Guest), "in as 2\n+1\n");
	TakeLog(*Host);
	Guest.reset(); // Whoever ends the game says goodbye.
	Host->Step();
	CHECK_EQ(TakeLog(*Host), "-2 Left\n");
	ExpectGood(*Host);
}

TEST_CASE_FIXTURE(Listening, "A message brings what a script put in, and nothing that means something else there")
{
	Connect();
	const auto send = [&](const std::string& values)
	{
		CHECK_EQ(Ask(*Host, "Network.Send('It', " + values + ")"), Json(true));
		Both(1);
		CHECK_EQ(Ask(*Guest, "Shared.Last ~= nil"), Json(true));
	};
	send(R"({ Whole = -5, Large = math.maxinteger, Half = 0.5, Third = 1 / 3, No = false, Yes = true, Text = "Größe",
		Two = Vec2(1, 2), Place = Vec3(1, 2, 3), Four = Vec4(1, 2, 3, 4), Turn = Rotation.Degrees(0, 90, 0),
		List = { 1, { 2 }, "three" }, Deep = { Deeper = { Deepest = 1 } }, Empty = {} })");
	for (const char* line : {"Whole == -5 and math.type(it.Whole) == 'integer'", "Large == math.maxinteger",
			 "Half == 0.5", "Third == 1 / 3", "No == false", "Yes == true", "Text == 'Größe'", "Two == Vec2(1, 2)",
			 "Place == Vec3(1, 2, 3)", "Four == Vec4(1, 2, 3, 4)", "Turn:Angle(Rotation.Degrees(0, 90, 0)) < 0.1",
			 "List[1] == 1 and it.List[2][1] == 2 and it.List[3] == 'three' and #it.List == 3",
			 "Deep.Deeper.Deepest == 1", "Empty ~= nil and next(it.Empty) == nil"})
	{
		INFO(line);
		CHECK_EQ(Ask(*Guest, std::string("local it = Shared.Last return it.") + line), Json(true));
	}
	send("{ Own = setmetatable({ Size = 3 }, { __index = { Large = true } }) }"); // What is in it, no more.
	CHECK_EQ(Ask(*Guest, "Shared.Last.Own.Size == 3 and Shared.Last.Own.Large == nil"), Json(true));
	Ask(*Host, "Network.Send('Nothing')");
	Both(1);
	CHECK_EQ(Ask(*Guest, "type(Shared.Last) == 'table' and next(Shared.Last) == nil"), Json(true));
	send("{ Path = string.rep('a', 60000) }");
	CHECK_EQ(Ask(*Guest, "#Shared.Last.Path"), Json(60000));

	const auto deny = [&](const std::string& values) { return Deny(*Host, "Network.Send('It', " + values + ")"); };
	CHECK_CONTAINS(deny("{ Who = World.Find('Listener') }"), "values.Who is an Entity");
	CHECK_CONTAINS(deny("{ List = { 1, print } }"), "values.List[2] is a function. What can be sent are");
	CHECK_CONTAINS(deny("{ Where = World.Find('Listener').Transform }"), "values.Where is a Transform");
	CHECK_CONTAINS(deny("{ What = Assets.Get('Cube') }"), "Send its Path");
	CHECK_CONTAINS(deny("{ Where = World }"), "values.Where belongs to the engine");
	CHECK_CONTAINS(deny("World.Find('Listener'):Script('Listener')"), "values belongs to the engine");
	CHECK_CONTAINS(deny("{ 1, 2, Name = 3 }"), "a list with gaps or with names in it");
	CHECK_CONTAINS(deny("{ [true] = 1 }"), "values has true for a name");
	CHECK_CONTAINS(deny("{ [10] = 1 }"), "for a name");
	CHECK_CONTAINS(deny("{ Far = 1 / 0 }"), "values.Far has to be a number that others can use");
	CHECK_CONTAINS(deny("{ Text = '\\xff' }"), "values.Text is no text");
	CHECK_CONTAINS(deny("{ Text = string.rep('a', 70000) }"), "too large");
	CHECK_CONTAINS(
		deny("(function() local all = {} for i = 1, 100000 do all[i] = i end return all end)()"), "too large");
	CHECK_CONTAINS(Deny(*Host, "local loop = {} loop.Loop = loop Network.Send('It', loop)"), "contains itself");
	CHECK_CONTAINS(Deny(*Host, "Network.Send('')"), "needs a name");
	CHECK_CONTAINS(Deny(*Host, "Network.Send('It', {}, { Way = 'Fast' })"), "Way");
	CHECK_EQ(Ask(*Host, "Network.Send('It', {}, { To = 1 })"), Json(false)); // Oneself.
	ExpectGood(*Guest);
}

TEST_CASE_FIXTURE(Listening, "Whoever leaves hears nothing more, and a pause menu keeps nobody from hearing")
{
	Connect();
	TakeLog(*Host);
	TakeLog(*Guest);
	Ask(*Host, "Network.Send('One') Network.Send('Leave!') Network.Send('Three')");
	Both(3);
	CHECK_EQ(TakeLog(*Guest), "1 One\n1 Leave!\nover: Left\n");
	CHECK_EQ(TakeLog(*Host), "-2 Left\n");

	Scene.Add(Scene.Create("Pause"), Canvas{.Purpose = CanvasPurpose::PauseMenu});
	Guest = Make(Connected(2));
	Guest->Step();
	CHECK_EQ(Ask(*Guest, "Game.IsPaused()"), Json(true));
	Ask(*Guest, "Network.Join('memory:a')");
	Both(5);
	Ask(*Host, "Network.Send('Come on')");
	Both(1);
	CHECK_EQ(TakeLog(*Guest), "in as 3\n+1\n1 Come on\n");
	Both(60 * 20); // Longer than anybody waits for one who is silent.
	CHECK_EQ(Ask(*Host, "#Network.Peers()"), Json(1));
}

TEST_CASE_FIXTURE(Listening, "A session that somebody outside begins is noted, and there again when it is played again")
{
	const auto record = std::make_shared<NetworkRecording>();
	NetworkOptions network = Connected(1);
	network.Record = record;
	Host = Make(network);
	Guest = Make(Connected(2));
	Both(2);
	REQUIRE(Host->Network().BeginFromOutside(true, "memory:a", {}));
	CHECK_FALSE(Host->Network().BeginFromOutside(true, "memory:b", {}).IsOk());
	CHECK(Host->Network().State() == SessionState::Idle); // Until its next step.
	REQUIRE(Guest->Network().BeginFromOutside(false, "memory:a", {}));
	Both(10);
	Guest->Network().LeaveFromOutside();
	Both(3);
	const std::string log = TakeLog(*Host);
	CHECK_EQ(log, "in as 1\n+2\n-2 Left\n");
	const uint64_t steps = Host->StepCount();
	Host = Make({.Replay = record});
	while (Host->StepCount() < steps)
		Host->Step();
	CHECK_EQ(TakeLog(*Host), log);
	CHECK_FALSE(Host->Network().BeginFromOutside(true, "memory:b", {}).IsOk());

	// A game that does something else than it did ends the session instead of going on with half of it.
	Host = Make({.Replay = record});
	Host->Step();
	CHECK_CONTAINS(Ask(*Host, "Network.Host('memory:a')").AsString(), "no such session");
	for (int i = 0; i < 20; i++)
		Host->Step();
	CHECK_EQ(TakeLog(*Host), "");
}

TEST_CASE("Two scripts find each other by a code, and once more without a network")
{
	Board board;
	TwoPlayers stage;
	const AssetId script = stage.Write("Seeker", R"(
local Seeker = {}
Seeker.Values = { {"Joins", false} }
local function Tell(what) Shared.Log = (Shared.Log or "") .. what .. "\n" end
function Seeker:Create()
	if self.Joins then self:Every(0.2, function() if Network.State() == "Idle" then self:Look() end end) return end
	assert(Lobbies.Open("board", {}) ~= "")                        -- There is no session yet.
	Tell(Network.Host("memory:hidden", { Name = "Ann", Most = 2 }))
	self.Code = Lobbies.MakeCode()
	Tell("the code is " .. self.Code)
	Tell(Lobbies.Open("board", { forbidden = "yes" }))
	Tell(Lobbies.Open("nowhere", {}))
	Tell(Lobbies.Open("board", { code = self.Code, rounds = 3 }))
end
function Seeker:Look() Tell(Lobbies.Find("board", { rounds = "3" })) end
function Seeker:OnLobbies(lobbies, problem)
	Tell("found " .. #lobbies .. problem)
	local lobby = lobbies[1]
	if lobby and Network.State() == "Idle" then
		Tell(lobby.Name .. lobby.Members .. "/" .. lobby.Most .. lobby.Data.code)
		Tell(Network.Join(lobby.Address, { Name = "Ben" }))
	elseif lobby then
		Tell("now " .. lobby.Members)
		Lobbies.Find("board", { broken = "yes" })
	elseif problem ~= "" then
		self:After(0.2, Network.Leave)
	end
end
function Seeker:OnSessionStart() if self.Joins then self:After(0.2, function() self:Look() end) end end
function Seeker:OnSessionEnd(reason) Tell("over " .. reason) end
return Seeker
)");
	const Entity seeker = stage.Put("Seeker", {{.Script = script}});
	const auto join = [&](bool joins)
	{ stage.Scene.TryGet<Scripts>(seeker)->List[0].Values = {{.Name = "Joins", .Value = joins}}; };
	const std::shared_ptr<NetworkRecording> records[] = {
		std::make_shared<NetworkRecording>(), std::make_shared<NetworkRecording>()};
	std::unique_ptr<Simulation> games[2];
	constexpr int steps = 120;
	for (const int i : {1, 0}) // Who seeks finds nobody at first.
	{
		NetworkOptions network = stage.Connected(1);
		network.Lobbies = board.Kinds();
		network.Record = records[i];
		join(i == 1);
		games[i] = stage.Make(network);
		for (int step = 0; step < 30; step++)
			for (const std::unique_ptr<Simulation>& game : games)
				if (game)
					game->Step();
	}
	for (int step = 0; step < steps; step++)
		for (const std::unique_ptr<Simulation>& game : games)
			game->Step();
	std::string logs[2];
	for (const int i : {0, 1})
	{
		stage.ExpectGood(*games[i]);
		logs[i] = stage.Ask(*games[i], "Shared.Log").AsString();
	}
	REQUIRE_EQ(board.All.size(), 1);
	CHECK_EQ(board.All.begin()->second.Address, "memory:hidden");
	const std::string code = board.All.begin()->second.Data.at("code");
	CHECK_CONTAINS(logs[0], "\nthe code is " + code +
								"\nthe board does not take that\nnothing here has lobbies called "
								"'nowhere'. There is 'board'\n\n");
	CHECK_CONTAINS(logs[1], "\nfound 0\n");
	CHECK_CONTAINS(logs[1], "\nfound 1\nAnn1/2" + code + "\n\n");
	CHECK_CONTAINS(logs[1], "\nfound 1\nnow 2\nfound 0the board fell off the wall\n");
	CHECK_CONTAINS(logs[1], "\nover Left\n");
	CHECK_EQ(board.All.begin()->second.Members, 1); // The other one has left again.

	for (const int i : {0, 1})
	{
		CAPTURE(i);
		join(i == 1);
		const std::unique_ptr<Simulation> again = stage.Make({.Replay = records[i]});
		while (again->StepCount() < games[i]->StepCount())
			again->Step();
		stage.ExpectGood(*again);
		CHECK_EQ(stage.Ask(*again, "Shared.Log"), Json(logs[i]));
	}
	stage.Ask(*games[0], "Network.Leave()");
	CHECK(board.All.empty()); // Gone with the session.
	CHECK_CONTAINS(stage.Deny(*games[0], "Lobbies.Find('board', { 'K7QX2M' })"), "need names");
	CHECK_CONTAINS(
		stage.Deny(*games[0], "Lobbies.Find('board', { code = {} })"), "'code' has to be a text or a number");
	CHECK_CONTAINS(stage.Deny(*games[0], "Lobbies.Find('board', { code = ('x'):rep(200) })"), "at most 128 bytes");
}

TEST_CASE("A script asks a friend in, and once more without a network")
{
	Board board;
	board.Friends = {{"ben", "Ben", true, true}, {"zoe", "Zoe", false, false}};
	board.IsClosed = true;
	TwoPlayers stage;
	const AssetId script = stage.Write("Inviter", R"(
local Inviter = {}
Inviter.Values = { {"Waits", false} }
local function Tell(what) Shared.Log = (Shared.Log or "") .. what .. "\n" end
function Inviter:Create()
	Tell("problem: " .. Lobbies.Connect("board"))
	Tell("name: " .. Lobbies.MyName("board"))
	Tell("elsewhere: " .. Lobbies.Connect("nowhere"))
	if self.Waits then self:Every(0.1, function() if Network.State() == "Idle" then Lobbies.Connect("board") end end) return end
	self:After(0.5, function()
		Tell("later: " .. Lobbies.Connect("board") .. Lobbies.MyName("board"))
		for _, known in ipairs(Lobbies.Friends("board")) do
			Tell(known.Id .. known.Name .. tostring(known.IsOnline) .. tostring(known.IsPlaying))
		end
		Network.Host("memory:hidden", { Name = "Ann" })
		Tell(Lobbies.Invite("board", "ben"))
		Lobbies.Open("board", { map = "Harbour" })
		Tell(Lobbies.Invite("board", "nobody"))
		Tell("asked: " .. Lobbies.Invite("board", "ben"))
	end)
end
function Inviter:OnInvited(lobby)
	Tell("invited by " .. lobby.Name .. " to " .. lobby.Data.map)
	Tell("joining: " .. Network.Join(lobby.Address))
end
function Inviter:OnSessionStart() Tell("in") end
return Inviter
)");
	const Entity inviter = stage.Put("Inviter", {{.Script = script}});
	const std::shared_ptr<NetworkRecording> records[] = {
		std::make_shared<NetworkRecording>(), std::make_shared<NetworkRecording>()};
	std::unique_ptr<Simulation> games[2];
	const auto wait = [&](bool waits)
	{ stage.Scene.TryGet<Scripts>(inviter)->List[0].Values = {{.Name = "Waits", .Value = waits}}; };
	for (const int i : {0, 1})
	{
		NetworkOptions network = stage.Connected(1);
		network.Lobbies = board.Kinds();
		network.Record = records[i];
		wait(i == 1);
		games[i] = stage.Make(network);
	}
	std::string logs[2];
	for (int step = 0; step < 90; step++)
	{
		for (const std::unique_ptr<Simulation>& game : games)
			game->Step();
		board.IsClosed = false;
	}
	for (const int i : {0, 1})
	{
		stage.ExpectGood(*games[i]);
		logs[i] = stage.Ask(*games[i], "Shared.Log").AsString();
	}
	const std::string first = "problem: nobody is at the board\nname: \nelsewhere: nothing here has lobbies called "
							  "'nowhere'. There is 'board'\n";
	CHECK_EQ(logs[0], first + "later: Annabel\nbenBentruetrue\nzoeZoefalsefalse\n"
							  "there is no lobby open in 'board' that anybody could be asked into\n"
							  "nobody here is called that\nasked: \nin\n");
	CHECK_EQ(logs[1], first + "invited by Ann to Harbour\njoining: \nin\n");

	for (const int i : {0, 1})
	{
		CAPTURE(i);
		wait(i == 1);
		const std::unique_ptr<Simulation> again = stage.Make({.Replay = records[i]});
		while (again->StepCount() < games[i]->StepCount())
			again->Step();
		stage.ExpectGood(*again);
		CHECK_EQ(stage.Ask(*again, "Shared.Log"), Json(logs[i]));
		CHECK_FALSE(again->Network().ConnectLobbiesFromOutside("board"));
		CHECK_FALSE(again->Network().InviteFromOutside({}));
	}
}

TEST_CASE("An exported game connects at its start what wants that, and goes on without it")
{
	struct Service final : LobbyService
	{
		explicit Service(std::vector<std::string>& heard, bool isThere)
			: Heard(heard),
			  IsThere(isThere)
		{
		}
		Result<void> Open(const LobbyGame&, const Lobby&) override { return {}; }
		void Close() override {}
		Result<void> Find(const LobbyGame&, const LobbyData&) override { return {}; }
		std::optional<LobbyAnswer> Update(double) override { return {}; }
		Result<void> Connect() override
		{
			Heard.push_back("connected");
			return IsThere ? Result<void>() : Error{"nobody is signed in"};
		}
		void TakeArguments(const std::vector<std::string>& arguments) override
		{
			Heard.insert(Heard.end(), arguments.begin(), arguments.end());
		}
		std::vector<std::string>& Heard;
		bool IsThere;
	};
	std::vector<std::string> early, late, missing;
	const auto kind = [](const char* name, std::vector<std::string>& heard, bool isThere, bool isEarly)
	{
		return LobbyKind{.Name = name,
			.Open = [&heard, isThere]
			{ return Result(std::unique_ptr<LobbyService>(std::make_unique<Service>(heard, isThere))); },
			.ConnectsAtStart = isEarly};
	};
	TwoPlayers stage;
	NetworkOptions network = stage.Connected(1);
	network.Lobbies = {
		kind("missing", missing, false, true), kind("early", early, true, true), kind("late", late, true, false)};
	const auto alone = stage.Make(stage.Connected(2)), game = stage.Make(network);
	CHECK_FALSE(game->Network().IsUsed());
	game->Network().ConnectAtStart({"+to", "7"});
	CHECK_EQ(early, std::vector<std::string>{"connected", "+to", "7"});
	CHECK_EQ(missing, std::vector<std::string>{"connected"});
	CHECK_EQ(late, std::vector<std::string>());
	CHECK(game->Network().IsUsed()); // Somebody may ask it in.
	game->Step();
	network.Lobbies = {kind("missing", missing, false, true)};
	const auto without = stage.Make(network);
	without->Network().ConnectAtStart({});
	CHECK_FALSE(without->Network().IsUsed());

	alone->Network().ConnectAtStart({});
	CHECK_FALSE(alone->Network().IsUsed());
	REQUIRE(alone->Network().BeginFromOutside(true, "memory:alone", {}).IsOk());
	alone->Step();
	CHECK(alone->Network().IsUsed());
	alone->Network().LeaveFromOutside();
	alone->Step();
	CHECK_FALSE(alone->Network().IsUsed());
}

TEST_CASE_FIXTURE(Listening, "Messages that no script has written are left out, whatever is in them")
{
	const auto message = [](const std::string& name, uint32_t number)
	{
		PacketWriter packet;
		packet.Text(name);
		packet.Unsigned(number);
		packet.Bool(false);
		return packet.Take();
	};
	const auto record = std::make_shared<NetworkRecording>();
	NetworkView view{.State = SessionState::Running, .IsHost = true, .Me = 1, .Members = {{1, ""}, {2, ""}, {3, ""}}};
	const auto add = [&](uint64_t step, std::vector<SessionEvent> events)
	{ record->Entries.push_back({.Step = step, .View = view, .Events = std::move(events)}); };
	const auto from = [](PeerId peer, std::vector<std::byte> bytes)
	{ return SessionEvent{.Peer = peer, .Channel = NetworkAccess::ScriptChannel, .Bytes = std::move(bytes)}; };

	// Of one name only what is newer than the last counts. Others have their own, and so have other peers.
	add(1, {from(2, message("Aim", 5)), from(2, message("Move", 4)), from(2, message("Aim", 3)),
			   from(3, message("Aim", 3)), from(2, message("Aim", 5)), from(2, message("Shot", 0)),
			   from(2, message("Shot", 0)), from(2, message("Aim", 6))});
	// Of a plugin.
	add(2, {SessionEvent{.Peer = 2, .Channel = NetworkAccess::FirstChannel, .Bytes = message("No", 0)}});

	// One with everything in it, damaged in every way.
	std::vector<std::byte> good;
	{
		TwoPlayers other;
		other.Put("Listener", {{.Script = other.Write("Listener", s_Listener)}});
		NetworkOptions network = other.Connected(1);
		network.Record = std::make_shared<NetworkRecording>();
		const std::unique_ptr<Simulation> receiver = other.Make(network), sender = other.Make(other.Connected(2));
		REQUIRE(receiver->Network().BeginFromOutside(true, "memory:a", {}));
		REQUIRE(sender->Network().BeginFromOutside(false, "memory:a", {}));
		for (int i = 0; i < 5; i++)
		{
			receiver->Step();
			sender->Step();
		}
		CHECK_EQ(Ask(*sender, "Network.Send('All', { A = 1, B = { 1, 2.5, 1 / 3, 'text', true }, C = Vec3(1, 2, 3), "
							  "D = { E = { F = Rotation.Degrees(1, 2, 3), G = Vec2(1, 2) } } })"),
			Json(true));
		sender->Step();
		receiver->Step();
		good = network.Record->Entries.back().Events.at(0).Bytes;
	}
	std::mt19937_64 random(7);
	constexpr int steps = 20, each = 5000;
	for (int step = 0; step < steps; step++)
	{
		std::vector<SessionEvent> events;
		for (int i = 0; i < each; i++)
		{
			std::vector<std::byte> bytes = good;
			if (random() % 4 == 0)
				bytes.resize(random() % bytes.size());
			for (uint64_t changes = 1 + random() % 4; changes > 0 && !bytes.empty(); changes--)
				bytes[random() % bytes.size()] ^= static_cast<std::byte>(1 << random() % 8);
			events.push_back(from(3, std::move(bytes)));
		}
		add(3 + static_cast<uint64_t>(step), std::move(events));
	}
	add(3 + steps, {from(3, good)});

	Host = Make({.Replay = record});
	Host->Step();
	CHECK_EQ(TakeLog(*Host), "2 Aim\n2 Move\n3 Aim\n2 Shot\n2 Shot\n2 Aim\n");
	Host->Step();
	CHECK_EQ(TakeLog(*Host), "");
	for (int i = 0; i < steps; i++)
	{
		Host->Step();
		TakeLog(*Host);
	}
	ExpectGood(*Host);
	Host->Step();
	CHECK_EQ(TakeLog(*Host), "3 All\n");
	CHECK_EQ(Ask(*Host, "Shared.Last.B[4]"), Json("text"));
}

TEST_CASE_FIXTURE(Listening, "A way can be made bad while the game goes on")
{
	Connect();
	TakeLog(*Guest);
	REQUIRE(Host->Network().SetConditions({.Delay = 500}));
	Ask(*Host, "Network.Send('Late')");
	Both(20);
	CHECK_EQ(TakeLog(*Guest), "");
	Both(20);
	CHECK_EQ(TakeLog(*Guest), "1 Late\n");
	CHECK_FALSE(Make({})->Network().SetConditions({.Delay = 500})); // As in a game that was exported.
}

TEST_SUITE_END();

} // namespace Engine
