// Terrains while they are worked on: undo, and when their files are written.
#include "Editor/SessionFixture.h"
#include "Engine/Core/File.h"
#include "Engine/Terrain/GroundFile.h"
#include "TemporaryFolder.h"

#include <doctest/doctest.h>

TEST_SUITE_BEGIN("Grounds");

namespace Engine::Editor
{

namespace
{

struct LiftArguments
{
	std::string Ground;
	int X = 0;
	float By = 1;
	bool Fails = false;
};
void Describe(StructBuilder<LiftArguments>& type)
{
	type.Name("LiftArguments");
	type.Field("Ground", &LiftArguments::Ground);
	type.Field("X", &LiftArguments::X);
	type.Field("By", &LiftArguments::By);
	type.Field("Fails", &LiftArguments::Fails);
}

struct GroundsFixture : SessionFixture
{
	GroundsFixture()
	{
		// Lifts one corner, as the smallest brush would.
		Editor->Commands().AddEdit<LiftArguments>({"Test.Lift", "Lift", "Lifts one corner."},
			[](EditContext& edit, const LiftArguments& arguments) -> Result<Json>
			{
				const AssetId id = *AssetId::Parse(arguments.Ground);
				const Result<std::shared_ptr<const Ground>> before = edit.ReadGround(id);
				if (!before)
					return before.GetError();
				const ivec2 at(arguments.X, 3);
				edit.SetGround(id, std::make_shared<const Ground>((*before)->WithHeights(
									   at, at, [&](ivec2, float height) { return height + arguments.By; })));
				if (arguments.Fails)
					return Error{"it was only to try"};
				return Json::MakeObject();
			});
		Run("Project.Create", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(Folder / "Game")}})));
		const Result<AssetId> made = Editor->Assets().Create("Terrains/Hills.terrain", PackGround(Ground({2, 1}, 5)));
		REQUIRE_MESSAGE(made.IsOk(), (made ? "" : made.GetError().Describe()));
		Id = *made;
		File = Editor->ProjectFolder() / "Terrains/Hills.terrain";
	}
	void Lift(int x, float by, const std::string& key = {})
	{
		Run("Test.Lift", std::format(R"({{"Ground": "{}", "X": {}, "By": {}}})", Id.ToText(), x, by),
			{.MergeKey = key});
	}
	std::shared_ptr<const Ground> Now() { return Editor->Assets().Kept<GroundBook>().Find(Id); }
	float At(int x) { return Now()->CornerAt({x, 3}); }
	float AtInFile(int x)
	{
		const Result<Ground> ground = LoadGroundFile(File);
		REQUIRE(ground);
		return ground->CornerAt({x, 3});
	}

	Tests::TemporaryFolder Folder;
	void Protect(bool isProtected)
	{
		using std::filesystem::perms;
		std::filesystem::permissions(File, perms::owner_write | perms::group_write | perms::others_write,
			isProtected ? std::filesystem::perm_options::remove : std::filesystem::perm_options::add);
	}

	AssetId Id;
	std::filesystem::path File;
};

} // namespace

TEST_CASE_FIXTURE(GroundsFixture, "A change of a terrain is seen at once, and undone and done again")
{
	const uint64_t revision = Editor->Assets().Revision();
	const uint32_t version = Editor->Assets().Find(Id)->Version;
	const std::shared_ptr<const Ground> first = Now();
	Lift(10, 2);
	CHECK_EQ(At(10), 7);
	CHECK_FALSE(Editor->IsModified()); // It is no part of the scene.
	CHECK_EQ(Editor->GetHistory().Steps().back().About, "Hills");
	const Ground::HeightsPointer untouched = Now()->HeightBlocks()[0];
	Lift(200, 3);
	CHECK_EQ(Now()->HeightBlocks()[0], untouched);
	Run("Edit.Undo");
	CHECK_EQ(At(200), 5);
	CHECK_EQ(At(10), 7);
	Run("Edit.Undo");
	CHECK(Now()->HasSameBlocks(*first));
	Run("Edit.Redo");
	Run("Edit.Redo");
	CHECK_EQ(At(10), 7);
	CHECK_EQ(At(200), 8);
	// Nobody has to load anything anew for it.
	CHECK_EQ(Editor->Assets().Revision(), revision);
	CHECK_EQ(Editor->Assets().Find(Id)->Version, version);
}

