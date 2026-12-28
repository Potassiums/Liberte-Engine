#include "Engine/Animation/AnimationPlayer.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Log.h"
#include "Engine/Physics/RagdollShape.h"
#include "Engine/Reflect/Value.h"
#include "Engine/Render/PlaceModel.h"
#include "Engine/Terrain/Terrain.h"
#include "PhysicsFixture.h"
#include "TemporaryFolder.h"

#include <doctest/doctest.h>

#include <map>

using namespace Engine;

TEST_SUITE_BEGIN("Ragdolls");

namespace
{

struct Falling : Physical
{
	Falling()
	{
		std::filesystem::copy(PathFromUtf8(TESTS_FOLDER) / "Assets/Mannequin", Folder / "Mannequin",
			std::filesystem::copy_options::recursive);
		for (const Error& problem : Assets.Open(Folder.Path()))
			FAIL_CHECK(problem.Describe());
	}
	// Who walks: a Character with the model below it. Returns the entity with the Animator.
	Entity MakeWalker(const vec3& at, const Ragdoll& ragdoll = {}, const char* clip = "Walk")
	{
		const Entity walker = Content.Create("Walker");
		Content.Add(walker, Transform{at});
		Content.Add(
			walker, Collider{.Shape = ColliderShape::Capsule, .Center = {0, 0.9f, 0}, .Radius = 0.3f, .Height = 1.8f});
		Content.Add(walker, Character{});
		const auto model = Assets.Load<Model>(Assets.FindFile("Mannequin/Mannequin.glb")->Id);
		REQUIRE_MESSAGE(model.IsOk(), model.GetError().Describe());
		const Entity figure = PlaceModel(Content, **model, "Figure");
		Content.SetParent(figure, walker);
		Content.TryGet<Animator>(figure)->Motions = {{.Name = "Idle", .Clips = {{ClipOf(clip)}}}};
		Content.Add(figure, ragdoll);
		return figure;
	}
	AssetId ClipOf(std::string_view name)
	{
		for (const AssetEntry* entry : Assets.All())
			if (entry->Kind == "Animation" && entry->Name == name)
				return entry->Id;
		FAIL("no clip is called " << std::string(name));
		return {};
	}
	void Play(int count = 1) // As a game does it.
	{
		for (int i = 0; i < count; i++)
		{
			Player.Advance(Content, 1.0f / 60, 0);
			Step();
		}
	}
	RagdollShape ShapeOf(Entity figure)
	{
		const auto shape = FindRagdoll(Content, Assets, figure);
		REQUIRE_MESSAGE(shape.IsOk(), shape.GetError().Message);
		return **shape;
	}
	std::vector<vec3> JointsOf(Entity figure)
	{
		std::vector<mat4> places;
		const mat4 whole = WorldMatrix(Content, figure);
		Player.PlaceJoints(*Content.TryGet<Animator>(figure), places, whole);
		std::vector<vec3> out;
		for (const mat4& place : places)
			out.push_back(vec3((whole * place)[3]));
		return out;
	}
	vec3 JointAt(Entity figure, std::string_view name)
	{
		const RagdollShape shape = ShapeOf(figure);
		return JointsOf(figure)[static_cast<size_t>(shape.Bones->Find(name))];
	}
	Ragdoll& Of(Entity figure) { return *Content.TryGet<Ragdoll>(figure); }
	const std::vector<mat4>& HeldOf(Entity figure) { return Content.TryGet<Animator>(figure)->Held; }
	vec3 HipsOf(Entity figure) { return JointAt(figure, "Hips"); }
	// How much farther from its parent a joint is than its bone is long, at most. In m.
	float Torn(const RagdollShape& shape, const std::vector<vec3>& before, const std::vector<vec3>& now)
	{
		float most = 0;
		for (size_t i = 0; i < now.size(); i++)
			if (const int parent = shape.Bones->Joints[i].Parent; parent >= 0)
				most = std::max(most, std::abs(glm::distance(now[i], now[size_t(parent)]) -
											   glm::distance(before[i], before[size_t(parent)])));
		return most;
	}
	// By how many degrees each joint is bent farther than it can be.
	std::vector<float> Overbent(Entity figure, const RagdollShape& shape)
	{
		std::vector<float> all(1, 0.0f);
		const auto turnOf = [&](int part)
		{ return FromMatrix(HeldOf(figure)[size_t(shape.Parts[size_t(part)].Joint)]).Rotation; };
		const auto axesOf = [](const RagdollPart::Frame& frame)
		{ return glm::quat_cast(mat3(frame.Axis, glm::cross(frame.Side, frame.Axis), frame.Side)); };
		for (size_t i = 1; i < shape.Parts.size(); i++)
		{
			const RagdollPart& part = shape.Parts[i];
			quat bent = glm::inverse(turnOf(part.Parent) * axesOf(part.OfParent)) * turnOf(int(i)) * axesOf(part.Own);
			if (bent.w < 0)
				bent = -bent;
			const float twist = 2 * std::atan2(bent.x, bent.w);
			const quat swing = bent * glm::inverse(glm::angleAxis(twist, vec3(1, 0, 0)));
			const float side = 2 * std::asin(std::min(std::abs(swing.y), 1.0f)),
						aside = 2 * std::asin(std::min(std::abs(swing.z), 1.0f));
			all.push_back(
				glm::degrees(std::max({std::abs(twist) - part.Twist, side - part.Swing, aside - part.Aside, 0.0f})));
		}
		return all;
	}
	// The most of what is more than it was, and of which joint that is.
	static std::pair<float, std::string> Worst(
		const RagdollShape& shape, const std::vector<float>& before, const std::vector<float>& now)
	{
		std::pair<float, std::string> worst;
		for (size_t i = 0; i < now.size(); i++)
			worst = std::max(worst, {now[i] - before[i], shape.Bones->Joints[size_t(shape.Parts[i].Joint)].Name});
		return worst;
	}
	void MakeStairs(int count) // Down towards +Z, from 0.
	{
		for (int i = 0; i < count; i++)
			Make("Step", {0, -0.2f * float(i) - 1, 0.6f + 0.3f * float(i)}, {.Size = {4, 2, 0.3f}});
		Make("Top", {0, -1, -1.55f}, {.Size = {4, 2, 4}});
		Make("Bottom", {0, -0.2f * float(count) - 1, 0.45f + 0.3f * float(count) + 5}, {.Size = {8, 2, 10}});
	}

