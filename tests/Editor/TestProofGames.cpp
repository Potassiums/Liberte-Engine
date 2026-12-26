// The games in tests/Proof: made with nothing but the tools, exported, and played from the beginning to the end.
#include "Editor/Agent.h"

using namespace Engine;
using namespace Engine::Editor;

namespace
{

// The same steps give the same game, and the same keys the same story, in another program than the one in which they
// were written down.
void Check(const std::string& name)
{
	ProofGame game(name);
	const std::string program = game.Export(game.Temporary / "Game");
	CHECK_EQ(game.Play(program), game.Expected());
}

} // namespace

// Each is a suite of its own, so that they are played side by side: with a sanitizer one alone takes minutes.
TEST_CASE("Falling blocks are stacked, cleared and lost, and begin again" * doctest::test_suite("ProofBlocks"))
{
	Check("Blocks");
}

TEST_CASE("A figure pushes, climbs and jumps its way to the light" * doctest::test_suite("ProofIslands"))
{
	Check("Islands");
}

TEST_CASE("A fox gathers all acorns on its way home" * doctest::test_suite("ProofAcorns"))
{
	Check("Acorns");
}
