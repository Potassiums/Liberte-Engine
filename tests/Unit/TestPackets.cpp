#include "Engine/Network/Packet.h"
#include "Engine/Reflect/Value.h"

#include <doctest/doctest.h>

#include <cmath>
#include <functional>
#include <limits>
#include <random>

using namespace Engine;

namespace
{

enum class Stance : uint8_t
{
	Standing = 3,
	Crouching = 7,
	Jumping = 200,
};
void Describe(EnumBuilder<Stance>& type)
{
	type.Name("Stance").Value("Standing", Stance::Standing).Value("Crouching", Stance::Crouching);
	type.Value("Jumping", Stance::Jumping);
}

struct Blow
{
	float Strength = 1;
	int8_t Side = 0;
};
void Describe(StructBuilder<Blow>& type)
{
	type.Name("Blow").Field("Strength", &Blow::Strength, {.Min = 0, .Max = 100}).Field("Side", &Blow::Side);
}

struct Narrow // Limits that floats cannot have: 0.01f is less than 0.01, and 0.1f more than 0.1.
{
	float Least = 0.01f;
	vec2 Most{0.1f};
};
void Describe(StructBuilder<Narrow>& type)
{
	type.Name("Narrow").Field("Least", &Narrow::Least, {.Min = 0.01});
	type.Field("Most", &Narrow::Most, {.Max = 0.1});
}

struct Everything
{
	bool IsReady = false;
	uint8_t Small = 0;
	int64_t Large = 0;
	uint64_t Whole = 0;
	float Real = 0;
	double Fine = 0;
	std::string Name;
	vec3 Place{0};
	quat Turn{1, 0, 0, 0};
	EntityId Entity;
	AssetId Asset;
	Json Any;
	Stance Pose = Stance::Standing;
	std::vector<Blow> Blows;
	std::vector<std::vector<std::string>> Words;
	Shared<Blow> Last;
};
void Describe(StructBuilder<Everything>& type)
{
	type.Name("Everything").Field("IsReady", &Everything::IsReady).Field("Small", &Everything::Small);
	type.Field("Large", &Everything::Large).Field("Whole", &Everything::Whole).Field("Real", &Everything::Real);
	type.Field("Fine", &Everything::Fine).Field("Name", &Everything::Name).Field("Place", &Everything::Place);
	type.Field("Turn", &Everything::Turn).Field("Entity", &Everything::Entity).Field("Asset", &Everything::Asset);
	type.Field("Any", &Everything::Any).Field("Pose", &Everything::Pose).Field("Blows", &Everything::Blows);
	type.Field("Words", &Everything::Words).Field("Last", &Everything::Last);
}

struct Span
{
	int From = 0;
	int To = 0;
};
void Describe(StructBuilder<Span>& type)
{
	type.Name("Span").Field("From", &Span::From).Field("To", &Span::To);
	type.Check(
		[](const Span& span) -> Result<void>
		{
			if (span.From <= span.To)
				return {};
			return Error{"From has to be at most To"};
		});
}

Everything Sample()
{
	Everything all;
	all.IsReady = true;
	all.Small = 255;
	all.Large = std::numeric_limits<int64_t>::min();
	all.Whole = std::numeric_limits<uint64_t>::max();
	all.Real = 0.1f;
	all.Fine = -1e300;
	all.Name = "Liberté";
	all.Place = {1, -2.5f, 3e10f};
	all.Turn = quat(0.5f, -0.5f, 0.5f, -0.5f);
	all.Entity = {0xFEDCBA9876543210};
	all.Asset = {7};
	all.Any = *ReadJson(R"({"List": [1, 2.5, "three", null]})");
	all.Pose = Stance::Jumping;
	all.Blows = {{.Strength = 100, .Side = -128}, {.Strength = 0, .Side = 127}};
	all.Words = {{}, {"", "a"}, {"long enough for memory of its own, for sure"}};
	all.Last = Shared<Blow>(Blow{.Strength = 12});
	return all;
}

std::string ProblemOf(std::span<const std::byte> bytes, const std::function<void(PacketReader&)>& read)
{
	PacketReader reader(bytes);
	read(reader);
	const Result<void> good = reader.Finish();
	return good ? "" : good.GetError().Message;
}

bool Says(const std::string& text, std::string_view part)
{
	return text.find(part) != std::string::npos;
}

} // namespace

TEST_SUITE_BEGIN("Packets");