	Entity LayTerrain(const std::function<float(vec2)>& height) // Of 128 m, in metres from its middle.
	{
		const Ground flat(ivec2(1));
		const Entity land = Make("Land", vec3(0), {.Shape = ColliderShape::Terrain});
		Content.Add(land, Terrain{.Dug = std::make_shared<const Ground>(flat.WithHeights(ivec2(0), flat.Cells(),
									  [&](ivec2 corner, float) { return height(vec2(corner - flat.Cells() / 2)); }))});
		return land;
	}
	// How far the lowest of the figure's limbs is above the ground, by its middle. Below 0: it is in it.
	std::pair<float, std::string> LowestOver(Entity land, Entity figure)
	{
		const PlacedGround ground = *PlaceGround(*Content.TryGet<Terrain>(land), Assets, WorldMatrix(Content, land));
		const RagdollShape shape = ShapeOf(figure);
		const mat4 whole = WorldMatrix(Content, figure);
		std::vector<mat4> places;
		Player.PlaceJoints(*Content.TryGet<Animator>(figure), places, whole);
		std::pair<float, std::string> lowest{100.0f, ""};
		for (const RagdollPart& part : shape.Parts)
		{
			const vec3 middle(whole * places[size_t(part.Joint)] * vec4(part.At.Position, 1));
			const std::optional<vec3> below = ground.PlaceAt(middle);
			REQUIRE(below);
			lowest = std::min(lowest, {middle.y - below->y, shape.Bones->Joints[size_t(part.Joint)].Name});
		}
		return lowest;
	}

	Tests::TemporaryFolder Folder;
	AnimationPlayer Player{Assets};
};

} // namespace

TEST_CASE_FIXTURE(Falling, "The parts of a body are found from its joints and meshes")
{
	const RagdollShape shape = ShapeOf(MakeWalker(vec3(0)));
	std::map<std::string, const RagdollPart*> parts;
	float sum = 0;
	for (const RagdollPart& part : shape.Parts)
	{
		parts[shape.Bones->Joints[size_t(part.Joint)].Name] = &part;
		sum += part.Share;
	}
	const auto parentOf = [&](const char* name)
	{ return shape.Bones->Joints[size_t(shape.Parts[size_t(parts.at(name)->Parent)].Joint)].Name; };
	CHECK_EQ(shape.Parts.size(), 17); // Neither fingers nor what only spreads how a thigh twists.
	CHECK_EQ(sum, doctest::Approx(1));
	CHECK_EQ(shape.Parts[0].Place, RagdollPlace::Hips);
	CHECK_EQ(parentOf("LeftForearm"), "LeftUpperArm");
	CHECK_EQ(parentOf("LeftShin"), "LeftThigh");
	CHECK_EQ(parentOf("Head"), "UpperChest");
	CHECK_EQ(parts.at("RightHand")->Place, RagdollPlace::Hand);
	CHECK_EQ(parts.at("LeftThigh")->Solid.Shape, ColliderShape::Capsule);
	CHECK_EQ(parts.at("UpperChest")->Solid.Shape, ColliderShape::Box);
	for (const char* name : {"UpperArm", "Forearm", "Hand", "Thigh", "Shin", "Foot"})
	{
		CAPTURE(name);
		const RagdollPart &left = *parts.at(std::string("Left") + name),
						  &right = *parts.at(std::string("Right") + name);
		CHECK_EQ(left.Share, doctest::Approx(right.Share).epsilon(0.05));
		CHECK_EQ(left.Twist, doctest::Approx(right.Twist));
		CHECK_EQ(left.Solid.Radius, doctest::Approx(right.Solid.Radius).epsilon(0.05));
	}
	// A finger goes along with its hand.
	const int finger = shape.Bones->Find("LeftIndex1");
	if (finger >= 0)
		CHECK_EQ(&shape.Parts[size_t(shape.PartOf[size_t(finger)])], parts.at("LeftHand"));
}

