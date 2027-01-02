#pragma once
// Clouds over wide ground, without anything that would change the light on its way to the picture, and what can be read
// off such pictures.
#include "Engine/Sky/Atmosphere.h"
#include "Render/Stage.h"

namespace Tests
{

class Outside
{
public:
	Outside();

	Image Draw(const Atmosphere& atmosphere, uvec2 size = {320, 180});
	// Without an atmosphere, or with the one from before.
	Image DrawAsItIs(uvec2 size = {320, 180}) { return On.Picture(size); }
	void Look(vec3 from, float up, float turn = 0, float fieldOfView = 65);

	Stage On;
};

// From 0 to 1.
double Bright(const Image& image, uint32_t x, uint32_t y);
double Average(const Image& image);
// How far two pictures are apart on average, of 255.
double Apart(const Image& a, const Image& b);
// The share of pixels that are not as they are in the other one.
double ShareThatDiffers(const Image& a, const Image& b, double by);

// Close by the shading of a cloud changes little by little, so a line across it that is only a few pixels wide is a
// fault, and a dot or a sudden step as well.
struct CalmPlaces
{
	int All = 0;
	int Uneven = 0;
};
CalmPlaces FindUneven(const Image& image);
// Pixels unlike all that is around them, where that is everywhere the same.
int CountHoles(const Image& image);

} // namespace Tests
