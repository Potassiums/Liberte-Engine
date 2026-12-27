#include "Editor/FigureFixture.h"
#include "Editor/View/ColliderLines.h"
#include "Editor/View/RagdollFigure.h"
#include "Editor/View/SceneShapes.h"
#include "Engine/Physics/RagdollShape.h"

#include <doctest/doctest.h>

using namespace Engine;
using namespace Engine::Editor;

TEST_SUITE_BEGIN("RagdollCommands");

namespace
{

struct RagdollFixture : FigureFixture
{
	RagdollFixture()
	{
		Figure =
			Run("Model.Place", With(R"({"Model": $1, "Position": [1, 0, 0]})", {Model})).Find("Entity")->AsString();
		Run("Component.Add", With(R"({"Entities": [$1], "Component": "Ragdoll"})", {Figure}));
	}
	Json Set(const std::string& joint, const std::string& values, bool onBothSides = false)
	{
		return Run("Ragdoll.SetPart", Arguments(joint, values, onBothSides));
	}
	std::string FailureOfSet(const std::string& joint, const std::string& values, bool onBothSides = false)
	{
		return FailureOf("Ragdoll.SetPart", Arguments(joint, values, onBothSides));
	}
	std::string Arguments(const std::string& joint, const std::string& values, bool onBothSides) const
	{
		return With(R"({"Entity": $1, "Joint": $2, "Values": )", {Figure, joint}) + values +
			   (onBothSides ? R"(, "BothSides": true})" : "}");
	}
	const Ragdoll& Own() const { return *Editor->Scene().TryGet<Ragdoll>(Find(Figure)); }
	// What the scene keeps of it: "Head {"Radius":0.2}".
	std::string Kept() const
	{
		std::string out;
		for (const RagdollChange& change : Own().Parts)
			out += (out.empty() ? "" : "; ") + change.Joint + " " + WriteJson(change.Values, JsonStyle::Compact);
		return out;
	}
	RagdollFigure Now() const
	{
		return FindRagdollFigure(Editor->Scene(), Editor->Assets(), Editor->Animations(), Find(Figure)).Take();
	}
	RagdollPart Part(const RagdollFigure& figure, const char* joint) const
	{
		return figure.Shape->Parts.at(size_t(figure.Shape->Find(joint)));
	}
	std::string Figure;
};

} // namespace

TEST_CASE_FIXTURE(FigureFixture, "What a character is made of when it falls can be read, and is drawn")
{
	const std::string figure =
		Run("Model.Place", With(R"({"Model": $1, "Position": [1, 0, 0]})", {Model})).Find("Entity")->AsString();
	const auto read = [&] { return Run("Ragdoll.Read", With(R"({"Entity": $1})", {figure})); };
	CHECK_FALSE(read().Find("HasRagdoll")->AsBool()); // It tells also what one would be.
	Run("Component.Add", With(R"({"Entities": [$1], "Component": "Ragdoll", "Fields": {"Mass": 50}})", {figure}));
	const std::string before = Text();
	const uint64_t state = Editor->GetHistory().State();
	Json ragdoll = read();
	CHECK_EQ(Text(), before);
	CHECK_EQ(Editor->GetHistory().State(), state);
	const Json::Array& parts = ragdoll.Find("Parts")->AsArray();
	REQUIRE_EQ(parts.size(), 17);
	double mass = 0;
	for (const Json& part : parts)
		mass += part.Find("Mass")->AsReal();
	CHECK_EQ(mass, doctest::Approx(50));
	CHECK_EQ(parts[0].Find("Joint")->AsString(), "Hips");
	CHECK(parts[0].Find("Parent")->IsNull());
	CHECK_EQ(parts[0].Find("Swing"), nullptr);
	const auto shin =
		std::ranges::find_if(parts, [](const Json& part) { return part.Find("Joint")->AsString() == "LeftShin"; });
	REQUIRE(shin != parts.end());
	CHECK_EQ(shin->Find("Place")->AsString(), "Shin");
	CHECK_EQ(shin->Find("Parent")->AsString(), "LeftThigh");
	CHECK_EQ(shin->Find("Shape")->AsString(), "Capsule");
	CHECK_GT(shin->Find("Twist")->AsReal(), 60);
	CHECK_EQ(shin->Find("Found"), nullptr);
	CHECK_EQ(shin->Find("JointAt")->AsArray()[1].AsReal(), doctest::Approx(0.48).epsilon(0.1));
	CHECK(ragdoll.Find("StandsStill")->IsNull());
	Run("Component.Add", With(R"({"Entities": [$1], "Component": "Collider"})", {figure}));
	CHECK_EQ(read().Find("StandsStill")->Find("Entity")->AsString(), figure);
	Run("Component.Remove", With(R"({"Entities": [$1], "Component": "Collider"})", {figure}));

	const std::vector<RenderLine> lines = LinesOfColliders(Editor->Scene(), Editor->Shapes(), Editor->Animations());
	const auto count = [&](const vec4& color) { return std::ranges::count(lines, color, &RenderLine::Color); };
	CHECK_GT(count(SolidColor), 17 * 12);
	CHECK_GT(count(JointColor), 16 * 8);
	for (const RenderLine& line : lines) // Around it, and not somewhere else.
		CHECK_LT(glm::length(line.From - vec3(1, 0.9f, 0)), 1.3f);

	const std::string floor =
		Run("Entity.Create", R"({"Name": "Floor", "Components": {"Transform": {"Position": [0, -1, 0]},
			"Collider": {"Size": [20, 2, 20]}}})")
			.Find("Entity")
			->AsString();
	Run("Component.Set", With(R"({"Entities": [$1], "Component": "Ragdoll", "Values": {"IsOn": true}})", {figure}));
	Run("Play.Start", R"({"Paused": true})");
	Run("Play.Step", R"({"Frames": 100})");
	CHECK_EQ(Run("Physics.Read").Find("Things")->AsInteger(), 1 + 17);
	const Json now = Run("Physics.Read", With(R"({"Entity": $1})", {figure}));
	CHECK(now.Find("Ragdoll")->Find("IsOn")->AsBool());
	REQUIRE_FALSE(now.Find("Touches")->AsArray().empty());
	CHECK_FALSE(now.Find("Touches")->AsArray()[0].Find("Joint")->AsString().empty());
	ragdoll = read();
	CHECK_LT(ragdoll.Find("Parts")->AsArray()[0].Find("JointAt")->AsArray()[1].AsReal(), 0.4); // It lies there.
	Run("Play.Stop");

	Run("Component.Set",
		With(R"({"Entities": [$1], "Component": "Transform", "Values": {"Scale": [1, 2, 1]}})", {figure}));
	CHECK_NE(FailureOf("Ragdoll.Read", With(R"({"Entity": $1})", {figure})).find("not the same along all axes"),
		std::string::npos);
	CHECK_NE(
		FailureOf("Ragdoll.Read", With(R"({"Entity": $1})", {floor})).find("there is no Animator"), std::string::npos);
}