TEST_CASE_FIXTURE(Falling, "A part can be other than it was found, and the rest stays as it was")
{
	const Entity figure = MakeWalker(vec3(0));
	const RagdollShape found = ShapeOf(figure);
	Of(figure).Parts = {
		{.Joint = "Head", .Values = Json::MakeObject({{"Radius", 0.2f}, {"Position.y", 0.3f}, {"Share", 40}})},
		{.Joint = "LeftThigh", .Values = Json::MakeObject({{"Swing", 12}, {"Shape", "Box"}})}};
	const RagdollShape shape = ShapeOf(figure);
	REQUIRE_EQ(shape.Parts.size(), found.Parts.size());
	float sum = 0;
	for (size_t i = 0; i < shape.Parts.size(); i++)
	{
		const RagdollPart &now = shape.Parts[i], &was = found.Parts[i];
		const std::string& joint = shape.Bones->Joints[size_t(now.Joint)].Name;
		CAPTURE(joint);
		sum += now.Share;
		CHECK_EQ(now.At.Position.x, was.At.Position.x);
		if (joint == "Head")
		{
			CHECK_EQ(now.Solid.Shape, ColliderShape::Capsule);
			CHECK_EQ(now.Solid.Radius, 0.2f);
			CHECK_GE(now.Solid.Height, 0.4f); // It cannot be lower than it is thick.
			CHECK_EQ(now.At.Position.y, 0.3f);
			CHECK_EQ(now.Share, doctest::Approx(0.4));
			CHECK_EQ(shape.Found[i].Radius, was.Solid.Radius);
			continue;
		}
		CHECK_EQ(now.Share, doctest::Approx(was.Share * 0.6f / (1 - found.Parts[size_t(found.Find("Head"))].Share)));
		CHECK_EQ(shape.Found[i].Share, doctest::Approx(now.Share * 100).epsilon(0.001)); // Nobody changed theirs.
		CHECK_EQ(now.At.Position, was.At.Position);
		CHECK_EQ(now.Twist, was.Twist);
		if (joint == "LeftThigh")
		{
			CHECK_EQ(now.Solid.Shape, ColliderShape::Box); // About as large as the capsule was.
			CHECK_EQ(now.Solid.Size.y, was.Solid.Height);
			CHECK_EQ(glm::degrees(now.Swing), doctest::Approx(12));
			CHECK_EQ(now.Aside, was.Aside);
			continue;
		}
		CHECK_EQ(now.Solid.Shape, was.Solid.Shape);
		CHECK_EQ(now.Solid.Radius, was.Solid.Radius);
		CHECK_EQ(now.Swing, was.Swing);
	}
	CHECK_EQ(sum, doctest::Approx(1));
}

TEST_CASE_FIXTURE(Falling, "What a joint is told to bend towards can be what it did already")
{
	const Entity figure = MakeWalker(vec3(0));
	const RagdollShape found = ShapeOf(figure);
	for (size_t i = 1; i < found.Parts.size(); i++)
		Of(figure).Parts.push_back({.Joint = found.Bones->Joints[size_t(found.Parts[i].Joint)].Name,
			.Values = Json::MakeObject({{"Towards", ToJson(found.Found[i].Towards)}})});
	const RagdollShape shape = ShapeOf(figure);
	for (size_t i = 1; i < found.Parts.size(); i++)
	{
		CAPTURE(Of(figure).Parts[i - 1].Joint);
		const RagdollPart &now = shape.Parts[i], &was = found.Parts[i];
		CHECK_LT(glm::distance(now.Own.Axis, was.Own.Axis), 1e-3f);
		CHECK_LT(glm::distance(now.Own.Side, was.Own.Side), 1e-3f);
		CHECK_LT(glm::distance(now.OfParent.Axis, was.OfParent.Axis), 1e-3f);
		CHECK_LT(glm::distance(now.OfParent.Side, was.OfParent.Side), 1e-3f);
	}
}

TEST_CASE_FIXTURE(Falling, "A joint can be left out, become a part, or be another place of the body")
{
	const Entity figure = MakeWalker(vec3(0));
	const RagdollShape found = ShapeOf(figure);
	const auto partOf = [&](const RagdollShape& shape, const char* joint)
	{
		return shape.Bones->Joints[size_t(shape.Parts[size_t(shape.PartOf[size_t(shape.Bones->Find(joint))])].Joint)]
			.Name;
	};
	CHECK_EQ(partOf(found, "LeftIndex1"), "LeftHand");
	Of(figure).Parts = {{.Joint = "LeftHand", .Values = Json::MakeObject({{"IsPart", false}, {"Radius", 0.5f}})}};
	RagdollShape shape = ShapeOf(figure);
	CHECK_EQ(shape.Parts.size(), 16);
	CHECK_EQ(shape.Find("LeftHand"), -1);
	CHECK(shape.IsFound[size_t(shape.Bones->Find("LeftHand"))]);
	CHECK_EQ(partOf(shape, "LeftIndex1"), "LeftForearm");
	CHECK_GT(shape.Parts[size_t(shape.Find("LeftForearm"))].Solid.Height,
		found.Parts[size_t(found.Find("LeftForearm"))].Solid.Height); // It is as long as both now.

	Of(figure).Parts = {{.Joint = "LeftIndex1", .Values = Json::MakeObject({{"IsPart", true}})}};
	shape = ShapeOf(figure);
	CHECK_EQ(shape.Parts.size(), 18);
	const int finger = shape.Find("LeftIndex1");
	REQUIRE_GE(finger, 0);
	CHECK_FALSE(shape.Found[size_t(finger)].IsPart);
	CHECK_EQ(shape.Parts[size_t(finger)].Parent, shape.Find("LeftHand"));

	CHECK(found.Parts[size_t(found.Find("LeftShin"))].IsHinge);
	Of(figure).Parts = {{.Joint = "LeftShin", .Values = Json::MakeObject({{"Place", "Other"}})}};
	shape = ShapeOf(figure);
	const auto shin = size_t(shape.Find("LeftShin"));
	CHECK_FALSE(shape.Parts[shin].IsHinge); // So it bends every way, and that counts as found.
	CHECK_EQ(shape.Parts[shin].Place, RagdollPlace::Other);
	CHECK_EQ(shape.Found[shin].Place, RagdollPlace::Shin);
	CHECK_EQ(shape.Found[shin].Swing, doctest::Approx(40));

	// The one on which all others hang stays.
	Of(figure).Parts = {{.Joint = "Hips", .Values = Json::MakeObject({{"IsPart", false}})}};
	CHECK_EQ(ShapeOf(figure).Parts.size(), 17);
}

