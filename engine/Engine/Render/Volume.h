#pragma once
// Boxes in which a scene looks different: other fog, another exposure, another sun. What counts depends on where the
// camera is, so LookFrom (RenderScene.h) works it out for each picture.
#include "Engine/Math/Math.h"
#include "Engine/Reflect/Type.h"

namespace Engine
{

struct Volume
{
	bool IsEverywhere = false;
	vec3 Size{10.0f};
	float BlendDistance = 1;
	int Priority = 0;

	bool operator==(const Volume&) const = default;
};
void Describe(StructBuilder<Volume>& type);

// How much of a volume there is at a place: 1 inside, and 0 from BlendDistance outside its box on. 1 if it is
// everywhere.
float ShareAt(const Volume& volume, const mat4& worldFromLocal, vec3 place);

} // namespace Engine