TEST_CASE("Numbers and texts come out of a packet as they went in")
{
	PacketWriter writer;
	const uint64_t wholes[] = {0, 1, 127, 128, 16383, 16384, UINT32_MAX, UINT64_MAX};
	const int64_t signedOnes[] = {0, -1, 1, -64, 64, INT32_MIN, INT64_MAX, INT64_MIN};
	writer.Bool(true);
	writer.Bits(0b101, 3);
	for (const uint64_t whole : wholes)
		writer.Unsigned(whole);
	for (const int64_t number : signedOnes)
		writer.Signed(number);
	writer.Ranged(-5, -5, 10);
	writer.Ranged(10, -5, 10);
	writer.Ranged(4, 4, 4);
	writer.Ranged(INT64_MAX, INT64_MIN, INT64_MAX);
	writer.Float(-0.0f);
	writer.Double(0.1);
	writer.Text("");
	writer.Text("Liberté");
	const std::byte rest[] = {std::byte{1}, std::byte{0}, std::byte{255}};
	writer.Bytes(rest);
	writer.Bits(UINT64_MAX, 64);
	writer.Rest(rest);

	PacketReader reader(writer.Written());
	CHECK(reader.Bool());
	CHECK(reader.Bits(3) == 0b101);
	for (const uint64_t whole : wholes)
		CHECK(reader.Unsigned() == whole);
	for (const int64_t number : signedOnes)
		CHECK(reader.Signed() == number);
	CHECK(reader.Ranged(-5, 10) == -5);
	CHECK(reader.Ranged(-5, 10) == 10);
	CHECK(reader.Ranged(4, 4) == 4);
	CHECK(reader.Ranged(INT64_MIN, INT64_MAX) == INT64_MAX);
	CHECK(std::signbit(reader.Float()));
	CHECK(reader.Double() == 0.1);
	CHECK(reader.Text() == "");
	CHECK(reader.Text() == "Liberté");
	CHECK(std::ranges::equal(reader.Bytes(), rest));
	CHECK(reader.Bits(64) == UINT64_MAX);
	CHECK(std::ranges::equal(reader.Rest(), rest));
	CHECK(reader.Finish().IsOk());
}

TEST_CASE("Small things are small in a packet")
{
	PacketWriter writer;
	for (int i = 0; i < 8; i++)
		writer.Bool(i % 2 == 0);
	CHECK(writer.Written().size() == 1);
	writer.Ranged(9, 0, 15);
	writer.Ranged(3, 0, 15);
	CHECK(writer.Written().size() == 2);
	writer.Unsigned(100);
	CHECK(writer.Written().size() == 3);
	CHECK(writer.Take().size() == 3);
	CHECK(writer.Written().empty());
	writer.Value(Stance::Jumping); // One of three.
	writer.Bits(0, 6);
	CHECK(writer.Written().size() == 1);
}

TEST_CASE("Values of every described kind come out of a packet as they went in")
{
	const Everything all = Sample();
	PacketWriter writer;
	writer.Bool(true); // So that nothing lies at the beginning of a byte.
	writer.Value(all);
	PacketReader reader(writer.Written());
	reader.Bool();
	const auto read = reader.Value<Everything>();
	const Result<void> good = reader.Finish();
	REQUIRE_MESSAGE(good.IsOk(), good.GetError().Message);
	CHECK(AreEqual(TypeOf<Everything>(), &all, &read));
	CHECK(read.Whole == all.Whole);
}

TEST_CASE("A packet that was cut off anywhere is wrong")
{
	PacketWriter writer;
	writer.Value(Sample());
	const std::span<const std::byte> bytes = writer.Written();
	for (size_t size = 0; size < bytes.size(); size++)
	{
		CAPTURE(size);
		CHECK(ProblemOf(bytes.first(size), [](PacketReader& reader) { reader.Value<Everything>(); }) != "");
	}
	CHECK(ProblemOf(bytes, [](PacketReader& reader) { reader.Value<Everything>(); }) == "");
}