TEST_CASE_FIXTURE(Falling, "Who falls with changed parts stays together and bends as far as they were told")
{
	MakeFloor();
	const Entity figure = MakeWalker(vec3(0));
	const quat turned = ShapeOf(figure).Found[size_t(ShapeOf(figure).Find("LeftThigh"))].Towards *
						glm::angleAxis(glm::radians(20.0f), vec3(0, 0, 1));
	Of(figure).Parts = {{.Joint = "Head", .Values = Json::MakeObject({{"Radius", 0.16f}, {"Twist", 0}})},
		{.Joint = "LeftHand", .Values = Json::MakeObject({{"IsPart", false}})},
		{.Joint = "LeftThigh", .Values = Json::MakeObject({{"Towards", ToJson(turned)}, {"Swing", 70}})},
		{.Joint = "Nobody", .Values = Json::MakeObject({{"Radius", 1}})}};
	const uint64_t begun = Log::ReadAfter(0).empty() ? 0 : Log::ReadAfter(0).back().Number;
	Play(10);
	const RagdollShape shape = ShapeOf(figure);
	CHECK_EQ(shape.Parts.size(), 16);
	const std::vector<vec3> before = JointsOf(figure);
	Of(figure).IsOn = true;
	Play(1);
	const std::vector<float> atFirst = Overbent(figure, shape);
	Play(400);
	CHECK_LT(Torn(shape, before, JointsOf(figure)), 0.03f);
	const auto [most, joint] = Worst(shape, atFirst, Overbent(figure, shape));
	CAPTURE(joint);
	CHECK_LT(most, 6);
	CHECK_LT(HipsOf(figure).y, 0.4f);
	int said = 0;
	for (const LogEntry& entry : Log::ReadAfter(begun))
		said += entry.Message.find("\"Nobody\"") != std::string::npos;
	CHECK_EQ(said, 1);
}

TEST_CASE_FIXTURE(Falling, "The same changes give the same parts again, and other ones others")
{
	const Entity figure = MakeWalker(vec3(0));
	const auto parts = [&] { return FindHitParts(Content, Assets, figure).Take(); };
	const auto found = parts();
	Of(figure).Parts = {{.Joint = "Head", .Values = Json::MakeObject({{"Radius", 0.2f}})}};
	const auto large = parts();
	CHECK_NE(large, found);
	CHECK_EQ(parts(), large); // What is in the world of physics already is not made anew.
	CHECK_EQ(large->Parts[size_t(large->Find("Head"))].Solid.Radius, 0.2f); // Shots go by it too.
	for (int i = 0; i < 600; i++)                                           // As somebody who pulls at it.
	{
		Of(figure).Parts[0].Values.Set("Radius", 0.1f + 0.0001f * float(i));
		REQUIRE_EQ(parts()->Parts.size(), 17);
	}
	Of(figure).Parts.clear();
	CHECK_EQ(parts()->Parts[size_t(found->Find("Head"))].Solid.Radius,
		found->Parts[size_t(found->Find("Head"))].Solid.Radius);
}

TEST_CASE("Bones are told by their names")
{
	CHECK_EQ(PlaceByName("mixamorig:LeftUpLeg"), RagdollPlace::Thigh);
	CHECK_EQ(PlaceByName("mixamorig:LeftForeArm"), RagdollPlace::Forearm);
	CHECK_EQ(PlaceByName("mixamorig:LeftArm"), RagdollPlace::UpperArm);
	CHECK_EQ(PlaceByName("mixamorig:LeftShoulder"), RagdollPlace::Collar);
	CHECK_EQ(PlaceByName("upper_arm.L"), RagdollPlace::UpperArm);
	CHECK_EQ(PlaceByName("calf_l"), RagdollPlace::Shin);
	CHECK_EQ(PlaceByName("Bip01 R Calf"), RagdollPlace::Shin);
	CHECK_EQ(PlaceByName("Pelvis"), RagdollPlace::Hips);
	CHECK_EQ(PlaceByName("Joint_12"), RagdollPlace::Other);
}

TEST_CASE_FIXTURE(Falling, "Who falls begins as it stood, and as fast as it moved")
{
	Content.Add(Content.Create("Physics"), PhysicsRules{.Gravity = {0, 0, 0}});
	const Entity figure = MakeWalker(vec3(0)), twin = MakeWalker({0, 0, 3}); // Who walks on.
	Play(20);
	Of(figure).IsOn = true;
	Play();
	const std::vector<vec3> now = JointsOf(figure);
	// The clip had moved on already when physics took over, and moved the limbs on by one more step.
	Play();
	const std::vector<vec3> others = JointsOf(twin);
	const RagdollShape shape = ShapeOf(figure);
	for (const RagdollPart& part : shape.Parts)
	{
		const auto joint = size_t(part.Joint);
		CAPTURE(shape.Bones->Joints[joint].Name);
		CHECK_LT(glm::distance(others[joint] - vec3(0, 0, 3), now[joint]), 0.005f); // A foot moves by 6 cm meanwhile.
	}
}

