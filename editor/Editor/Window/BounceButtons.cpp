#include "Editor/Window/BounceButtons.h"

#include "Editor/Window/Widgets.h"

#include <imgui_internal.h>

#include <cmath>
#include <format>

namespace Engine::Editor::Ui
{

void DrawBounceButtons(Workspace& workspace, EntityId box, const std::function<void(std::function<void()> run)>& later)
{
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	const float left = window->InnerRect.Min.x + Pixels(8), gap = Pixels(4),
				right = window->InnerRect.Max.x - Pixels(8), each = std::floor((right - left - gap) / 2),
				top = ImGui::GetCursorScreenPos().y + Pixels(6);
	const std::optional<float> share = workspace.Edited.Baking().ShareOf(box);
	ImGui::PushID("bounce");
	ImGui::SetCursorScreenPos({left, top});
	if (Button("Fit to Scene", Icon::Frame, {.IsFlat = false, .Width = each},
			"Fits the box around the whole scene, including the ground"))
		later([&workspace, box]
			{ workspace.Run("GlobalIllumination.Fit", Json::MakeObject({{"Entity", box.ToText()}})); });
	ImGui::SetCursorScreenPos({left + each + gap, top});
	if (share)
	{
		if (Button(std::format("Stop ({:.0f} %)###bake", std::floor(*share * 100)).c_str(), Icon::Stop,
				{.IsFlat = false, .Width = each}))
			later(
				[&workspace, box]
				{
					workspace.Run("GlobalIllumination.StopBaking",
						Json::MakeObject({{"Entities", Json::MakeArray({box.ToText()})}}));
				});
	}
	else if (Button("Bake###bake", Icon::Bounce, {.IsFlat = false, .Width = each},
				 "Bakes the light into a file, for graphics cards without ray tracing"))
		later(
			[&workspace, box]
			{
				workspace.Run(
					"GlobalIllumination.Bake", Json::MakeObject({{"Entities", Json::MakeArray({box.ToText()})}}));
			});
	float bottom = top + FieldHeight();
	if (share)
	{
		const float y = bottom + Pixels(5), height = Pixels(4);
		window->DrawList->AddRectFilled({left, y}, {right, y + height}, s_Colors.Well, height / 2);
		window->DrawList->AddRectFilled({left, y},
			{left + std::max(height, (right - left) * std::min(*share, 1.0f)), y + height}, s_Colors.Accent,
			height / 2);
		bottom = y + height;
	}
	ImGui::SetCursorScreenPos({window->InnerRect.Min.x, bottom});
	ImGui::Dummy({1, Pixels(8)});
	ImGui::PopID();
}

} // namespace Engine::Editor::Ui
