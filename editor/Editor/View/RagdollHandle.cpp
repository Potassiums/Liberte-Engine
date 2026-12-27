#include "Editor/View/RagdollHandle.h"

#include "Engine/Reflect/Value.h"

#include <algorithm>
#include <cmath>

namespace Engine::Editor
{

namespace
{

// To a hundredth of a millimetre, so that no 0.0799999 stands in the file.
float Rounded(float metres)
{
	return std::round(metres * 1e5f) / 1e5f + 0.0f;
}
float RoundedSize(float metres)
{
	return Rounded(std::clamp(metres, 0.001f, 1000.0f)); // What a part can be.
}

} // namespace

std::optional<RagdollHandle> RagdollHandle::Of(const World& world, AssetView& assets, AnimationPlayer& animations,
	EntityId figure, const std::string& joint, bool isBend)
{
	const Entity entity = world.Find(figure);
	if (entity == Entity::None) // It is only in the game that is played.
		return {};
	const Result<RagdollFigure> found = FindRagdollFigure(world, assets, animations, entity);
	const int number = found ? found->Shape->Find(joint) : -1;
	if (number < 0)
		return {};
	const auto part = static_cast<size_t>(number);
	const RagdollPart& shape = found->Shape->Parts[part];
	if (isBend && shape.Parent < 0)
		return {};
	return RagdollHandle{.Figure = figure,
		.Joint = joint,
		.IsBend = isBend,
		.Before = ValuesOf(shape),
		.Stand = found->Stands[isBend ? static_cast<size_t>(shape.Parent) : part],
		.At = isBend ? found->Stands[part].Position : found->PlaceOf(part).Position};
}

GizmoThing RagdollHandle::Thing() const
{
	return {Figure, {.Position = At, .Rotation = Stand.Rotation * (IsBend ? Before.Towards : Before.Rotation)},
		Stand.Rotation};
}

Json RagdollHandle::Pulled(GizmoTool tool, const Placement& place, const GizmoChange& change) const
{
	const quat back = glm::inverse(Stand.Rotation);
	if (IsBend)
		return Json::MakeObject({{"Towards", ToJson(glm::normalize(back * place.Rotation))}});
	switch (tool)
	{
	case GizmoTool::Move:
	{
		const vec3 at = back * (place.Position - Stand.Position) / Stand.Scale;
		return Json::MakeObject({{"Position", ToJson(vec3(Rounded(at.x), Rounded(at.y), Rounded(at.z)))}});
	}
	case GizmoTool::Rotate:
		return Json::MakeObject({{"Rotation", ToJson(glm::normalize(back * place.Rotation))}});
	case GizmoTool::Scale:
	{
		const vec3 by = glm::abs(change.Scale);
		if (Before.Shape == RagdollPartShape::Box)
			return Json::MakeObject(
				{{"Size", ToJson(vec3(RoundedSize(Before.Size.x * by.x), RoundedSize(Before.Size.y * by.y),
							  RoundedSize(Before.Size.z * by.z)))}});
		// Round it stays, whichever of the two ways across is pulled.
		return Json::MakeObject({{"Radius", RoundedSize(Before.Radius * (by.x != 1 ? by.x : by.z))},
			{"Height", RoundedSize(Before.Height * by.y)}});
	}
	case GizmoTool::Select:
		break;
	}
	return Json::MakeObject();
}

} // namespace Engine::Editor