TEST_CASE_FIXTURE(RagdollFixture, "Only what is other than it was found is kept of a part, and can be undone")
{
	const std::string before = Text();
	const Json told = Set("Head", R"({"Radius": 0.15, "Position.y": 0.2})");
	REQUIRE_EQ(told.Find("Parts")->AsArray().size(), 1);
	const Json& head = told.Find("Parts")->AsArray()[0];
	CHECK_EQ(head.Find("Radius")->AsReal(), doctest::Approx(0.15));
	CHECK_LT(head.Find("Found")->Find("Radius")->AsReal(), 0.14);
	CHECK_EQ(Own().Parts.size(), 1);
	CHECK(Own().Parts[0].Values.Find("Radius"));
	CHECK(Own().Parts[0].Values.Find("Position"));
	CHECK_EQ(Own().Parts[0].Values.Find("Swing"), nullptr);
	const double found = head.Find("Found")->Find("Radius")->AsReal();

	Run("Edit.Undo");
	CHECK_EQ(Text(), before);
	Run("Edit.Redo");
	Run("Ragdoll.ResetPart", With(R"({"Entity": $1, "Joint": "Head", "Values": ["Position"]})", {Figure}));
	CHECK_EQ(Own().Parts[0].Values.Find("Position"), nullptr);
	CHECK(Own().Parts[0].Values.Find("Radius"));

	Set("Head", With(R"({"Radius": )", {}) + WriteJson(Json(found)) + "}"); // By hand to what it was.
	CHECK_EQ(Kept(), "");
	CHECK_EQ(Text(), before);
	const uint64_t state = Editor->GetHistory().State();
	Set("Head", With(R"({"Radius": )", {}) + WriteJson(Json(found)) + "}");
	CHECK_EQ(Editor->GetHistory().State(), state); // Nothing to be undone.

	Set("Head", R"({"Radius": 0.15})");
	Set("LeftShin", R"({"Twist": 40})");
	Set("LeftHand", R"({"IsPart": false})");
	Json read = Run("Ragdoll.Read", With(R"({"Entity": $1})", {Figure}));
	CHECK_EQ(read.Find("Parts")->AsArray().size(), 16);
	CHECK_EQ(WriteJson(*read.Find("LeftOut"), JsonStyle::Compact), R"(["LeftHand"])");
	Run("Ragdoll.ResetPart", With(R"({"Entity": $1})", {Figure}));
	CHECK_EQ(Text(), before);
}