TEST_CASE("What a type does not allow is refused when it is read")
{
	const auto refused =
		[](const std::function<void(PacketWriter&)>& write, const std::function<void(PacketReader&)>& read)
	{
		PacketWriter writer;
		write(writer);
		return ProblemOf(writer.Written(), read);
	};
	const auto blow = [](PacketReader& reader) { reader.Value<Blow>(); };
	const std::string strong = refused([](PacketWriter& to) { to.Float(100.5f), to.Signed(0); }, blow);
	CHECK_MESSAGE(Says(strong, "Strength has to be a number from 0 to 100"), strong);
	const std::string side = refused([](PacketWriter& to) { to.Float(1), to.Signed(128); }, blow);
	CHECK_MESSAGE(Says(side, "Side has to be a whole number"), side);
	const auto narrow = [](PacketReader& reader) { reader.Value<Narrow>(); };
	CHECK(refused([](PacketWriter& to) { to.Value(Narrow()); }, narrow) == "");
	CHECK(refused([](PacketWriter& to) { to.Value(Narrow{.Least = 0.0099f}); }, narrow) != "");
	const float infinite = std::numeric_limits<float>::infinity();
	CHECK(refused([&](PacketWriter& to) { to.Float(infinite), to.Signed(0); }, blow) != "");
	CHECK(refused([](PacketWriter& to) { to.Float(std::nanf("")); }, [](PacketReader& from) { from.Float(); }) != "");

	CHECK(refused([](PacketWriter& to) { to.Bits(3, 2); }, [](PacketReader& from) { from.Value<Stance>(); }) != "");
	CHECK(refused([](PacketWriter& to) { to.Bits(3, 2); }, [](PacketReader& from) { from.Ranged(0, 2); }) != "");
	CHECK(refused([](PacketWriter& to) { to.Value(Span{2, 1}); }, [](PacketReader& from) { from.Value<Span>(); }) ==
		  "the packet is not valid: a value of Span is not valid: From has to be at most To");
	CHECK(refused([](PacketWriter& to) { to.Value(quat(0, 0, 0, 0)); },
			  [](PacketReader& from) { from.Value<quat>(); }) != "");
	CHECK(refused([](PacketWriter& to) { to.Text("\xFF"); }, [](PacketReader& from) { from.Text(); }) != "");
	CHECK(refused([](PacketWriter& to) { to.Text("abcd"); }, [](PacketReader& from) { from.Text(3); }) != "");
	CHECK(refused([](PacketWriter& to) { to.Text("{"); }, [](PacketReader& from) { from.Value<Json>(); }) != "");
	const auto whole = [](PacketReader& from) { from.Unsigned(); };
	CHECK(refused([](PacketWriter& to) { to.Bits(UINT64_MAX, 64), to.Bits(0x7F'FF, 16); }, whole) != "");
	CHECK(refused([](PacketWriter& to) { to.Unsigned(1), to.Unsigned(1); }, whole) ==
		  "the packet is not valid: it contains more data than expected");
}

TEST_CASE("A large number in a small packet makes nothing large")
{
	PacketWriter writer;
	writer.Unsigned(uint64_t{1} << 40);
	writer.Unsigned(1);
	PacketReader list(writer.Written());
	CHECK(list.Value<std::vector<vec4>>().empty());
	CHECK(!list.IsGood());
	PacketReader bytes(writer.Written());
	CHECK(bytes.Bytes().empty());
	CHECK(!bytes.IsGood());
}

TEST_CASE("Half a million damaged packets are read without harm")
{
	PacketWriter writer;
	writer.Value(Sample());
	const std::vector<std::byte> whole = writer.Take();
	std::mt19937_64 random(1);
	size_t good = 0;
	for (int i = 0; i < 500'000; i++)
	{
		std::vector<std::byte> bytes = whole;
		// A few bits turned round, and in every eighth nothing left of what it was.
		if (i % 8 == 0)
			for (std::byte& byte : bytes)
				byte = static_cast<std::byte>(random());
		for (uint64_t turned = 1 + random() % 4; turned > 0; turned--)
			bytes[random() % bytes.size()] ^= static_cast<std::byte>(1 << random() % 8);
		if (i % 4 == 0)
			bytes.resize(random() % bytes.size());
		PacketReader reader(bytes);
		const auto read = reader.Value<Everything>();
		if (!reader.Finish())
			continue;
		good++;
		// What was taken can be used: it is within its limits and can be written again.
		for (const Blow& blow : read.Blows)
			REQUIRE((blow.Strength >= 0 && blow.Strength <= 100));
		PacketWriter again;
		again.Value(read);
		REQUIRE(!again.Written().empty());
	}
	CHECK(good > 0); // Else the test would only try the beginning.
}

TEST_SUITE_END();
