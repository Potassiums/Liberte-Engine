// What a player may choose about how the game is drawn.
#include "Engine/Render/GraphicsSettings.h"
#include "Engine/Script/ScriptBind.h"

namespace Engine
{

void AddGraphicsApi(ApiBuilder& api)
{
	api.Table("Graphics",
		"What the game asks of the graphics card. It begins with what the project says, and stays as it is from one "
		"scene to the next");
	api.Function("Get", {}, "As it is now.", [](ScriptCall& call) { return call.Game().Graphics(); });
	api.Function("Set", {"settings"}, "What the table does not name stays as it is.",
		[](ScriptCall& call, const GraphicsSettings&)
		{
			// That has been read, so there is nothing wrong with it, but it does not tell what the table left out.
			for (const Field& field : TypeOf<GraphicsSettings>().Fields)
			{
				if (lua_getfield(call.L, 1, field.Name.c_str()) != LUA_TNIL)
					ReadValue(call.L, lua_gettop(call.L), *field.ValueType,
						reinterpret_cast<std::byte*>(&call.Game().Graphics()) + field.Offset, &field,
						{"settings", field.Name});
				lua_pop(call.L, 1);
			}
		});
}

} // namespace Engine