TEST_CASE_FIXTURE(GroundsFixture, "A stroke is one step, and one that comes back to where it began is none")
{
	Lift(10, 2, "drag");
	Lift(20, 2, "drag");
	Lift(10, 2, "drag");
	CHECK_EQ(Editor->GetHistory().Steps().size(), 1);
	CHECK_EQ(At(10), 9);
	Run("Edit.Undo");
	CHECK_EQ(At(10), 5);
	CHECK_EQ(At(20), 5);

	const Result<Json> failed = Editor->Run("Test.Lift", Json::MakeObject({{"Ground", Id.ToText()}, {"Fails", true}}));
	CHECK_FALSE(failed);
	CHECK_EQ(At(0), 5);
	CHECK_FALSE(Editor->GetHistory().CanUndo());

	// In a group with something else, in whatever order.
	Editor->BeginGroup("Both");
	Lift(1, 1);
	Create("Box");
	Lift(1, 1);
	REQUIRE(Editor->EndGroup());
	CHECK_EQ(Editor->GetHistory().Steps().size(), 1);
	Run("Edit.Undo");
	CHECK_EQ(At(1), 5);
	CHECK_EQ(Tree(), "");
}

TEST_CASE_FIXTURE(GroundsFixture, "The file follows when it is quiet, or as soon as somebody needs it")
{
	GroundKeeper keeper(Editor->Assets());
	const Result<std::shared_ptr<const Ground>> ground = keeper.Read(Id);
	REQUIRE(ground);
	const auto lift = [&](float by)
	{
		keeper.Set(Id, std::make_shared<const Ground>(
						   Now()->WithHeights({10, 3}, {10, 3}, [&](ivec2, float height) { return height + by; })));
	};
	lift(1);
	const GroundKeeper::Clock::time_point now = GroundKeeper::Clock::now();
	keeper.WriteWhenQuiet(now);
	CHECK_EQ(AtInFile(10), 5);
	CHECK(keeper.HasUnwritten());
	keeper.WriteWhenQuiet(now + std::chrono::seconds(2));
	CHECK_EQ(AtInFile(10), 6);
	CHECK_FALSE(keeper.HasUnwritten());

	// One that is as in the file again does not have to be written.
	const std::shared_ptr<const Ground> written = Now();
	const auto changed = std::filesystem::last_write_time(File);
	lift(1);
	keeper.Set(Id, written);
	REQUIRE(keeper.Write());
	CHECK_EQ(std::filesystem::last_write_time(File), changed);
	CHECK_FALSE(keeper.HasUnwritten());

	// Whoever saves, moves or copies.
	Lift(20, 4);
	CHECK_EQ(AtInFile(20), 5);
	Run("Scene.Save", R"({"Path": "Main.scene", "Overwrite": true})");
	CHECK_EQ(AtInFile(20), 9);
	Lift(20, 1);
	const std::shared_ptr<const Ground> before = Now();
	Run("File.Move", R"({"Path": "Terrains", "To": "Land"})");
	CHECK_FALSE(std::filesystem::exists(File));
	File = Editor->ProjectFolder() / "Land/Hills.terrain";
	CHECK_EQ(AtInFile(20), 10);
	CHECK_EQ(Now(), before); // The same blocks, so nothing that was made of them is made anew.
	Run("Edit.Undo");
	CHECK_EQ(At(20), 9);
	Run("Project.Open", std::format(R"({{"Folder": {}}})", WriteJson(Json(PathToUtf8(Editor->ProjectFolder())))));
	CHECK_EQ(AtInFile(20), 9);
	CHECK_EQ(At(20), 9);
}

TEST_CASE_FIXTURE(GroundsFixture, "What another program does to the file is never written over")
{
	Lift(10, 1);
	REQUIRE(Editor->SaveGrounds());
	REQUIRE(SaveGroundFile(File, Ground({2, 1}, 100)));
	// The next change is one of what is in the file now.
	Lift(20, 1);
	CHECK_EQ(At(10), 100);
	CHECK_EQ(At(20), 101);
	Run("Edit.Undo");
	CHECK_EQ(At(20), 100);
	// The step before that was about another ground.
	Run("Edit.Undo");
	CHECK_EQ(At(10), 100);

	// Between a change and its writing.
	Lift(20, 1);
	REQUIRE(SaveGroundFile(File, Ground({2, 1}, 200)));
	REQUIRE(Editor->SaveGrounds());
	CHECK_EQ(AtInFile(20), 200);
	CHECK_EQ(At(20), 200);

	// It was taken away: it does not come back by itself.
	Lift(20, 1);
	std::filesystem::remove(File);
	REQUIRE(Editor->SaveGrounds());
	CHECK_FALSE(std::filesystem::exists(File));
}