TEST_CASE_FIXTURE(Falling, "Who falls stays together and comes to rest")
{
	MakeFloor();
	for (const char* clip : {"Idle", "Walk"})
	{
		CAPTURE(std::string(clip));
		const float side = clip[0] == 'I' ? -3.0f : 3.0f;
		const Entity figure = MakeWalker(vec3(side, 0, 0), {}, clip);
		const RagdollShape shape = ShapeOf(figure);
		Play(20);
		const std::vector<vec3> before = JointsOf(figure);
		Of(figure).IsOn = true;
		Play();
		REQUIRE_EQ(HeldOf(figure).size(), before.size());
		std::vector<vec3> now = JointsOf(figure);
		const std::vector<float> bentAtFirst = Overbent(figure, shape);
		float torn = 0, lowest = 1;
		std::pair<float, std::string> overbent;
		int steps = 1;
		for (; steps < 600 && !Of(figure).IsAsleep; steps++)
		{
			Play();
			now = JointsOf(figure);
			torn = std::max(torn, Torn(shape, before, now));
			lowest = std::min(lowest, std::ranges::min_element(now, {}, &vec3::y)->y);
			overbent = std::max(overbent, Worst(shape, bentAtFirst, Overbent(figure, shape)));
		}
		const auto atFirst = Worst(shape, std::vector<float>(bentAtFirst.size()), bentAtFirst);
		MESSAGE(std::string(clip), ": overbent at first ", atFirst.first, " at ", atFirst.second, ", torn ", torn,
			", lowest ", lowest, ", overbent ", overbent.first, " at ", overbent.second, ", asleep after ", steps,
			" steps, hips at ", now[0].y);
		CHECK_LT(torn, 0.03f);
		CHECK_GT(lowest, -0.03f);
		CHECK_LT(overbent.first, 25.0f);
		CHECK_LT(Worst(shape, bentAtFirst, Overbent(figure, shape)).first, 8.0f);
		CHECK_LT(steps, 600);
		CHECK_LT(now[0].y, 0.4f);
	}
}

TEST_CASE_FIXTURE(Falling, "Who falls down stairs lies below them")
{
	MakeStairs(12);
	const Entity figure = MakeWalker(vec3(0, 0, 0.3f));
	const RagdollShape shape = ShapeOf(figure);
	Play(10);
	const std::vector<vec3> before = JointsOf(figure);
	Of(figure).IsOn = true;
	Of(figure).Push({0, 0, 70 * 4.0f});
	Play();
	const std::vector<float> bentAtFirst = Overbent(figure, shape);
	float torn = 0;
	std::pair<float, std::string> overbent;
	int steps = 0;
	for (; steps < 900 && !Of(figure).IsAsleep; steps++)
	{
		Play();
		torn = std::max(torn, Torn(shape, before, JointsOf(figure)));
		overbent = std::max(overbent, Worst(shape, bentAtFirst, Overbent(figure, shape)));
	}
	const vec3 hips = HipsOf(figure);
	MESSAGE("stairs: torn ", torn, ", overbent ", overbent.first, " at ", overbent.second, ", asleep after ", steps,
		" steps, hips at ", hips.x, " ", hips.y, " ", hips.z);
	CHECK_LT(steps, 900);
	CHECK_LT(hips.y, -0.8f);
	CHECK_LT(torn, 0.05f);
	CHECK_LT(overbent.first, 25.0f);
}

TEST_CASE_FIXTURE(Falling, "Who falls on a terrain lies on it, however steep it is")
{
	const auto height = [](vec2 at) { return at.x * 0.6f + 0.3f * std::sin(at.y * 0.8f); }; // About 31 degrees.
	const Entity land = LayTerrain(height);
	std::vector<Entity> figures;
	for (int i = 0; i < 8; i++)
	{
		const vec2 at(-14 + 4 * i, 5 * (i % 3));
		figures.push_back(MakeWalker({at.x, height(at) + 0.1f, at.y}, {}, i % 2 ? "Run" : "Walk"));
		// Each looks another way, so that some have a foot in the slope.
		Content.TryGet<Transform>(Content.ParentOf(figures.back()))->Rotation =
			glm::angleAxis(glm::radians(45.0f * float(i)), vec3(0, 1, 0));
	}
	Play(20);
	for (const Entity figure : figures)
		Of(figure).IsOn = true;
	for (int second = 0; second < 6; second++)
	{
		Play(60);
		for (size_t i = 0; i < figures.size(); i++)
		{
			CAPTURE(second);
			CAPTURE(i);
			const auto [lowest, part] = LowestOver(land, figures[i]);
			CAPTURE(part);
			CHECK_GT(lowest, 0);
		}
	}
}

TEST_CASE_FIXTURE(Falling, "The ground that rises under who has fallen takes the whole of it along")
{
	const Entity land = LayTerrain([](vec2) { return 0.0f; });
	const Entity figure = MakeWalker({0, 0.05f, 0}, {.IsOn = true});
	const Entity crate = MakeBody("Crate", {3, 0.25f, 0}, {.Size = vec3(0.5f)});
	Play(300);
	const RagdollShape shape = ShapeOf(figure);
	const std::vector<vec3> before = JointsOf(figure);
	const float crateBefore = At(crate).y;
	const auto raise = [&](ivec2 first, ivec2 last, float by)
	{
		Terrain& terrain = *Content.TryGet<Terrain>(land);
		const ivec2 middle = terrain.Dug->Cells() / 2;
		terrain.Dug = std::make_shared<const Ground>(
			terrain.Dug->WithHeights(middle + first, middle + last, [&](ivec2, float now) { return now + by; }));
	};
	raise({-20, -20}, {20, 20}, 0.4f);
	Play();
	const std::vector<vec3> now = JointsOf(figure);
	for (size_t i = 0; i < now.size(); i++)
		CHECK_LT(glm::distance(now[i], before[i] + vec3(0, 0.4f, 0)), 0.02f); // As it lay.
	CHECK_EQ(At(crate).y, doctest::Approx(crateBefore + 0.4f).epsilon(0.02));

	// Only below its feet, step by step, as somebody does who paints: nothing is torn, and nobody is left in it.
	for (int i = 0; i < 40; i++)
	{
		raise({-2, -2}, {0, 2}, 0.02f);
		Play();
		CHECK_LT(Torn(shape, before, JointsOf(figure)), 0.05f);
		CHECK_GT(LowestOver(land, figure).first, 0);
	}
	Play(300);
	CHECK_LT(Torn(shape, before, JointsOf(figure)), 0.02f);
	CHECK_GT(LowestOver(land, figure).first, 0);
}

