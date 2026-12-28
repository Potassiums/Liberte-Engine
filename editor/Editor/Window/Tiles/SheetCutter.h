#pragma once
// How a picture is cut into frames, over the picture itself: not at all, evenly, or each frame by hand, and the clips
// that are made of them. In Details of a texture, above its values.
#include "Editor/Window/Tiles/ClipMaker.h"
#include "Editor/Window/Tiles/SheetView.h"

namespace Engine::Editor::Ui
{

class SheetCutter
{
public:
	static bool Fits(Workspace& workspace, AssetId texture); // It has a picture that can be shown.
	// `height`: of the picture with what is above it. Returns how high all of it is.
	float Draw(Workspace& workspace, AssetId texture, float height);

private:
	enum class Way // In the order in which they are to choose from.
	{
		Whole,
		Even,
		Free
	};
	// What of a frame the mouse has hold of: its edges, which can be two of them, or all of it.
	enum Grip : uint8_t
	{
		Nothing = 0,
		Left = 1,
		Right = 2,
		Top = 4,
		Bottom = 8,
		All = 16,
		New = 32
	};

	static Way WayOf(const SpriteSheet& sheet);
	void Choose(Workspace& workspace, Way way);
	void CutByGaps(Workspace& workspace);
	void Write(Workspace& workspace, const std::vector<SpriteFrame>& frames, const char* label);

	uint8_t GripAt(ImVec2 mouse) const;
	void Cut(Workspace& workspace); // What the mouse and the keys do to the frames.
	void Pull(ImVec2 mouse);
	void DrawFrames() const;

	SheetView m_View;
	ClipMaker m_Clips;
	bool m_ShowsClips = false;
	AssetId m_Texture;
	std::optional<size_t> m_Chosen;
	uint8_t m_Grip = Nothing;
	ImVec2 m_PressedAt;
	SpriteFrame m_Before;               // The frame that is held, as it was.
	std::optional<SpriteSheet> m_Tried; // While something is dragged. A picture is read anew only when that is done.
};

} // namespace Engine::Editor::Ui