TEST_CASE_FIXTURE(GroundsFixture, "What another program saves in the middle of a step does not become a part of it")
{
	Editor->BeginGroup("Both");
	Lift(10, 1);
	REQUIRE(Editor->SaveGrounds());
	REQUIRE(SaveGroundFile(File, Ground({2, 1}, 100)));
	Lift(20, 1);
	REQUIRE(Editor->EndGroup());
	CHECK_EQ(At(20), 101);
	Run("Edit.Undo");
	CHECK_EQ(At(20), 100); // And not 5, which is what lay there before the other one came.
	CHECK_EQ(At(10), 100);
}

TEST_CASE_FIXTURE(GroundsFixture, "A change that the time of the file does not tell of is found before it is written")
{
	Lift(10, 1);
	REQUIRE(Editor->SaveGrounds());
	const auto time = std::filesystem::last_write_time(File);
	const uintmax_t size = std::filesystem::file_size(File);
	// The same with another number: where the entity stands.
	const Ground other = Now()->WithOrigin({5, 5});
	REQUIRE(SaveGroundFile(File, other));
	std::filesystem::last_write_time(File, time);
	REQUIRE_EQ(std::filesystem::file_size(File), size);

	AssetDatabase& assets = Editor->Assets();
	CHECK_FALSE(assets.FollowFile(Id, true));
	Lift(20, 1); // Who only wants to know quickly believes the time.
	CHECK_EQ(Now()->Origin(), ivec2(128, 64));
	REQUIRE(Editor->SaveGrounds());
	const Result<Ground> there = LoadGroundFile(File);
	REQUIRE(there);
	CHECK(*there == other);
	CHECK_EQ(Now()->Origin(), ivec2(5, 5));
}

TEST_CASE_FIXTURE(GroundsFixture, "A terrain whose file cannot be written is not changed")
{
	const auto failure = [&]
	{
		const Result<Json> result = Editor->Run("Test.Lift", Json::MakeObject({{"Ground", Id.ToText()}}));
		return result ? "no error" : result.GetError().Describe();
	};
	Protect(true);
	CHECK_NE(failure().find("write-protected"), std::string::npos);
	CHECK_EQ(At(0), 5);
	Protect(false);
	CHECK_EQ(failure(), "no error");

	// Protected between the change and its writing: nothing is lost, and nobody quits over it unasked.
	Lift(20, 1);
	Protect(true);
	const bool isStopped = !Editor->SaveGrounds();
	if (isStopped) // Not where a file can be replaced though it is protected.
	{
		CHECK_FALSE(Editor->Run("Editor.Quit"));
		CHECK_FALSE(Editor->Run("File.Delete", Json::MakeObject({{"Paths", *ReadJson(R"(["Terrains"])")}})));
		CHECK_EQ(At(20), 6);
	}
	Protect(false);
	REQUIRE(Editor->SaveGrounds());
	CHECK_EQ(AtInFile(20), 6);
}

TEST_CASE_FIXTURE(GroundsFixture, "Changes that cannot be written yet outlast what replaces the terrain")
{
	const Result<AssetId> other = Editor->Assets().Create("Terrains/Plain.terrain", PackGround(Ground({2, 1}, 100)));
	REQUIRE(other.IsOk());
	const auto pair = [&] { return Json::MakeObject({{"Asset", Id.ToText()}, {"By", other->ToText()}}); };
	const auto set = [&](const Json& all) // What undoing does as well: it asks nobody.
	{ Run("Project.Set", WriteJson(Json::MakeObject({{"Values", Json::MakeObject({{"Replacements", all}})}}))); };
	Lift(20, 1);
	Protect(true);
	if (!Editor->SaveGrounds()) // Not where a file can be replaced though it is protected.
	{
		const Result<Json> refused = Editor->Run(
			"Asset.Replace", Json::MakeObject({{"Assets", Json::MakeArray({Id.ToText()})}, {"By", other->ToText()}}));
		REQUIRE_FALSE(refused.IsOk());
		CHECK_NE(refused.GetError().Describe().find("Hills.terrain"), std::string::npos);
		CHECK(Editor->Project()->Replacements.empty());
	}
	CHECK_EQ(At(20), 6);
	set(Json::MakeArray({pair()}));
	CHECK_EQ(At(20), 100);
	set(Json::MakeArray());
	CHECK_EQ(At(20), 6);
	// What comes back to that is still not what is in the file.
	Protect(false);
	Lift(21, 1);
	Protect(true);
	Run("Edit.Undo");
	CHECK_EQ(At(21), 5);
	set(Json::MakeArray({pair()}));
	Protect(false);
	REQUIRE(Editor->SaveGrounds());
	CHECK_EQ(AtInFile(20), 6);
	set(Json::MakeArray());
	Lift(20, 1);
	Lift(21, 1);
	Lift(20, -1);
	REQUIRE(Editor->SaveGrounds());
	CHECK_EQ(AtInFile(20), 6);
	CHECK_EQ(AtInFile(21), 6);
}