TEST_CASE("Two that fall in the same way do so to the last bit")
{
	std::vector<mat4> first;
	for (int run = 0; run < 2; run++)
	{
		Falling falling;
		falling.MakeStairs(6);
		const Entity figure = falling.MakeWalker(vec3(0, 0, 0.3f));
		falling.Play(5);
		falling.Of(figure).IsOn = true;
		falling.Of(figure).PushAt({30, 40, 300}, falling.JointAt(figure, "Head"));
		falling.Play(150);
		if (run == 0)
			first = falling.HeldOf(figure);
		else
			CHECK(first == falling.HeldOf(figure));
	}
}

TEST_CASE_FIXTURE(Falling, "Who it belongs to stands still meanwhile, and is not in its way")
{
	MakeFloor();
	const Entity figure = MakeWalker(vec3(0));
	const Entity walker = Content.ParentOf(figure);
	Play(10);
	const vec3 before = At(walker);
	CHECK(Get().CastRay({0, 0.9f, 5}, {0, 0, -1}, 10)->Thing == walker);
	Of(figure).IsOn = true;
	Content.TryGet<Character>(walker)->Velocity = {3, 0, 0};
	Play(120);
	CHECK(At(walker) == before);
	CHECK_EQ(Content.TryGet<Character>(walker)->Velocity, vec3(0));
	CHECK_FALSE(Get().CastRay({0, 1.7f, 5}, {0, 0, -1}, 10)); // Nobody stands there any more.
	CHECK_EQ(Get().Counts().Things, 1 + 1 + 17);

	Of(figure).IsOn = false;
	Play(2);
	CHECK(HeldOf(figure).empty());
	CHECK_EQ(Get().Counts().Things, 2);
	CHECK(Get().CastRay({0, 1.7f, 5}, {0, 0, -1}, 10)->Thing == walker);
	Content.TryGet<Character>(walker)->Velocity = {3, 0, 0};
	Play();
	CHECK_GT(At(walker).x, 0.02f);

	Of(figure).IsOn = true; // Again, and then everything of it goes.
	Play(5);
	Content.Destroy(walker);
	Play();
	CHECK_EQ(Get().Counts().Things, 1);
}

TEST_CASE_FIXTURE(Falling, "A push throws the whole of it, and one at a place mostly the part that is there")
{
	Content.Add(Content.Create("Physics"), PhysicsRules{.Gravity = {0, 0, 0}});
	const Entity whole = MakeWalker({0, 0, 0}, {.Damping = 0}), head = MakeWalker({5, 0, 0}, {.Damping = 0}),
				 off = MakeWalker({10, 0, 0}, {.Damping = 0});
	Of(off).Push({0, 0, 700});
	Play(2);
	const vec3 before = HipsOf(whole);
	for (const Entity each : {whole, head, off})
		Of(each).IsOn = true;
	Of(whole).Push({0, 0, 140}); // 2 m/s.
	Of(head).PushAt({0, 0, 20}, JointAt(head, "Head") + vec3(0, 0.1f, 0.1f));
	const vec3 headBefore = JointAt(head, "Head"), hipsBefore = HipsOf(head);
	Play(6);
	CHECK_EQ(HipsOf(whole).z - before.z, doctest::Approx(0.2f).epsilon(0.15));
	const float headMoved = JointAt(head, "Head").z - headBefore.z, hipsMoved = HipsOf(head).z - hipsBefore.z;
	MESSAGE("head moved ", headMoved, ", hips ", hipsMoved);
	CHECK_GT(headMoved, hipsMoved * 3);
	CHECK_LT(std::abs(HipsOf(off).z), 0.15f); // Its push came while it stood.
}

TEST_CASE_FIXTURE(Falling, "Rays and touches name the joint, and layers count for its parts")
{
	Layers = {{"Default"}, {"Ghosts", {"Default"}}};
	Content.TryGet<Collider>(MakeFloor())->Layer = "Default";
	const Entity figure = MakeWalker(vec3(0)), ghost = MakeWalker({4, 0, 0}, {.Layer = "Ghosts"});
	const Entity walker = Content.ParentOf(figure);
	Play(2);
	Of(figure).IsOn = Of(ghost).IsOn = true;
	Play();
	const vec3 head = JointAt(figure, "Head") + vec3(0, 0.12f, 0);
	const auto hit = Get().CastRay(head + vec3(0, 0, 3), {0, 0, -1}, 5);
	REQUIRE(hit);
	CHECK(hit->Thing == walker);
	CHECK(hit->Part == figure);
	CHECK_EQ(hit->Joint, "Head");
	CHECK_FALSE(Get().CastRay(head + vec3(0, 0, 3), {0, 0, -1}, 5, {.Except = walker}));
	bool hasTouched = false;
	for (int i = 0; i < 120; i++)
	{
		Play();
		for (const Touch& touch : Get().Touches())
		{
			CHECK(touch.Thing != touch.Other);
			hasTouched |=
				touch.Thing == walker && touch.Part == figure && !touch.Joint.empty() && touch.OtherJoint.empty();
		}
	}
	CHECK(hasTouched);
	CHECK_LT(HipsOf(ghost).y, -5.0f); // Through the floor.
}

