// What the projects in tests/Projects look like while they are played.
#include "Editor/ProjectFixture.h"
#include "Editor/Window/ViewportPicture.h"
#include "Engine/Core/Base64.h"
#include "Engine/Core/Image.h"
#include "Render/ReferenceImage.h"

using namespace Engine;
using namespace Engine::Editor;

TEST_SUITE_BEGIN("Projects");

namespace
{

Image PictureOf(ProjectFixture& stage)
{
	const Json answer = stage.Run("Render.Screenshot", R"({"Width": 640, "Height": 360})");
	const Result<Image> image = DecodePng(*DecodeBase64(answer.Find("Picture")->Find("Data")->AsString()));
	REQUIRE(image.IsOk());
	return *image;
}

} // namespace

TEST_CASE("A game of scripts alone")
{
	ProjectFixture stage("Lanterns");
	stage.Start();
	stage.Step(200);
	stage.Hold({"D", "S"});
	stage.Step(30);
	CHECK_EQ(Tests::CheckAgainstReference("ProjectLanterns", PictureOf(stage)), "");
}

TEST_CASE("A room with everything there is")
{
	ProjectFixture stage("Features");
	stage.Start();
	stage.Step(50);
	stage.ExpectNoProblems();
	const Image picture = PictureOf(stage);
	if ((*stage.Editor->Card())->Adapter().RayTracing) // Else no light bounces in it.
		CHECK_EQ(Tests::CheckAgainstReference("ProjectFeatures", picture), "");
}

TEST_CASE("The viewport draws what the project asks of the graphics card")
{
	ProjectFixture stage("Features");
	if (!(*stage.Editor->Card())->Adapter().RayTracing)
		return;
	Ui::ViewportPicture picture;
	const auto draw = [&]
	{
		REQUIRE(picture.Prepare(*stage.Editor, {160, 90}));
		const World& world = stage.Editor->Shown();
		picture.View.Eye = CameraOf(world, FindCamera(world), (*stage.Editor->Renderer())->Animations());
		nvrhi::IDevice* const device = (*stage.Editor->Card())->Nvrhi();
		const nvrhi::CommandListHandle commands = device->createCommandList();
		commands->open();
		picture.Draw(*stage.Editor, commands, nullptr);
		commands->close();
		device->executeCommandList(commands);
		device->waitForIdle();
		return picture.LastCost().Statistics.RayShadows;
	};
	CHECK_GT(draw(), 0);
	CHECK(stage.Editor->HasRayShadows());
	stage.Run("Project.Set", R"({"Values": {"Graphics.RayTracedShadows": false}})");
	CHECK_EQ(draw(), 0);
	CHECK_FALSE(stage.Editor->HasRayShadows());
}

TEST_CASE("A card that traces no rays is asked for none, whatever the project says")
{
	const auto set = [](const char* value)
	{
#ifdef _WIN32
		_putenv_s("ENGINE_RAYS", value);
#else
		*value ? setenv("ENGINE_RAYS", value, 1) : unsetenv("ENGINE_RAYS");
#endif
	};
	set("0");
	ProjectFixture stage("Features");
	const bool hasRays = (*stage.Editor->Card())->Adapter().RayTracing;
	set("");
	CHECK_FALSE(hasRays);
	CHECK(stage.Editor->Graphics().RayTracedShadows);
	CHECK_FALSE(stage.Editor->HasRayShadows()); // So of lights that is edited which counts now.
}

TEST_SUITE_END();