TEST_CASE_FIXTURE(RagdollFixture, "What gets too thick for its height gets higher, and what does not count waits")
{
	Set("LeftForearm", R"({"Radius": 0.3})");
	CHECK_EQ(Part(Now(), "LeftForearm").Solid.Height, doctest::Approx(0.6));
	CHECK_EQ(Own().Parts[0].Values.Find("Height"), nullptr); // Which is over when it gets thinner again.
	Set("LeftForearm", R"({"Radius": 0.05})");
	Set("LeftForearm", R"({"Shape": "Box", "Size.x": 0.2})");
	CHECK(Own().Parts[0].Values.Find("Radius")); // For when it is a capsule again.
	CHECK_EQ(Part(Now(), "LeftForearm").Solid.Size.x, doctest::Approx(0.2));
	Set("LeftForearm", R"({"Shape": "Capsule"})");
	CHECK_EQ(Part(Now(), "LeftForearm").Solid.Radius, doctest::Approx(0.05));
}

TEST_CASE_FIXTURE(RagdollFixture, "A part gets the same on the other side of the body, mirrored")
{
	const auto mirrored = [](const vec3& point) { return vec3(2 - point.x, point.y, point.z); }; // It stands at X = 1.
	const RagdollFigure before = Now();
	const auto turn = glm::normalize(Part(before, "LeftThigh").At.Rotation * glm::angleAxis(0.4f, vec3(0.6f, 0, 0.8f)));
	Set("LeftThigh",
		WriteJson(Json::MakeObject({{"Shape", "Box"}, {"Size", ToJson(vec3(0.1f, 0.3f, 0.2f))},
			{"Position", ToJson(Part(before, "LeftThigh").At.Position + vec3(0.02f, 0.03f, 0.04f))},
			{"Rotation", ToJson(turn)}, {"Swing", 33}})),
		true);
	REQUIRE_EQ(Own().Parts.size(), 2);
	const RagdollFigure now = Now();
	const auto left = size_t(now.Shape->Find("LeftThigh")), right = size_t(now.Shape->Find("RightThigh"));
	CHECK_EQ(glm::degrees(now.Shape->Parts[right].Swing), doctest::Approx(33));
	const auto cornersOf = [&](size_t part)
	{
		std::vector<vec3> out;
		const Placement place = now.PlaceOf(part);
		for (int i = 0; i < 8; i++)
			out.push_back(place.Position + place.Rotation * (now.Shape->Parts[part].Solid.Size / 2.0f *
																vec3(i & 1 ? 1 : -1, i & 2 ? 1 : -1, i & 4 ? 1 : -1)));
		return out;
	};
	const std::vector<vec3> other = cornersOf(right);
	for (const vec3& corner : cornersOf(left)) // Whatever its axes are called, it lies where the mirror has it.
	{
		float nearest = 1e9f;
		for (const vec3& each : other)
			nearest = std::min(nearest, glm::distance(each, mirrored(corner)));
		CHECK_LT(nearest, 0.012f);
	}

	Run("Ragdoll.ResetPart", With(R"({"Entity": $1, "Joint": "RightThigh", "BothSides": true})", {Figure}));
	CHECK_EQ(Kept(), "");

	// How it bends is mirrored as well: what was found for both sides already is.
	for (const char* part : {"UpperArm", "Forearm", "Thigh", "Shin", "Foot"})
	{
		CAPTURE(part);
		const std::string own = std::string("Left") + part, across = std::string("Right") + part;
		const quat towards = ValuesOf(Part(Now(), own.c_str())).Towards * glm::angleAxis(0.3f, vec3(0, 0, 1));
		const RagdollPart was = Part(Now(), across.c_str());
		Set(own, WriteJson(Json::MakeObject({{"Towards", ToJson(towards)}})), true);
		CHECK_GT(glm::distance(Part(Now(), across.c_str()).OfParent.Axis, was.OfParent.Axis) +
					 glm::distance(Part(Now(), across.c_str()).OfParent.Side, was.OfParent.Side),
			0.05f);
		Set(own, WriteJson(Json::MakeObject({{"Towards", ToJson(ValuesOf(Part(before, own.c_str())).Towards)}})), true);
		const RagdollPart again = Part(Now(), across.c_str());
		CHECK_LT(glm::distance(again.OfParent.Axis, was.OfParent.Axis), 0.1f);
		Run("Ragdoll.ResetPart", With(R"({"Entity": $1})", {Figure}));
	}

	Set("Head", R"({"Radius": 0.15})", true); // In the middle: there is only one.
	CHECK_EQ(Own().Parts.size(), 1);
}