TEST_CASE_FIXTURE(Falling, "Who stands is hit where they are, in their HitLayer")
{
	Layers = {{"Players"}, {"Bodies"}, {"Hits"}};
	MakeFloor();
	const Entity figure = MakeWalker(vec3(0), {.Layer = "Bodies", .HitLayer = "Hits"});
	const Entity walker = Content.ParentOf(figure);
	Content.TryGet<Collider>(walker)->Layer = "Players";
	const PhysicsFilter hits{.Layers = {"Hits"}}, players{.Layers = {"Players"}};
	const auto middleOf = [&](const char* name)
	{
		const RagdollShape shape = ShapeOf(figure);
		std::vector<mat4> places;
		const mat4 whole = WorldMatrix(Content, figure);
		Player.PlaceJoints(*Content.TryGet<Animator>(figure), places, whole);
		for (const RagdollPart& part : shape.Parts)
			if (shape.Bones->Joints[size_t(part.Joint)].Name == name)
				return vec3(whole * places[size_t(part.Joint)] * vec4(part.At.Position, 1));
		FAIL("there is no such part");
		return vec3(0);
	};
	const auto jointAt = [&](const vec3& from, const vec3& to, const PhysicsFilter& filter)
	{
		const auto hit = Get().CastRay(from, to - from, glm::distance(from, to), filter);
		return hit ? hit->Joint : "nothing";
	};
	CHECK_EQ(jointAt(middleOf("Head") + vec3(0, 0, 3), middleOf("Head"), hits), "Head"); // Before the first step.

	std::vector<vec3> hands;
	for (int i = 0; i < 6; i++) // It walks, and swings its arms.
	{
		CAPTURE(i);
		Play(7);
		hands.push_back(middleOf("LeftHand"));
		CHECK_EQ(jointAt(hands.back() + vec3(2, 0, 0), hands.back(), hits), "LeftHand");
		CHECK_EQ(jointAt(middleOf("RightHand") - vec3(2, 0, 0), middleOf("RightHand"), hits), "RightHand");
		CHECK_EQ(jointAt(middleOf("Head") + vec3(0, 0, 3), middleOf("Head"), hits), "Head");
	}
	CHECK_GT(glm::distance(hands[0], hands[2]) + glm::distance(hands[2], hands[4]), 0.1f);

	const vec3 head = middleOf("Head"), front = head + vec3(0, 0, 3), back = head - vec3(0, 0, 3), aside(0.2f, 0, 0);
	const auto hit = Get().CastRay(front, {0, 0, -1}, 6, hits);
	REQUIRE(hit);
	CHECK_EQ(hit->Thing, walker);
	CHECK_EQ(hit->Part, figure);
	CHECK_GT(hit->Normal.z, 0.7f);
	CHECK_EQ(hit->Position.z, doctest::Approx(3 + head.z - hit->Distance));
	// Beside the ear there is only air, although the capsule that walks is still there.
	CHECK_EQ(jointAt(front + aside, back + aside, hits), "nothing");
	CHECK_EQ(jointAt(front + aside, back + aside, players), "");
	CHECK_EQ(jointAt(front, back, players), ""); // Its parts are in none of these.

	PhysicsFilter others = hits;
	for (const Entity each : {walker, figure})
	{
		others.Except = each;
		CHECK_EQ(jointAt(front, back, others), "nothing");
	}
	const Collider ball{.Shape = ColliderShape::Sphere, .Radius = 0.15f};
	const auto metBy = [&](const vec3& from)
	{
		const auto met = Get().CastShape(ball, from, {1, 0, 0, 0}, {0, 0, -1}, 6, hits);
		REQUIRE(met);
		CHECK_EQ(met->Thing, walker);
		CHECK_EQ(glm::distance(met->Position, from - vec3(0, 0, met->Distance)), doctest::Approx(0.15f).epsilon(0.02));
		return *met;
	};
	CHECK_EQ(metBy(front + aside + vec3(0, 0.1f, 0)).Joint, "Head");
	const PhysicsHit shoulder = metBy(front + aside); // The ball reaches down to it.
	CHECK_EQ(shoulder.Joint, "UpperChest");
	CHECK_LT(shoulder.Position.y, head.y - 0.1f);
	CHECK_EQ(Get().Overlap(ball, head, {1, 0, 0, 0}, hits), std::vector{walker});
	CHECK(Get().Overlap(ball, head + vec3(0.5f, 0, 0), {1, 0, 0, 0}, hits).empty());

	// What is nearer counts, whichever kind it is.
	Make("Wall", head + vec3(0, 0, 1), {.Size = {1, 1, 0.1f}, .Layer = "Hits"});
	Play();
	CHECK_EQ(jointAt(front, back, hits), "");
	CHECK_EQ(jointAt(back, front, hits), "Head");

	// A script moves it, and asks at once.
	Content.TryGet<Transform>(walker)->Position.x = 5;
	CHECK_EQ(jointAt(back, front, hits), "");
	CHECK_EQ(jointAt(back + vec3(5, 0, 0), front + vec3(5, 0, 0), hits), "Head");
	Content.TryGet<Transform>(figure)->Scale = vec3(0.001f); // Hidden.
	CHECK_EQ(jointAt(back + vec3(5, 0, 0), front + vec3(5, 0, 0), hits), "nothing");
	Content.TryGet<Transform>(figure)->Scale = vec3(1);

	Of(figure).IsOn = true;
	Play();
	CHECK_EQ(jointAt(back + vec3(5, 0, 0), front + vec3(5, 0, 0), hits), "nothing");
	CHECK_EQ(jointAt(back + vec3(5, 0, 0), front + vec3(5, 0, 0), {.Layers = {"Bodies"}}), "Head");
}

