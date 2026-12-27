#pragma once
// What goes over the network, as bits: numbers in as few as they need, texts, and values of described types.
//
// Nothing says what a value is or what it is called, so both sides have to read what was written in the same order and
// with the same types. That they have the same types is what the versions in a NetworkSession are for.
#include "Engine/Core/Result.h"
#include "Engine/Reflect/Type.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Engine
{

class PacketWriter
{
public:
	void Bits(uint64_t value, int count); // The lowest `count` of them, up to 64.
	void Bool(bool value) { Bits(value ? 1 : 0, 1); }
	void Unsigned(uint64_t value);                         // 8 bits up to 127, 16 up to 16383, and so on.
	void Signed(int64_t value);                            // The same, small ones on either side of 0.
	void Ranged(int64_t value, int64_t low, int64_t high); // As many bits as the range needs.
	void Float(float value);
	void Double(double value);
	void Text(std::string_view text);
	void Bytes(std::span<const std::byte> bytes);
	// All up to the end of the packet, so nothing can be written after it.
	void Rest(std::span<const std::byte> bytes);

	// Of a described type. Ids of entities and assets are written as they are: they mean the same on the other side if
	// both loaded the same scene, and nothing for what was made while playing.
	void Value(const Type& type, const void* value);
	template <class T>
	void Value(const T& value)
	{
		Value(TypeOf<T>(), &value);
	}

	std::span<const std::byte> Written() const { return m_Bytes; }
	std::vector<std::byte> Take();

private:
	std::vector<std::byte> m_Bytes;
	int m_Free = 0; // Bits of the last byte that are not used yet.
};

// Whatever it reads may have been written by somebody who wants to do harm. It never reads past the end, never makes
// more than there are bytes for, and takes no value that its type does not allow.
//
// After the first mistake it gives only 0, nothing and defaults. So read all, then ask Finish() before using any of it.
class PacketReader
{
public:
	explicit PacketReader(std::span<const std::byte> bytes)
		: m_Bytes(bytes)
	{
	}

	uint64_t Bits(int count);
	bool Bool() { return Bits(1) != 0; }
	uint64_t Unsigned();
	int64_t Signed();
	int64_t Ranged(int64_t low, int64_t high);
	float Float(); // Infinity and what is not a number are mistakes.
	double Double();
	std::string Text(size_t mostBytes = SIZE_MAX);
	std::vector<std::byte> Bytes(size_t most = SIZE_MAX);
	std::span<const std::byte> Rest(); // Is part of what the reader was given.

	// Keeps to the limits of the fields and runs the checks of the structs. Does not look for keys that repeat.
	void Value(const Type& type, void* value, const Field* field = nullptr);
	template <class T>
	T Value()
	{
		T value{};
		Value(TypeOf<T>(), &value);
		return value;
	}

	bool IsGood() const { return m_Problem.empty(); }
	void Fail(std::string problem); // For what the caller finds wrong. The first one counts.
	// Whether all was right and nothing is left over.
	Result<void> Finish();

private:
	size_t BitsLeft() const { return m_Bytes.size() * 8 - m_At; }
	void Struct(const Type& type, void* value);

	std::span<const std::byte> m_Bytes;
	size_t m_At = 0; // In bits.
	std::string m_Problem;
};

} // namespace Engine
