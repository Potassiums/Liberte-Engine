#pragma once
// Rooms of boxes that both the engine and the path tracer can look at, and what is read off a picture to compare them.
#include "Engine/Render/RenderScene.h"
#include "Render/PathTracer.h"
#include "Render/Stage.h"

namespace Tests
{

PostProcessing Plain(); // Only what a surface sends back.
// Of a picture that shows only that, what it says about light.
vec3 LightAt(const Image& image, uint32_t x, uint32_t y);
int LargestDifference(const Image& a, const Image& b); // Of any channel of any pixel.
void SaveOutput(
	const std::string& name, const Image& image); // To tests/Output/<build>, for whoever wants to look at it.

// Builds what the path tracer looks at out of the engine's own things.
void Build(Stage& stage, const TracedRoom& room);
// Where the stage's eye looks in the middle of these pixels.
std::vector<vec3> DirectionsOf(const Stage& stage, uvec2 size, const std::vector<uvec2>& pixels);

} // namespace Tests