TEST_CASE_FIXTURE(Falling, "A mesh that only hangs on what lies below a hand is held, and no part of who holds it")
{
	const Skeleton bones = *ShapeOf(MakeWalker(vec3(0))).Bones;
	const auto isHeld = [&](std::initializer_list<const char*> joints)
	{
		JointPoints points(bones.Joints.size());
		for (const char* joint : joints)
			points[size_t(bones.Find(joint))].push_back(vec3(0));
		return IsOnlyHeld(points, bones);
	};
	CHECK(isHeld({"LeftIndex1"}));
	CHECK_FALSE(isHeld({"LeftIndex1", "LeftHand"})); // A glove.
	CHECK_FALSE(isHeld({"LeftIndex1", "Head"}));
	CHECK_FALSE(isHeld({"LeftForearm"}));
	CHECK_FALSE(isHeld({}));
}

TEST_CASE_FIXTURE(Falling, "Who was moved by a script falls on as fast, also if the script stops at once")
{
	Content.Add(Content.Create("Physics"), PhysicsRules{.Gravity = {0, 0, 0}});
	const Entity runs = MakeWalker({0, 0, 0}, {.Damping = 0}, "Idle"),
				 stands = MakeWalker({3, 0, 0}, {.Damping = 0}, "Idle"),
				 grows = MakeWalker({6, 0, 0}, {.Damping = 0}, "Idle");
	for (const Entity each : {runs, stands, grows})
		Content.Remove<Character>(Content.ParentOf(each));
	Content.TryGet<Transform>(grows)->Scale = vec3(0.001f); // As a game hides who looks through a scope.
	const auto move = [&](float metres)
	{
		Content.TryGet<Transform>(Content.ParentOf(runs))->Position.z += metres;
		Play();
	};
	for (int i = 0; i < 10; i++)
		move(0.1f); // 6 m/s.
	Content.TryGet<Transform>(grows)->Scale = vec3(1);
	for (const Entity each : {runs, stands, grows})
		Of(each).IsOn = true;
	const float before = At(Content.ParentOf(runs)).z;
	Play(10);
	CHECK_EQ(HipsOf(runs).z - before, doctest::Approx(1).epsilon(0.1));
	CHECK_LT(std::abs(HipsOf(stands).z), 0.05f);
	CHECK_LT(glm::distance(HipsOf(grows), HipsOf(stands) + vec3(3, 0, 0)), 0.05f);
}

TEST_CASE_FIXTURE(Falling, "What hangs on a joint goes along")
{
	MakeFloor();
	const Entity figure = MakeWalker(vec3(0));
	const Entity hat = Make("Hat", {0, 0.2f, 0}, {.Size = vec3(0.1f)}, figure);
	Content.Add(hat, JointAttachment{.Joint = "Head"});
	Play(5);
	Of(figure).IsOn = true;
	Play(100);
	CHECK_LT(glm::distance(vec3(WorldMatrix(Content, hat)[3]), JointAt(figure, "Head")), 0.25f);
	CHECK_LT(WorldMatrix(Content, hat)[3].y, 0.6f);
}

TEST_CASE_FIXTURE(Falling, "What cannot fall says so once")
{
	const uint64_t before = Log::ReadAfter(0).empty() ? 0 : Log::ReadAfter(0).back().Number;
	const Entity bare = Content.Create("Bare");
	Content.Add(bare, Transform{});
	Content.Add(bare, Ragdoll{.IsOn = true});
	const Entity stretched = MakeWalker(vec3(0));
	Content.TryGet<Transform>(stretched)->Scale = {1, 2, 1};
	Of(stretched).IsOn = true;
	Play(3);
	std::string all;
	for (const LogEntry& entry : Log::ReadAfter(before))
		all += entry.Message + "\n";
	CAPTURE(all);
	const auto count = [&](std::string_view words)
	{
		size_t found = 0;
		for (size_t at = all.find(words); at != std::string::npos; at = all.find(words, at + 1))
			found++;
		return found;
	};
	CHECK_EQ(count("there is no Animator on the same entity"), 1);
	CHECK_EQ(count("its scale is not the same along all axes"), 1);
	CHECK(HeldOf(stretched).empty());
}

TEST_CASE_FIXTURE(Falling, "What falling figures cost" * doctest::skip())
{
	Layers = {{"Hits"}};
	MakeFloor();
	std::vector<Entity> figures;
	for (int i = 0; i < 8; i++)
		figures.push_back(MakeWalker({float(i % 4) * 1.5f, 0, float(i / 4) * 1.5f}));
	Play(5);
	Measure("8 that stand", 60, [&] { Step(); });
	for (const Entity figure : figures)
		Of(figure).HitLayer = "Hits";
	Step();
	Measure("8 that stand, and 9 rays among them", 60,
		[&]
		{
			for (int i = 0; i < 9; i++)
				(void)Get().CastRay({-5, 1 + 0.05f * float(i), 0}, {1, 0, 0}, 20, {.Layers = {"Hits"}});
			Step();
		});
	for (const Entity figure : figures)
		Of(figure).IsOn = true;
	Measure("8 begin", 1, [&] { Step(); });
	Measure("8 that fall", 90, [&] { Step(); });
	int steps = 0;
	while (Get().Counts().Awake > 0 && steps < 1000)
		Step(), steps++;
	MESSAGE("asleep after another " << steps << " steps, awake now: " << Get().Counts().Awake);
	Measure("8 that lie still", 60, [&] { Step(); });
}
