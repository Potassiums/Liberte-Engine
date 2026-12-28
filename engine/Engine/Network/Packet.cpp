#include "Engine/Network/Packet.h"

#include "Engine/Core/Text.h"
#include "Engine/Reflect/Value.h"

#include <algorithm>
#include <bit>
#include <cassert>
#include <cmath>
#include <cstring>
#include <exception>
#include <format>

namespace Engine
{

namespace
{

int BitsFor(int64_t low, int64_t high)
{
	return std::bit_width(static_cast<uint64_t>(high) - static_cast<uint64_t>(low));
}

int64_t LoadWhole(const Type& type, const void* value)
{
	// Little-endian, as every system this runs on is: the low bytes come first.
	uint64_t bits = 0;
	std::memcpy(&bits, value, type.Size);
	const int unused = 64 - static_cast<int>(type.Size) * 8;
	return type.IsSigned ? static_cast<int64_t>(bits << unused) >> unused : static_cast<int64_t>(bits);
}

template <class T>
bool IsInside(T number, const Field* field)
{
	return std::isfinite(number) && (!field || field->Allows(number));
}

} // namespace

// --- writing ---------------------------------------------------------------------------------------------------------

void PacketWriter::Bits(uint64_t value, int count)
{
	assert(count >= 0 && count <= 64);
	while (count > 0)
	{
		if (m_Free == 0)
		{
			m_Bytes.push_back({});
			m_Free = 8;
		}
		const int now = std::min(count, m_Free);
		const uint64_t part = value & ((uint64_t{1} << now) - 1);
		m_Bytes.back() |= static_cast<std::byte>(part << (8 - m_Free));
		value >>= now;
		m_Free -= now;
		count -= now;
	}
}

void PacketWriter::Unsigned(uint64_t value)
{
	for (; value > 127; value >>= 7)
		Bits((value & 127) | 128, 8);
	Bits(value, 8);
}

void PacketWriter::Signed(int64_t value)
{
	Unsigned((static_cast<uint64_t>(value) << 1) ^ static_cast<uint64_t>(value >> 63));
}

void PacketWriter::Ranged(int64_t value, int64_t low, int64_t high)
{
	assert(low <= value && value <= high);
	Bits(static_cast<uint64_t>(value) - static_cast<uint64_t>(low), BitsFor(low, high));
}

void PacketWriter::Float(float value)
{
	Bits(std::bit_cast<uint32_t>(value), 32);
}

void PacketWriter::Double(double value)
{
	Bits(std::bit_cast<uint64_t>(value), 64);
}

void PacketWriter::Text(std::string_view text)
{
	Bytes(std::as_bytes(std::span(text)));
}

void PacketWriter::Bytes(std::span<const std::byte> bytes)
{
	Unsigned(bytes.size());
	for (const std::byte byte : bytes)
		Bits(std::to_integer<uint64_t>(byte), 8);
}

void PacketWriter::Rest(std::span<const std::byte> bytes)
{
	m_Bytes.insert(m_Bytes.end(), bytes.begin(), bytes.end());
	m_Free = 0;
}

void PacketWriter::Value(const Type& type, const void* value)
{
	switch (type.Kind)
	{
	case TypeKind::Bool:
		return Bool(*static_cast<const bool*>(value));
	case TypeKind::Integer:
	{
		const int64_t number = LoadWhole(type, value);
		return type.IsSigned ? Signed(number) : Unsigned(static_cast<uint64_t>(number));
	}
	case TypeKind::Real:
		return type.Size == sizeof(float) ? Float(*static_cast<const float*>(value))
										  : Double(*static_cast<const double*>(value));
	case TypeKind::String:
		return Text(*static_cast<const std::string*>(value));
	case TypeKind::Vector:
		for (int i = 0; i < type.Count; i++)
			Float(static_cast<const float*>(value)[i]);
		return;
	case TypeKind::Rotation:
	{
		const quat& q = *static_cast<const quat*>(value);
		for (const float number : {q.x, q.y, q.z, q.w})
			Float(number);
		return;
	}
	case TypeKind::Entity:
		return Bits(static_cast<const EntityId*>(value)->Value, 64);
	case TypeKind::Asset:
		return Bits(static_cast<const AssetId*>(value)->Value, 64);
	case TypeKind::Any:
		return Text(WriteJson(*static_cast<const Json*>(value), JsonStyle::Compact));
	case TypeKind::Enum:
	{
		const auto found = std::ranges::find(type.Values, LoadWhole(type, value), &EnumValue::Value);
		assert(found != type.Values.end());
		return Ranged(found - type.Values.begin(), 0, static_cast<int64_t>(type.Values.size()) - 1);
	}
	case TypeKind::List:
	{
		const size_t count = type.ListCount(value);
		Unsigned(count);
		for (size_t i = 0; i < count; i++)
			Value(*type.Element, type.ListAt(const_cast<void*>(value), i));
		return;
	}
	case TypeKind::Struct:
		for (const Field& field : type.Fields)
			Value(*field.ValueType, static_cast<const std::byte*>(value) + field.Offset);
		return;
	case TypeKind::Shared:
		return Value(*type.Element, type.LookInto(value));
	}
}

std::vector<std::byte> PacketWriter::Take()
{
	m_Free = 0;
	return std::exchange(m_Bytes, {});
}

// --- reading ---------------------------------------------------------------------------------------------------------

void PacketReader::Fail(std::string problem)
{
	assert(!problem.empty());
	if (IsGood())
		m_Problem = std::move(problem);
}

uint64_t PacketReader::Bits(int count)
{
	assert(count >= 0 && count <= 64);
	if (static_cast<size_t>(count) > BitsLeft())
		Fail("it ends too early");
	if (!IsGood())
		return 0;
	uint64_t value = 0;
	for (int done = 0; done < count;)
	{
		const int used = static_cast<int>(m_At % 8);
		const int now = std::min(count - done, 8 - used);
		const uint64_t part = (std::to_integer<uint64_t>(m_Bytes[m_At / 8]) >> used) & ((uint64_t{1} << now) - 1);
		value |= part << done;
		done += now;
		m_At += static_cast<size_t>(now);
	}
	return value;
}

uint64_t PacketReader::Unsigned()
{
	uint64_t value = 0;
	for (int shift = 0; IsGood(); shift += 7)
	{
		const uint64_t group = Bits(8);
		// The tenth has room for one bit, and is the last.
		if (shift == 63 && group > 1)
		{
			Fail("a whole number is too large");
			break;
		}
		value |= (group & 127) << shift;
		if (group < 128)
			break;
	}
	return IsGood() ? value : 0;
}

int64_t PacketReader::Signed()
{
	const uint64_t value = Unsigned();
	return static_cast<int64_t>((value >> 1) ^ (~(value & 1) + 1));
}

int64_t PacketReader::Ranged(int64_t low, int64_t high)
{
	assert(low <= high);
	const uint64_t value = Bits(BitsFor(low, high));
	if (value > static_cast<uint64_t>(high) - static_cast<uint64_t>(low))
		Fail(std::format("a number is not from {} to {}", low, high));
	return IsGood() ? static_cast<int64_t>(static_cast<uint64_t>(low) + value) : low;
}

float PacketReader::Float()
{
	const float value = std::bit_cast<float>(static_cast<uint32_t>(Bits(32)));
	if (std::isfinite(value))
		return value;
	Fail("a number is not finite");
	return 0;
}

double PacketReader::Double()
{
	const double value = std::bit_cast<double>(Bits(64));
	if (std::isfinite(value))
		return value;
	Fail("a number is not finite");
	return 0;
}

std::string PacketReader::Text(size_t mostBytes)
{
	const std::vector<std::byte> bytes = Bytes(mostBytes);
	std::string text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
	if (!FindInvalidUtf8(text))
		return text;
	Fail("a text is not UTF-8");
	return {};
}

std::vector<std::byte> PacketReader::Bytes(size_t most)
{
	const uint64_t count = Unsigned();
	if (count > most)
		Fail(std::format("{} bytes where at most {} are allowed", count, most));
	if (count > BitsLeft() / 8)
		Fail("it ends too early");
	if (!IsGood())
		return {};
	std::vector<std::byte> bytes(static_cast<size_t>(count));
	for (std::byte& byte : bytes)
		byte = static_cast<std::byte>(Bits(8));
	return bytes;
}

std::span<const std::byte> PacketReader::Rest()
{
	if (!IsGood())
		return {};
	const std::span<const std::byte> rest = m_Bytes.subspan((m_At + 7) / 8);
	m_At = m_Bytes.size() * 8;
	return rest;
}

void PacketReader::Value(const Type& type, void* value, const Field* field)
{
	const auto wrong = [&]
	{
		Fail(std::format(
			"{} has to be {}", field ? field->Name : "a value of " + type.Name, DescribeValid(type, field)));
	};
	switch (type.Kind)
	{
	case TypeKind::Bool:
		*static_cast<bool*>(value) = Bool();
		return;
	case TypeKind::Integer:
	{
		const uint64_t bits = type.IsSigned ? static_cast<uint64_t>(Signed()) : Unsigned();
		const auto [low, high] = IntegerRange(type);
		// What IntegerRange leaves out of the largest type is right here: nothing has to go through JSON.
		const bool fits = type.IsSigned ? static_cast<int64_t>(bits) >= low && static_cast<int64_t>(bits) <= high
										: type.Size == 8 || bits <= static_cast<uint64_t>(high);
		const double number =
			type.IsSigned ? static_cast<double>(static_cast<int64_t>(bits)) : static_cast<double>(bits);
		if (!fits || !IsInside(number, field))
			wrong();
		if (IsGood())
			std::memcpy(value, &bits, type.Size); // Little-endian, as above.
		return;
	}
	case TypeKind::Real:
	{
		const bool isFloat = type.Size == sizeof(float);
		const double number = isFloat ? Float() : Double();
		if (!(isFloat ? IsInside(static_cast<float>(number), field) : IsInside(number, field)))
			wrong();
		if (!IsGood())
			return;
		if (isFloat)
			*static_cast<float*>(value) = static_cast<float>(number);
		else
			*static_cast<double*>(value) = number;
		return;
	}
	case TypeKind::String:
		*static_cast<std::string*>(value) = Text();
		return;
	case TypeKind::Vector:
		for (int i = 0; i < type.Count && IsGood(); i++)
		{
			const float number = Float();
			if (!IsInside(number, field))
				wrong();
			if (IsGood())
				static_cast<float*>(value)[i] = number;
		}
		return;
	case TypeKind::Rotation:
	{
		vec4 q;
		for (int i = 0; i < 4; i++)
			q[i] = Float();
		// As far off as the arithmetic of a game may bring it. It stays as it is, so that both sides have the same
		// bits.
		if (IsGood() && !(std::abs(glm::length(q) - 1.0f) < 0.01f))
			wrong();
		if (IsGood())
			*static_cast<quat*>(value) = quat(q.w, q.x, q.y, q.z);
		return;
	}
	case TypeKind::Entity:
		static_cast<EntityId*>(value)->Value = Bits(64);
		return;
	case TypeKind::Asset:
		static_cast<AssetId*>(value)->Value = Bits(64);
		return;
	case TypeKind::Any:
	{
		const std::string text = Text();
		if (!IsGood())
			return;
		if (Result<Json> json = ReadJson(text))
			*static_cast<Json*>(value) = json.Take();
		else
			wrong();
		return;
	}
	case TypeKind::Enum:
	{
		const int64_t index = Ranged(0, static_cast<int64_t>(type.Values.size()) - 1);
		if (IsGood())
			std::memcpy(value, &type.Values[static_cast<size_t>(index)].Value, type.Size);
		return;
	}
	case TypeKind::List:
	{
		const uint64_t count = Unsigned();
		// An element needs a bit at least. It grows one by one, so that a large number alone makes nothing large.
		if (count > BitsLeft())
			Fail("it ends too early");
		type.ListResize(value, 0);
		for (size_t i = 0; i < count && IsGood(); i++)
		{
			type.ListResize(value, i + 1);
			Value(*type.Element, type.ListAt(value, i), field);
		}
		return;
	}
	case TypeKind::Struct:
		return Struct(type, value);
	case TypeKind::Shared:
	{
		AnyValue element(*type.Element);
		Value(*type.Element, element.Data(), field);
		if (IsGood())
			type.PutInto(value, element.Data());
		return;
	}
	}
}

void PacketReader::Struct(const Type& type, void* value)
{
	for (const Field& field : type.Fields)
		Value(*field.ValueType, static_cast<std::byte*>(value) + field.Offset, &field);
	if (!IsGood() || !type.Check)
		return;
	try // It may be a plugin's.
	{
		if (const Result<void> good = type.Check(value); !good)
			Fail(std::format("a value of {} is not valid: {}", type.Name, good.GetError().Message));
	}
	catch (const std::exception& exception)
	{
		Fail(std::format("the check of {} failed because of an error in its code: {}", type.Name, exception.what()));
	}
	catch (...)
	{
		Fail(std::format("the check of {} failed because of an error in its code", type.Name));
	}
}

Result<void> PacketReader::Finish()
{
	// What is left of the last byte was never written, so it is 0.
	if (IsGood() && (BitsLeft() >= 8 || Bits(static_cast<int>(BitsLeft())) != 0))
		Fail("it contains more data than expected");
	if (!IsGood())
		return Error{"the packet is not valid: " + m_Problem};
	return {};
}

} // namespace Engine
