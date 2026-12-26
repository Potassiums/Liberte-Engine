#include "Editor/Window/AssetPicture.h"

#include "Editor/Window/Theme.h"

#include <algorithm>
#include <cmath>

namespace Engine::Editor::Ui
{

void DrawAssetPicture(ImDrawList* list, const AssetPicture& picture, ImVec2 low, ImVec2 high, float radius,
	ImDrawFlags corners, float opacity)
{
	const vec2 place(high.x - low.x, high.y - low.y);
	if (!picture || place.x <= 0 || place.y <= 0)
		return;
	const ImU32 tint = Fade(IM_COL32_WHITE, opacity);
	if (picture.HasGround)
	{
		// Beyond its edges the card repeats the outermost pixels.
		const vec2 more = (place / std::min(place.x, place.y) - 1.0f) / 2.0f;
		list->AddImageRounded(
			picture.Texture, low, high, {-more.x, -more.y}, {1 + more.x, 1 + more.y}, tint, radius, corners);
		return;
	}
	const vec2 size =
		glm::max(glm::round(picture.Shape * std::min(place.x / picture.Shape.x, place.y / picture.Shape.y)), vec2(1));
	const vec2 at = vec2(low.x, low.y) + glm::floor((place - size) / 2.0f);
	const bool reachesCorners = place.x - size.x < radius && place.y - size.y < radius;
	list->AddImageRounded(picture.Texture, {at.x, at.y}, {at.x + size.x, at.y + size.y}, {0, 0}, {1, 1}, tint, radius,
		reachesCorners ? corners : ImDrawFlags_RoundNone);
}

void DrawAssetSign(ImDrawList* list, const AssetPicture& picture, Icon icon, ImVec2 at, float size, ImU32 color)
{
	if (!picture)
	{
		DrawIcon(list, icon, at, size, color);
		return;
	}
	const float more = Pixels(1), opacity = float(color >> IM_COL32_A_SHIFT & 0xff) / 255;
	AssetPicture shown = picture;
	shown.Shape = glm::max(shown.Shape, vec2(0.25f)); // A row of many tiles would be nothing but a line.
	DrawAssetPicture(list, shown, {at.x - more, at.y - more}, {at.x + size + more, at.y + size + more}, Pixels(2),
		ImDrawFlags_RoundAll, opacity);
}

} // namespace Engine::Editor::Ui
