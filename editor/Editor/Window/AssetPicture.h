#pragma once
// How a small picture of an asset is shown, in place of the icon of its kind. AssetPictures makes them.
#include "Editor/Window/Icons.h"
#include "Engine/Math/Math.h"

#include <imgui.h>

namespace Engine::Editor::Ui
{

struct PreviewAngles
{
	float Yaw = 35, Pitch = -22; // Degrees, starting at the same angle as the thumbnail.
	bool operator==(const PreviewAngles&) const = default;
};

struct AssetPicture
{
	ImTextureID Texture = ImTextureID_Invalid; // None: there is only its icon.
	vec2 Shape{1.0f};                          // Its sides, of which the longer one is 1.
	bool HasGround = false;                    // What is at its edges can go on, so it fills a place of any shape.
	explicit operator bool() const { return Texture != ImTextureID_Invalid; }
};

// Into the middle of a place, as large as it goes.
void DrawAssetPicture(ImDrawList* list, const AssetPicture& picture, ImVec2 low, ImVec2 high, float radius,
	ImDrawFlags corners = ImDrawFlags_RoundAll, float opacity = 1);
// In the place of an icon, or that icon if there is none. A little larger than one, because icons have a margin.
void DrawAssetSign(ImDrawList* list, const AssetPicture& picture, Icon icon, ImVec2 at, float size, ImU32 color);

} // namespace Engine::Editor::Ui