TEST_CASE_FIXTURE(RagdollFixture, "What cannot be done with a part says why")
{
	const auto has = [](const std::string& text, std::string_view words)
	{
		CAPTURE(text);
		CHECK_NE(text.find(words), std::string::npos);
	};
	has(FailureOfSet("LeftThig", R"({"Radius": 0.1})"), "Did you mean 'LeftThigh'?");
	has(FailureOfSet("Head", R"({"Radios": 0.1})"), "Did you mean 'Radius'?");
	has(FailureOfSet("Head", R"({"Radius": -1})"), "Radius");
	has(FailureOfSet("Head", "{}"), "Values has to be an object");
	has(FailureOfSet("Hips", R"({"Swing": 10})"), "it is the first part");
	has(FailureOfSet("Hips", R"({"IsPart": false})"), "has to be a part");
	has(FailureOfSet("LeftIndex1", R"({"Radius": 0.01})"), "it moves with \"LeftHand\"");
	has(FailureOf("Ragdoll.ResetPart", With(R"({"Entity": $1, "Joint": "Tail"})", {Figure})), "no joint \"Tail\"");
	has(FailureOf("Ragdoll.ResetPart", With(R"({"Entity": $1, "Values": ["Radios"]})", {Figure})),
		"Did you mean 'Radius'?");
	has(FailureOf(
			"Component.Set", With(R"({"Entities": [$1], "Component": "Ragdoll", "Values": {"Parts": [{"Joint": "Head",
				"Values": {"Radios": 1}}]}})",
								 {Figure})),
		"Radios");
	Set("LeftIndex1", R"({"IsPart": true, "Radius": 0.02})"); // In one go.
	CHECK_EQ(Now().Shape->Parts.size(), 18);
	Run("Edit.Undo");

	// Of another skeleton: it does nothing, is told and can be taken away.
	Run("Component.Set", With(R"({"Entities": [$1], "Component": "Ragdoll", "Values": {"Parts": [{"Joint": "Tail",
			"Values": {"Radius": 1}}]}})",
							 {Figure}));
	CHECK_EQ(
		WriteJson(*Run("Ragdoll.Read", With(R"({"Entity": $1})", {Figure})).Find("UnknownJoints"), JsonStyle::Compact),
		R"(["Tail"])");
	Run("Ragdoll.ResetPart", With(R"({"Entity": $1, "Joint": "Tail"})", {Figure}));
	CHECK_EQ(Kept(), "");
	Run("Component.Remove", With(R"({"Entities": [$1], "Component": "Ragdoll"})", {Figure}));
	has(FailureOfSet("Head", R"({"Radius": 0.1})"), "has no Ragdoll");
}

TEST_CASE_FIXTURE(RagdollFixture, "A ray meets the part that is in front")
{
	const RagdollFigure figure = Now();
	for (size_t i = 0; i < figure.Shape->Parts.size(); i++)
	{
		CAPTURE(figure.NameOf(i));
		const vec3 middle = figure.PlaceOf(i).Position;
		const auto hit = PartAt(figure, {middle + vec3(0, 0, 5), {0, 0, -2}});
		REQUIRE(hit);
		CHECK_LT(hit->Distance, 2.5f);
		const bool isLimb = figure.NameOf(i).find("arm") != std::string::npos || figure.NameOf(i) == "Head";
		if (isLimb)
			CHECK_EQ(hit->Part, i);
		// From where it lies inside, one meets what is around it only from behind.
		CHECK_NE(PartAt(figure, {middle, {0, 0, -2}}).value_or(PartHit{999}).Part, i);
	}
	CHECK_FALSE(PartAt(figure, {{1, 3, 5}, {0, 0, -1}}));
	CHECK_FALSE(PartAt(figure, {{1, 1, 5}, {0, 0, 1}}));

	// Its surface is where it is measured: a capsule at its end, at its side and past it.
	const auto head = size_t(figure.Shape->Find("Head"));
	const Placement place = figure.PlaceOf(head);
	const Collider& solid = figure.Shape->Parts[head].Solid;
	REQUIRE_EQ(solid.Shape, ColliderShape::Capsule);
	const vec3 up = place.Rotation * vec3(0, 1, 0), side = place.Rotation * vec3(1, 0, 0);
	const auto above = PartAt(figure, {place.Position + up * 2.0f, -up});
	REQUIRE(above);
	CHECK_EQ(above->Distance, doctest::Approx(2 - solid.Height / 2).epsilon(0.001));
	const auto beside = PartAt(figure, {place.Position + side * 2.0f, -side});
	REQUIRE(beside);
	CHECK_EQ(beside->Distance, doctest::Approx(2 - solid.Radius).epsilon(0.001));
	CHECK_FALSE(PartAt(figure, {place.Position + side * (solid.Radius * 1.01f) + up * 2.0f, up}));
}

TEST_SUITE_END();
