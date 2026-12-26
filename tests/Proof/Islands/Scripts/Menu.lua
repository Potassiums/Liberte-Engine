-- What the buttons of all menus do, by their names.
local Menu = {}

function Menu:OnClick(button)
	Sound.Play("Sounds/Plate.wav", { Group = "Effects", Volume = 0.5 })
	if button.Name == "Go On" then
		self.Entity.Canvas.IsShown = false
	elseif button.Name == "Play Again" then
		World.Reload()
	elseif button.Name == "Quit" then
		Game.Quit()
	end
end

return Menu
