#pragma once
// Emojis in the editor's own text boxes: a second source of glyphs for a font of Dear ImGui, for what that has none of.
struct ImFontLoader;

namespace Engine::Editor::Ui
{

const ImFontLoader* EmojiFontLoader();

} // namespace Engine::Editor::Ui
