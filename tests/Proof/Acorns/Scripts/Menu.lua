-- What the buttons of all menus do, by their names.
local Menu = {}

function Menu:OnClick(button)
	Sound.Play("Sounds/Lantern.wav", { Group = "Effects" })
	if button.Name == "Play" then
		self.Entity.Canvas.IsShown = false
		World.Find("Rules"):Script("Rules"):Begin()
	elseif button.Name == "Go On" then
		self.Entity.Canvas.IsShown = false
	elseif button.Name == "Play Again" then
		World.Reload()
	elseif button.Name == "Quit" then
		Game.Quit()
	end
end

return Menu
