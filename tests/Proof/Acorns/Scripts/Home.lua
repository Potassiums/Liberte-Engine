-- The hollow tree at the end.
local Home = {}

function Home:OnTouch(touch)
	if touch.Other and touch.Other.Name == "Fox" and not Shared.IsOver then
		World.Find("Rules"):Script("Rules"):Win()
	end
end

return Home
