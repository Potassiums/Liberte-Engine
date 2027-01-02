#pragma once
// A sheet of frames as one looks at it closely: moved, zoomed, with the lines by which it is cut. What a click on it
// does is the business of whoever shows it.
#include "Editor/View/SceneShapes.h"
#include "Editor/Window/CanvasLook.h"
#include "Editor/Window/Tiles/SheetPictures.h"
#include "Editor/Window/Workspace.h"

#include <optional>

namespace Engine::Editor::Ui
{

class SheetView
{
public:
	// All of it until End, whether it has a picture or not. In between more can be drawn over it. The wheel zooms, and
	// the middle or the right button moves it. `cuts`: how it would be cut, instead of how it is.
	void Begin(Workspace& workspace, AssetId texture, ImVec2 size, const SpriteSheet* cuts = nullptr,
		std::optional<ImTextureID> preview = {});
	void End();
	void FrameAll() { m_IsFramed = false; }

	const SheetShape& Shape() const { return m_Shape; } // Good from Begin until its End.
	ImVec2 ToScreen(vec2 pixel) const { return m_Paper.ToScreen(pixel.x, pixel.y); }
	vec2 ToPixels(ImVec2 screen) const // Of the picture, also beside it.
	{
		const ImVec2 at = m_Paper.ToPaper(screen);
		return {at.x, at.y};
	}
	float Zoom() const { return m_Paper.Unit; } // Pixels of the screen for each of the picture's.
	bool IsUnderMouse() const { return m_IsHovered; }
	bool IsPressed() const { return m_IsPressed; } // The left button has just gone down on it.
	std::optional<int> FrameAt(vec2 pixel) const;

private:
	void Frame(vec2 room);
	void KeepInside(vec2 room);
	void DrawPicture(Workspace& workspace, AssetId texture, std::optional<ImTextureID> preview);
	void DrawCuts(ImDrawList* list) const;

	Paper m_Paper;
	AssetId m_Texture;
	uvec2 m_Size{0}; // Of the picture, when it was framed.
	bool m_IsFramed = false;
	bool m_IsHovered = false, m_IsPressed = false;
	SheetShape m_Shape;
	uint64_t m_Revision = 0; // Of the assets, when the shape was asked for.
	bool m_IsTried = false;  // It is cut as somebody tries it, and not as it is.
};

} // namespace Engine::Editor::Ui
