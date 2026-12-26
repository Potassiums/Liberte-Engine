#pragma once
// A mesh with fewer corners, for a picture that is too small to show them all. Any thread may make one.
#include "Engine/Assets/Mesh.h"

#include <memory>

namespace Engine::Editor::Ui
{

// Corners that are close to each other become one, or a few in one place where they face different ways or lie in
// different places of a texture. The same mesh if it has no more than so many, or if it would not look like itself any
// more: of many small pieces, such as leaves, nothing can be left out this way.
std::shared_ptr<const Mesh> Thinned(std::shared_ptr<const Mesh> mesh, size_t mostCorners);

} // namespace Engine::Editor::Ui
