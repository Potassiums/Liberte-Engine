// The interface of the game: what lies where on the screen, which button is chosen or was clicked, and what was typed.
#include "Engine/Interface/InterfacePlay.h"
#include "Engine/Render/RenderScene.h"
#include "Engine/Script/ScriptBind.h"
#include "Engine/World/Transform.h"

#include <algorithm>
#include <format>

namespace Engine
{

namespace
{

// From the units of a Canvas or of a Box to pixels.
FlatPlace PlaceOf(ScriptCall& call, Entity entity)
{
	const World& world = call.Game().Content();
	const InterfaceLayout layout = call.Game().Interface().LayOutFor(call.Game().Interface().Pixels());
	for (const CanvasPlace& canvas : layout.Canvases)
		if (canvas.Source == entity)
			return canvas.Place;
	if (const BoxPlace* box = layout.Find(entity))
		return box->Place;
	if (const Canvas* canvas = world.TryGet<Canvas>(entity)) // It is not shown, but it is known where it would be.
	{
		const float unit = UnitOf(*canvas, layout.Pixels);
		return {vec2(unit, 0), vec2(0, unit), vec2(0)};
	}
	FailScript(std::format("'{}' {}", world.NameOf(entity),
		world.Has<Box>(entity) ? "is not on the screen: its Canvas is not shown" : "has neither a Canvas nor a Box"));
}

vec2 FromPixels(ScriptCall& call, Entity entity, vec2 pixels)
{
	const std::optional<FlatPlace> back = PlaceOf(call, entity).Inverse();
	return back ? (*back)(pixels) : vec2(0);
}

std::optional<Entity> Living(ScriptCall& call, Entity entity)
{
	return entity != Entity::None && call.Game().Content().IsAlive(entity) ? std::optional(entity) : std::nullopt;
}

Entity ButtonOf(ScriptCall& call, LuaPart* self)
{
	if (!call.Game().Content().Has<Button>(self->At))
		FailScript("works only with a Button");
	return self->At;
}

Entity FieldOf(ScriptCall& call, LuaPart* self)
{
	if (!call.Game().Content().Has<InputField>(self->At))
		FailScript("works only with an InputField");
	return self->At;
}

bool HasNews(ScriptCall& call, Entity field, bool isSubmitted)
{
	return std::ranges::any_of(call.Game().Interface().News(),
		[&](const InterfacePlay::FieldNews& news) { return news.Field == field && news.IsSubmitted == isSubmitted; });
}

} // namespace

void AddInterfaceApi(ApiBuilder& api)
{
	api.Table("Interface",
		"The interface that the player sees on the screen. It consists of entities with a Canvas, a Box, an Image, a "
		"Text, a Button or an InputField, which are changed like any others: self.Entity.Text.Text = \"3\"");
	api.Function("Pixels", {}, "The size of the game's view.",
		[](ScriptCall& call) { return call.Game().Interface().Pixels(); });
	api.Function("SizeOf", {"entity"},
		"The current size of a Box, in units of its Canvas, or the size of the visible area of a Canvas: its Size, or "
		"more on one side.",
		[](ScriptCall& call, LivingEntity entity)
		{
			ScriptGame& game = call.Game();
			const InterfaceLayout layout = game.Interface().LayOutFor(game.Interface().Pixels());
			if (const BoxPlace* box = layout.Find(entity.At))
				return box->Size;
			if (const Canvas* canvas = game.Content().TryGet<Canvas>(entity.At))
				return layout.Pixels / UnitOf(*canvas, layout.Pixels);
			(void)PlaceOf(call, entity.At); // Says what is wrong.
			return vec2(0);
		});
	api.Function("FromPixels", {"pixels", "entity"},
		"Converts a position on the screen to a position in a Canvas or a Box, in its units from its top left corner: "
		"Interface.FromPixels(Input.Pointer(), self.Entity), for example for dragging or a slider.",
		[](ScriptCall& call, vec2 pixels, LivingEntity entity) { return FromPixels(call, entity.At, pixels); });
	api.Function("FromWorld", {"place", "entity"},
		"Converts a position in the world in the same way, or returns nil if it is behind the camera: for example for "
		"a name above a character's head. Use it as the Position of a Box with the Anchor TopLeft.",
		[](ScriptCall& call, const vec3& place, LivingEntity entity) -> std::optional<vec2>
		{
			const World& world = call.Game().Content();
			const vec2 pixels = call.Game().Interface().Pixels();
			const Entity camera = FindCamera(world);
			if (camera == Entity::None)
				return {};
			const Placement stand = FromMatrix(WorldMatrix(world, camera));
			const RenderCamera eye =
				AlignToPixels({stand.Position, stand.Rotation, *world.TryGet<Camera>(camera)}, uvec2(pixels));
			const vec4 seen = ProjectionMatrix(eye.Lens, pixels.x / pixels.y, 1000) * ViewMatrix(eye) * vec4(place, 1);
			if (seen.w <= 0)
				return {};
			const vec2 at = vec2(seen.x / seen.w * 0.5f + 0.5f, 0.5f - seen.y / seen.w * 0.5f) * pixels;
			return FromPixels(call, entity.At, at);
		});
	api.Function("At", {"pixels"},
		"Returns the topmost visible Box at a position on the screen, or nil: for example the Box that an item was "
		"dropped on.",
		[](ScriptCall& call, vec2 pixels)
		{
			const InterfacePlay& play = call.Game().Interface();
			const InterfaceLayout layout = play.LayOutFor(play.Pixels());
			const BoxPlace* box = layout.At(pixels, [](const BoxPlace&) { return true; });
			return Living(call, box ? box->Source : Entity::None);
		});
	api.Function("IsPointerOver", {},
		"Whether the mouse is over a button, an input field or a Box that BlocksPointer, or a menu is shown: clicks "
		"then do not reach the game.",
		[](ScriptCall& call) { return call.Game().Interface().IsPointerOver(); });
	api.Function("Chosen", {},
		"The entity with the button or the input field that the mouse is over or that is selected with the keyboard, "
		"or "
		"nil.",
		[](ScriptCall& call) { return Living(call, call.Game().Interface().Chosen()); });
	api.Function("Choose", {"button"},
		"Selects a button or an input field, as the keyboard does; nil: none. Returns false if it cannot be selected "
		"because it is not "
		"visible or not enabled.",
		[](ScriptCall& call, std::optional<LivingEntity> button)
		{ return call.Game().Interface().Choose(button ? button->At : Entity::None); });

	api.Component("Button");
	api.Function("WasClicked", {}, "Whether it was clicked since the last step, with the mouse, keyboard or a gamepad.",
		[](ScriptCall& call, LuaPart* self) { return call.Game().Interface().WasClicked(ButtonOf(call, self)); });
	api.Function("IsHeld", {}, "Whether it is held down.",
		[](ScriptCall& call, LuaPart* self) { return call.Game().Interface().Held() == ButtonOf(call, self); });
	api.Function("IsChosen", {}, "Whether the mouse is over it or it is selected with the keyboard.",
		[](ScriptCall& call, LuaPart* self) { return call.Game().Interface().Chosen() == ButtonOf(call, self); });

	api.Component("InputField");
	api.Function("Focus", {},
		"Lets the player type into it from now on, with all of its text selected. What was typed is in its Text: "
		"field.Text.Text. While somebody types, the keyboard does not reach the game. Returns false if it is not "
		"visible or not enabled.",
		[](ScriptCall& call, LuaPart* self) { return call.Game().Interface().Focus(FieldOf(call, self)); });
	api.Function("Unfocus", {}, "Ends the typing, if the player types into this one. The text stays as it is.",
		[](ScriptCall& call, LuaPart* self)
		{
			if (InterfacePlay& play = call.Game().Interface(); play.Focused() == FieldOf(call, self))
				play.Unfocus();
		});
	api.Function("IsFocused", {}, "Whether the player types into it.",
		[](ScriptCall& call, LuaPart* self) { return call.Game().Interface().Focused() == FieldOf(call, self); });
	api.Function("WasChanged", {}, "Whether the player has changed its text since the last step.",
		[](ScriptCall& call, LuaPart* self) { return HasNews(call, FieldOf(call, self), false); });
	api.Function("WasSubmitted", {},
		"Whether the player has pressed Enter in it since the last step: Ctrl+Enter if it IsMultiline.",
		[](ScriptCall& call, LuaPart* self) { return HasNews(call, FieldOf(call, self), true); });
}

} // namespace Engine
