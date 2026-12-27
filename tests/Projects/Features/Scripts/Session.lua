-- A session with another game: the test plays the scene Guest beside this one, and there IsGuest is set.
local Check = require("Scripts/Check")
local That = Check.That
local Session = {}
Session.Values = {
	{"IsGuest", false},
}
local Address = "memory:features"

function Session:Create()
	self.Heard, self.Peer = {}, 0
	self:Run(self.IsGuest and self.Visit or self.Invite)
end

function Session:OnSessionStart() self.IsIn = true end
function Session:OnSessionEnd(reason, text) self.Ended, self.Text = reason, text end
function Session:OnPeerJoined(peer) self.Peer = peer end
function Session:OnPeerLeft(peer, reason) self.Gone = reason end
function Session:OnLobbies(lobbies, problem) self.Found, self.Problem = lobbies, problem end
function Session:OnInvited(lobby) self.Invited = lobby end
function Session:OnMessage(peer, name, values) self.Heard[name] = values end

function Session:Invite()
	That(Network.State() == "Idle" and Network.Me() == 0, "State without a session")
	That(Network.Host("nowhere") ~= "", "an address that begins with nothing known")
	That(Network.Host(Address, { Name = "Ann", Most = 2 }) == "", "Host")
	That(Network.IsHost() and Network.Address() == Address, "IsHost and Address")
	local code = Lobbies.MakeCode()
	That(#code == 6 and code ~= Lobbies.MakeCode(), "MakeCode")
	That(Lobbies.Open("nowhere", {}) ~= "", "a service that is not there")
	That(Lobbies.Open("local", { code = code, map = "Features", rounds = 3 }) == "", "Open")
	-- Nobody has friends in the local network.
	That(Lobbies.Connect("local") == "" and Lobbies.Connect("nowhere") ~= "", "Connect")
	That(Lobbies.MyName("local") == "" and #Lobbies.Friends("local") == 0, "MyName and Friends")
	That(Lobbies.Invite("local", "Ben") ~= "", "Invite")
	WaitUntil(function() return self.Heard.Hello end)
	Lobbies.Close()
	That(self.IsIn and self.Heard.Hello.At == Vec3(1, 2, 3) and self.Heard.Hello.Names[2] == "two", "OnMessage")
	That(Network.Peers()[1] == self.Peer and Network.Members()[2].Name == "Ben", "Peers and Members")
	WaitUntil(function() return Network.Ping(self.Peer) end)
	That(Network.Send("Bye", {}, { To = self.Peer, Way = "Newest" }), "Send")
	Wait(0.5)
	That(Network.Remove(self.Peer, "It is late"), "Remove")
	WaitUntil(function() return self.Gone end)
	That(self.Gone == "Removed", "OnPeerLeft")
	Network.Leave()
	WaitUntil(function() return self.Ended end)
	That(self.Ended == "Left" and Network.State() == "Ended", "OnSessionEnd")
	Check.Done("Session")
end

function Session:Visit()
	repeat -- Until somebody is there.
		self.Found = nil
		That(Lobbies.Find("local", { map = "Features" }) == "", "Find")
		WaitUntil(function() return self.Found end)
	until #self.Found > 0
	local lobby = self.Found[1]
	That(self.Problem == "" and lobby.Name == "Ann" and lobby.Members == 1 and lobby.Most == 2, "OnLobbies")
	That(#lobby.Data.code == 6 and lobby.Data.rounds == "3", "the texts of a lobby")
	WaitUntil(function() return self.Invited end)
	That(self.Invited.Address == Address and self.Invited.Data.map == "Features", "OnInvited")
	That(Network.Join(lobby.Address, { Name = "Ben" }) == "", "Join")
	WaitUntil(function() return self.IsIn end)
	Network.Send("Hello", { At = Vec3(1, 2, 3), Names = { "one", "two" } })
	WaitUntil(function() return self.Heard.Bye and self.Ended end)
	That(self.Ended == "Removed" and self.Text == "It is late", "OnSessionEnd of a guest")
	Check.Done("Session")
end

return Session
