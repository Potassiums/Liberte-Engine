-- A menu with an input field, which goes away when its button is clicked.
local Check = require("Scripts/Check")
local Menu = {}

function Menu:OnClick(button)
	Check.That(button.Name == "Go", "OnClick comes to the Canvas above the button")
	self.Entity.Canvas.IsShown = false
	Check.Done("Menu")
end

function Menu:OnTextChanged(field, text)
	Check.That(field.Name == "Answer", "OnTextChanged comes to the Canvas above the field")
	Shared.Typed = text
end

function Menu:OnSubmit(field, text)
	Check.That(field.Name == "Answer" and Shared.Typed == text, "OnSubmit comes after OnTextChanged")
	Shared.Submitted = text
end

return Menu