TEST_CASE_FIXTURE(
	GroundsFixture, "Whether somebody else has saved a terrain is asked of its file, also while it is replaced")
{
	const Result<AssetId> other = Editor->Assets().Create("Terrains/Plain.terrain", PackGround(Ground({2, 1}, 100)));
	REQUIRE(other.IsOk());
	const std::filesystem::path plain = *Editor->Assets().FileToChange(*other);
	const auto replaceBy = [&](const Json& all)
	{ Run("Project.Set", WriteJson(Json::MakeObject({{"Values", Json::MakeObject({{"Replacements", all}})}}))); };
	Lift(20, 1);
	Protect(true);
	static_cast<void>(Editor->SaveGrounds()); // Which fails, unless a file can be replaced though it is protected.
	replaceBy(Json::MakeArray({Json::MakeObject({{"Asset", Id.ToText()}, {"By", other->ToText()}})}));
	CHECK_EQ(At(20), 100);
	SUBCASE("What replaces it is changed")
	{
		REQUIRE(WriteFile(plain, PackGround(Ground({2, 1}, 50))).IsOk());
		Editor->Assets().Refresh();
		CHECK_EQ(At(20), 50);
		Protect(false);
		REQUIRE(Editor->SaveGrounds());
		CHECK_EQ(AtInFile(20), 6);
		CHECK_EQ(At(20), 50);
		replaceBy(Json::MakeArray());
		CHECK_EQ(At(20), 6);
	}
	SUBCASE("What replaces it is gone")
	{
		std::filesystem::remove(plain);
		Editor->Assets().Refresh();
		CHECK_EQ(At(20), 5); // From its file, until the keeper of what is not in that looks again.
		Protect(false);
		REQUIRE(Editor->SaveGrounds());
		CHECK_EQ(AtInFile(20), 6);
		CHECK_EQ(At(20), 6);
	}
	SUBCASE("It is changed itself")
	{
		Protect(false);
		REQUIRE(WriteFile(File, PackGround(Ground({2, 1}, 70))).IsOk());
		REQUIRE(Editor->SaveGrounds());
		CHECK_EQ(AtInFile(20), 70);
		replaceBy(Json::MakeArray());
		CHECK_EQ(At(20), 70);
	}
}

TEST_CASE("The history forgets the oldest steps when terrains take too much memory")
{
	History history;
	const auto big = [](float height)
	{
		return std::make_shared<const Ground>(Ground(ivec2(8)).WithHeights(
			ivec2(0), ivec2(8 * 128), [&](ivec2 corner, float) { return height + static_cast<float>(corner.x); }));
	};
	std::shared_ptr<const Ground> last = big(0);
	const size_t each = last->BytesBeside(*big(1));
	const size_t fits = History::MostBytes / each;
	const size_t made = fits + 5;
	REQUIRE_GT(fits, 10);
	for (size_t i = 0; i < made; i++)
	{
		std::shared_ptr<const Ground> next = big(static_cast<float>(i + 1));
		ChangeList changes;
		changes.Add(TerrainChanged{{1}, last, next});
		history.Add("Lift", std::move(changes));
		last = std::move(next);
	}
	CHECK_EQ(history.Steps().size(), fits);
	CHECK_EQ(history.Position(), fits);
	CHECK(history.CanUndo());
}

} // namespace Engine::Editor
