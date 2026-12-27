#pragma once
// What can be done with a GlobalIllumination, below its values: around the whole scene with it, and into a file.
#include "Editor/Window/Workspace.h"

namespace Engine::Editor::Ui
{

// `later`: runs something after everything has been drawn, because commands move components.
void DrawBounceButtons(Workspace& workspace, EntityId box, const std::function<void(std::function<void()> run)>& later);

} // namespace Engine::Editor::Ui
