#include "Editor/WindowFixture.h"
#include "Engine/Assets/Texture.h"
#include "Engine/Core/Image.h"

using namespace Engine;
using namespace Engine::Editor;

namespace
{

// A picture of 32 x 16 pixels in Details: a figure at the left, a smaller one at the right, nothing around them.
struct CutterFixture : WindowFixture
{
	CutterFixture()
	{
		MakeProject();
		Image image(32, 16);
		const auto fill = [&](uint32_t left, uint32_t top, uint32_t width, uint32_t height)
		{
			for (uint32_t y = top; y < top + height; y++)
				for (uint32_t x = left; x < left + width; x++)
					std::fill_n(image.At(x, y), 4, uint8_t(255));
		};
		fill(2, 2, 6, 12);
		fill(20, 6, 8, 4);
		REQUIRE(SavePng(Folder / "Courtyard/Figures.png", image).IsOk());
		Run("Asset.Refresh");
		Id = Editor->Assets().FindFile("Figures.png")->Id;
		Shared().SelectedAssets = {Id};
		Shared().IsAssetInDetails = true;
		Rest();
	}
	const SpriteSheet& Sheet() { return (*Editor->Assets().Load<Texture>(Id))->Settings.Sheet; }
	ImVec2 At(float x, float y) // A pixel's upper left corner. The picture is in the middle, as large as it fits.
	{
		const ImRect view = Item("Details/sheet").Place;
		const float zoom = ZoomOf(view), left = std::floor(view.GetCenter().x) - 16 * zoom;
		return {left + x * zoom, view.Min.y + y * zoom};
	}
	static float ZoomOf(const ImRect& view)
	{
		float zoom = 1;
		for (const float step : {2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 8.0f, 10.0f, 12.0f, 16.0f, 20.0f})
			if (step <= std::min(view.GetWidth() / 32, view.GetHeight() / 16))
				zoom = step;
		return zoom;
	}
	size_t StepsDone() const { return Editor->GetHistory().Position(); }

	AssetId Id;
};

} // namespace

TEST_SUITE_BEGIN("SheetCutter");

TEST_CASE_FIXTURE(CutterFixture, "A picture is whole, cut evenly, or into frames that are found by themselves")
{
	CHECK(Sheet().Frames.empty());
	Click("Details/Grid");
	Rest();
	CHECK(Sheet().CellSize == vec2(16)); // A strip has squares.
	CHECK(Sheet().Frames.empty());
	Click("Details/Free");
	Rest();
	REQUIRE_EQ(Sheet().Frames.size(), 2); // The cells, with the numbers they had.
	CHECK(Sheet().Frames[1].At == vec2(16, 0));
	CHECK(Sheet().Frames[1].Size == vec2(16));
	Click("Details/##by gaps");
	Rest();
	REQUIRE_EQ(Sheet().Frames.size(), 2);
	CHECK(Sheet().Frames[0].At == vec2(2, 2));
	CHECK(Sheet().Frames[0].Size == vec2(6, 12));
	CHECK(Sheet().Frames[1].At == vec2(20, 6));
	Click("Details/Single");
	Rest();
	CHECK(Sheet().Frames.empty());
	CHECK(Sheet().CellSize == vec2(0));
	// From there the frames are looked for at once.
	Click("Details/Free");
	Rest();
	REQUIRE_EQ(Sheet().Frames.size(), 2);
	CHECK(Sheet().Frames[1].Size == vec2(8, 4));
	for (int i = 0; i < 5; i++)
		Run("Edit.Undo");
	Rest();
	CHECK(Sheet().Frames.empty());
	CHECK(Sheet().CellSize == vec2(0));
}

TEST_CASE_FIXTURE(CutterFixture, "Frames are drawn, moved, pulled at their edges and removed over the picture")
{
	Click("Details/Free");
	Rest();
	size_t steps = StepsDone();
	Drag(At(10, 1), At(17, 9));
	Rest();
	REQUIRE_EQ(Sheet().Frames.size(), 3);
	CHECK(Sheet().Frames[2].At == vec2(10, 1));
	CHECK(Sheet().Frames[2].Size == vec2(7, 8));
	CHECK(Sheet().Frames[2].Pivot == vec2(0.5f));
	CHECK_EQ(StepsDone(), ++steps);

	Drag(At(14, 5), At(15, 7)); // All of it.
	Rest();
	CHECK(Sheet().Frames[2].At == vec2(11, 3));
	CHECK(Sheet().Frames[2].Size == vec2(7, 8));
	Drag(At(18, 11), At(19, 13)); // Its lower right corner.
	Rest();
	CHECK(Sheet().Frames[2].At == vec2(11, 3));
	CHECK(Sheet().Frames[2].Size == vec2(8, 10));
	Drag(At(11, 8), At(9, 8)); // Its left edge.
	Rest();
	CHECK(Sheet().Frames[2].At == vec2(9, 3));
	CHECK(Sheet().Frames[2].Size == vec2(10, 10));
	CHECK_EQ(StepsDone(), steps += 3);

	// It cannot leave the picture, and a click changes nothing.
	Drag(At(12, 8), At(12, 60));
	Rest();
	CHECK(Sheet().Frames[2].At == vec2(9, 6));
	CHECK_EQ(StepsDone(), ++steps);
	ClickAt(At(5, 5));
	CHECK_EQ(StepsDone(), steps);

	// Esc lets go of it as it was.
	MoveTo(At(12, 10));
	Button(true);
	MoveTo(At(14, 4));
	Press(ImGuiKey_Escape);
	Button(false);
	Rest();
	CHECK(Sheet().Frames[2].At == vec2(9, 6));
	CHECK_EQ(StepsDone(), steps);
}

TEST_CASE_FIXTURE(CutterFixture, "Del removes the frame that was clicked, and nothing of the scene")
{
	Shared().Select({*EntityId::Parse(Create("Crate"))}); // It is still selected while a file is looked at.
	Rest();
	Shared().IsAssetInDetails = true;
	Rest();
	Click("Details/Free");
	Rest();
	ClickAt(At(4, 5));
	Press(ImGuiKey_Delete);
	Rest();
	REQUIRE_EQ(Sheet().Frames.size(), 1);
	CHECK(Sheet().Frames[0].At == vec2(20, 6));
	CHECK_EQ(Tree(), "Crate");
	Press(ImGuiKey_Delete); // Nothing is chosen now.
	CHECK_EQ(Sheet().Frames.size(), 1);
	CHECK_EQ(Tree(), "Crate");
	ClickAt(At(24, 8));
	Click("Details/##remove frame");
	Rest();
	CHECK(Sheet().Frames.empty());
}

TEST_SUITE_END();
