#pragma once
// What the example adds to the editor's window besides its panel Buoys: a page on which waves are made, and what buoys
// and waves have in the viewport, in Details and in the Content Browser.
#include "Editor/PluginApi/EditorPlugin.h"

namespace Buoys
{

Engine::Result<void> AddToWindow(Engine::Editor::EditorRegistrar& registrar);

} // namespace Buoys
