#include "Engine/Script/ScriptMessage.h"

#include "Engine/Network/GameNetwork.h"
#include "Engine/Network/Packet.h"
#include "Engine/Script/ScriptConvert.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <format>

namespace Engine
{

namespace
{

constexpr size_t s_LongestName = 64;
constexpr int s_Deepest = 16;
constexpr int s_ShapeBits = 4;

enum class Shape : uint8_t
{
	False,
	True,
	Whole,
	Float, // A number that loses nothing by being one.
	Double,
	Text,
	Vector2,
	Vector3,
	Vector4,
	Rotation,
	List,
	Table,
	Last = Table,
};

void Write(PacketWriter& packet, Shape shape)
{
	packet.Bits(static_cast<uint64_t>(shape), s_ShapeBits);
}

// `where` is what messages call it: "values.Players[2]".
void WriteAt(lua_State* L, int index, PacketWriter& packet, const std::string& where, int depth)
{
	if (depth > s_Deepest || !lua_checkstack(L, 4))
		FailScript(where + " goes too deep, or contains itself");
	if (packet.Written().size() > GameNetwork::MostBytes)
		FailScript(std::format("the message is too large: more than {} KB", GameNetwork::MostBytes / 1024));
	index = lua_absindex(L, index);
	const auto expectFinite = [&](double number)
	{
		if (!std::isfinite(number))
			FailScript(std::format("{} has to be a number that others can use, not {}", where, number));
	};
	switch (lua_type(L, index))
	{
	case LUA_TBOOLEAN:
		Write(packet, lua_toboolean(L, index) ? Shape::True : Shape::False);
		return;
	case LUA_TNUMBER:
	{
		if (lua_isinteger(L, index))
		{
			Write(packet, Shape::Whole);
			packet.Signed(lua_tointeger(L, index));
			return;
		}
		const double number = lua_tonumber(L, index);
		expectFinite(number);
		const bool fits = std::abs(number) <= std::numeric_limits<float>::max() &&
						  static_cast<double>(static_cast<float>(number)) == number;
		Write(packet, fits ? Shape::Float : Shape::Double);
		if (fits)
			packet.Float(static_cast<float>(number));
		else
			packet.Double(number);
		return;
	}
	case LUA_TSTRING:
	{
		size_t length = 0;
		const char* text = lua_tolstring(L, index, &length);
		ExpectText({text, length}, {where});
		Write(packet, Shape::Text);
		packet.Text({text, length});
		return;
	}
	case LUA_TUSERDATA:
		if (const LuaVector* vector = ObjectAt<LuaVector>(L, index, ObjectKind::Vector))
		{
			for (int i = 0; i < vector->Count; i++)
				expectFinite(vector->Value[i]);
			Write(packet, vector->Count == 2 ? Shape::Vector2 : vector->Count == 3 ? Shape::Vector3 : Shape::Vector4);
			for (int i = 0; i < vector->Count; i++)
				packet.Float(vector->Value[i]);
			return;
		}
		if (const LuaRotation* rotation = ObjectAt<LuaRotation>(L, index, ObjectKind::Rotation))
		{
			for (int i = 0; i < 4; i++)
				expectFinite(rotation->Value[i]);
			Write(packet, Shape::Rotation);
			packet.Value(rotation->Value);
			return;
		}
		if (ObjectAt<LuaAsset>(L, index, ObjectKind::Asset))
			FailScript(where + " is an Asset. Send its Path, and let the others call Assets.Get");
		break;
	case LUA_TLIGHTUSERDATA:
		FailScript(where + " is an Entity, which is another one for each player. Send something that all of them know, "
						   "as its Name");
	case LUA_TTABLE:
	{
		// World, or the self of a script. Those look empty, or are full of what is of no use elsewhere.
		if (luaL_getmetafield(L, index, "__metatable") != LUA_TNIL)
			FailScript(where + " belongs to the engine, or is a script. What can be sent are tables of your own");
		const auto count = static_cast<lua_Integer>(lua_rawlen(L, index));
		std::vector<std::string> names;
		lua_Integer numbers = 0;
		lua_pushnil(L);
		while (lua_next(L, index))
		{
			lua_pop(L, 1);
			if (lua_type(L, -1) == LUA_TSTRING)
			{
				size_t length = 0;
				const char* name = lua_tolstring(L, -1, &length);
				ExpectText({name, length}, {where});
				names.emplace_back(name, length);
			}
			else if (lua_isinteger(L, -1) && lua_tointeger(L, -1) >= 1 && lua_tointeger(L, -1) <= count)
				numbers++;
			else
				FailScript(std::format("{} has {} for a name. A table that is sent is a list, or all in it have texts "
									   "for names",
					where, DescribeAt(L, -1)));
		}
		if (numbers != count || (count > 0 && !names.empty()))
			FailScript(where + " is a list with gaps or with names in it. A table that is sent is either a list or has "
							   "names");
		if (count > 0)
		{
			Write(packet, Shape::List);
			packet.Unsigned(static_cast<uint64_t>(count));
			for (lua_Integer i = 1; i <= count; i++)
			{
				lua_rawgeti(L, index, i);
				WriteAt(L, -1, packet, std::format("{}[{}]", where, i), depth + 1);
				lua_pop(L, 1);
			}
			return;
		}
		std::ranges::sort(names); // Lua's own order is no order.
		Write(packet, Shape::Table);
		packet.Unsigned(names.size());
		for (const std::string& name : names)
		{
			packet.Text(name);
			lua_pushlstring(L, name.data(), name.size());
			lua_rawget(L, index);
			WriteAt(L, -1, packet, where + "." + name, depth + 1);
			lua_pop(L, 1);
		}
		return;
	}
	default:
		break;
	}
	FailScript(std::format("{} is {}. What can be sent are numbers, texts, true and false, vectors, rotations, and "
						   "tables of these",
		where, DescribeAt(L, index)));
}

// Without a state it only looks whether all is right.
void ReadAt(PacketReader& packet, lua_State* L, int depth)
{
	const uint64_t bits = packet.Bits(s_ShapeBits);
	if (bits > static_cast<uint64_t>(Shape::Last))
		packet.Fail("it has a value of no known kind");
	if (depth > s_Deepest)
		packet.Fail("it goes too deep");
	if (!packet.IsGood())
		return;
	if (L)
		luaL_checkstack(L, 4, "too much in one message");
	const auto shape = static_cast<Shape>(bits);
	switch (shape)
	{
	case Shape::False:
	case Shape::True:
		if (L)
			lua_pushboolean(L, shape == Shape::True);
		return;
	case Shape::Whole:
	{
		const int64_t number = packet.Signed();
		if (L)
			lua_pushinteger(L, number);
		return;
	}
	case Shape::Float:
	case Shape::Double:
	{
		const double number = shape == Shape::Float ? packet.Float() : packet.Double();
		if (L)
			lua_pushnumber(L, number);
		return;
	}
	case Shape::Text:
	{
		const std::string text = packet.Text();
		if (L)
			lua_pushlstring(L, text.data(), text.size());
		return;
	}
	case Shape::Vector2:
	case Shape::Vector3:
	case Shape::Vector4:
	{
		const int count = 2 + static_cast<int>(shape) - static_cast<int>(Shape::Vector2);
		vec4 value(0.0f);
		for (int i = 0; i < count; i++)
			value[i] = packet.Float();
		if (L)
			PushVector(L, value, count);
		return;
	}
	case Shape::Rotation:
	{
		const quat value = packet.Value<quat>();
		if (L)
			PushRotation(L, value);
		return;
	}
	case Shape::List:
	case Shape::Table:
	{
		// How many it says there are need not be true, so no room is made for them.
		const uint64_t count = packet.Unsigned();
		if (L)
			lua_newtable(L);
		for (uint64_t i = 0; i < count && packet.IsGood(); i++)
		{
			const std::string name = shape == Shape::Table ? packet.Text() : std::string();
			if (L && shape == Shape::Table)
				lua_pushlstring(L, name.data(), name.size());
			ReadAt(packet, L, depth + 1);
			if (!L)
				continue;
			if (shape == Shape::Table)
				lua_rawset(L, -3);
			else
				lua_rawseti(L, -2, static_cast<lua_Integer>(i) + 1);
		}
		return;
	}
	}
}

} // namespace

std::vector<std::byte> WriteScriptMessage(lua_State* L, const std::string& name, uint32_t number, int values)
{
	if (name.empty() || name.size() > s_LongestName)
		FailScript(std::format("a message needs a name of 1 to {} bytes", s_LongestName));
	PacketWriter packet;
	packet.Text(name);
	packet.Unsigned(number);
	packet.Bool(values != 0);
	if (values != 0)
		WriteAt(L, values, packet, "values", 0);
	if (packet.Written().size() > GameNetwork::MostBytes)
		FailScript(std::format("the message is too large: it has {} bytes, and {} are allowed", packet.Written().size(),
			GameNetwork::MostBytes));
	return packet.Take();
}

Result<ScriptMessage> ReadScriptMessage(std::span<const std::byte> bytes)
{
	PacketReader packet(bytes);
	ScriptMessage message{.Name = packet.Text(s_LongestName)};
	const uint64_t number = packet.Unsigned();
	if (message.Name.empty())
		packet.Fail("it has no name");
	if (number > UINT32_MAX)
		packet.Fail("it has a number that nobody can have reached");
	if (packet.Bool())
		ReadAt(packet, nullptr, 0);
	if (const Result<void> good = packet.Finish(); !good)
		return good.GetError();
	message.Number = static_cast<uint32_t>(number);
	message.Values.assign(bytes.begin(), bytes.end());
	return message;
}

void PushMessageValues(lua_State* L, const ScriptMessage& message)
{
	PacketReader packet(message.Values);
	packet.Text(s_LongestName);
	packet.Unsigned();
	if (packet.Bool())
		ReadAt(packet, L, 0);
	else
		lua_newtable(L);
	assert(packet.IsGood());
}

} // namespace Engine
