#include "Editor/Window/RagdollRows.h"

#include "Editor/Commands/RagdollEdit.h"
#include "Editor/Window/ItemBook.h"

#include <imgui_internal.h>

#include <algorithm>
#include <format>

namespace Engine::Editor::Ui
{

namespace
{

constexpr float RowPoints = 28; // As the rows of PropertyRows.
constexpr const char* s_Note =
	"What it is made of when it falls, and where shots hit it. All of this was found from its joints and meshes. A "
	"click on a part shows what can be changed of it, and its handles in the viewport";

std::string PathOf(const std::string& joint) // In the component.
{
	return std::format("Parts[{}]", joint);
}

const RagdollChange* Find(const Ragdoll& ragdoll, const std::string& joint)
{
	const auto found = std::ranges::find(ragdoll.Parts, joint, &RagdollChange::Joint);
	return found == ragdoll.Parts.end() ? nullptr : &*found;
}

// A row as those of PropertyRows, whose name can be clicked.
struct RowFrame
{
	ImDrawList* List = nullptr;
	float Left = 0, Right = 0, Top = 0, Height = 0, Split = 0;
	bool IsPressed = false, IsHovered = false;

	RowFrame(Workspace& workspace, const std::string& item)
	{
		const ImGuiWindow* window = ImGui::GetCurrentWindow();
		List = window->DrawList;
		Left = window->InnerRect.Min.x;
		Right = window->InnerRect.Max.x;
		Top = ImGui::GetCursorScreenPos().y;
		Height = Pixels(RowPoints);
		Split = std::floor(Left + (Right - Left) * workspace.Settings().NamesWidth);
		ImGui::SetCursorScreenPos({Left, Top});
		IsPressed = ImGui::InvisibleButton("row", {std::max(1.0f, Right - Pixels(24) - Left), Height});
		NameItem(ImGui::GetItemID(), item.c_str());
		IsHovered = ImGui::IsItemHovered();
	}
	void DrawBack(bool isChanged) const
	{
		if (IsHovered)
			List->AddRectFilled({Left, Top}, {Right, Top + Height}, s_Colors.Hover);
		List->AddRectFilled({Left, Top + Height - 1}, {Right, Top + Height}, s_Colors.Line);
		if (isChanged)
			List->AddRectFilled({Left, Top}, {Left + Pixels(2), Top + Height - 1}, s_Colors.Accent);
	}
	bool ButtonAtEnd(const std::string& id, Icon icon, std::string_view hint) const
	{
		ImGui::SetCursorScreenPos({Right - Pixels(24), Top + std::floor((Height - FieldHeight()) / 2)});
		return Button(id.c_str(), icon, {.Width = Pixels(22), .IconSize = 13, .IconColor = s_Colors.Dim}, hint);
	}
	void End() const
	{
		ImGui::SetCursorScreenPos({Left, Top});
		ImGui::Dummy({1, Height});
	}
};

// Changes parts of one character. It is kept by what is carried out later.
struct PartCommands
{
	Workspace* Shared = nullptr;
	EntityId Id;

	void Run(const char* command, const std::string& joint, const char* name, Json values) const
	{
		Json arguments =
			Json::MakeObject({{"Entity", Id.ToText()}, {"Joint", joint}, {"BothSides", Shared->ChangesBothSides}});
		if (name)
			arguments.Set(name, std::move(values));
		Shared->Run(command, arguments, {.MergeKey = Shared->DragKey()});
	}
};

} // namespace

struct RagdollRows::Shown
{
	Workspace& Shared;
	PartCommands Commands;
	const PropertySource& Component;
	const Ragdoll& Own;
	const RagdollFigure& Figure;
	std::string Chosen; // Its joint. Empty: none.

	// As it was found; of a copy of a prefab as it is there, if it is other here.
	void TakeBack(const std::string& joint, PropertyRows& rows) const
	{
		if (IsOwnOfCopy(joint))
			rows.Later([run = Component.Copy->Run, path = PathOf(joint)] { run("Prefab.Revert", path); });
		else
			rows.Later(
				[commands = Commands, joint]
				{
					commands.Run("Ragdoll.ResetPart", joint, nullptr, {});
					commands.Shared->EndDrag();
				});
	}
	bool IsOwnOfCopy(const std::string& joint) const { return Component.Copy && Component.Copy->Has(PathOf(joint)); }
};

size_t RagdollRows::CountChanged(const PropertySource& component)
{
	if (component.Copy)
		return static_cast<size_t>(std::ranges::count_if(
			component.Copy->Own, [](const std::string& path) { return path.starts_with("Parts"); }));
	return static_cast<const Ragdoll*>(component.Values.back())->Parts.size();
}

size_t RagdollRows::Draw(Workspace& workspace, const std::vector<EntityId>& entities, const PropertySource& component,
	PropertyRows& rows, const PropertyRows::Filter& filter, bool isShown)
{
	const bool isFiltered = !filter.Words.empty() || filter.HasOnlyChanged;
	const auto drawHead = [&](const std::string& remark)
	{ return FoldingRow("ragdoll parts", "Parts", remark, s_Note, m_IsFolded); };
	if (entities.size() != 1)
	{
		if (isShown && !isFiltered)
			drawHead("of several characters");
		return 0;
	}
	const World& world = workspace.Edited.Shown();
	const Result<RagdollFigure> figure =
		FindRagdollFigure(world, workspace.Edited.Assets(), workspace.Edited.Animations(), world.Find(entities[0]));
	if (!figure)
	{
		if (isShown && !isFiltered && drawHead("none"))
		{
			ImGui::Dummy({1, Pixels(4)});
			ImGui::SetCursorPosX(Pixels(20));
			DrawWords(std::format("It cannot fall: {}.", figure.GetError().Message), s_Colors.Dim,
				ImGui::GetContentRegionAvail().x - Pixels(10));
			ImGui::Dummy({1, Pixels(6)});
		}
		return 0;
	}
	const auto& ragdoll = *static_cast<const Ragdoll*>(component.Values.back());
	const RagdollShape& shape = *figure->Shape;
	const Workspace::RagdollChoice* const choice = workspace.PartInUse();
	const Shown shown{workspace, {&workspace, entities[0]}, component, ragdoll, *figure, choice ? choice->Joint : ""};

	const auto isListed = [&](const std::string& joint)
	{ return HasWords("Ragdoll Parts " + joint, filter.Words) && (!filter.HasOnlyChanged || Find(ragdoll, joint)); };
	std::vector<size_t> parts;
	for (size_t i = 0; i < shape.Parts.size(); i++)
		if (isListed(figure->NameOf(i)))
			parts.push_back(i);
	std::vector<const RagdollChange*> others;
	for (const RagdollChange& change : ragdoll.Parts)
		if (shape.Find(change.Joint) < 0 && isListed(change.Joint))
			others.push_back(&change);
	const size_t listed = parts.size() + others.size();
	if (!isShown || (isFiltered && listed == 0))
		return listed;

	if (shown.Chosen != m_LastChosen && !shown.Chosen.empty())
		m_IsFolded = false;
	const size_t changed = CountChanged(component);
	const std::string found = std::format("{} found", shape.Parts.size());
	if (!drawHead(changed == 0 ? found : std::format("{}, {} changed", found, changed)) && !isFiltered)
		return listed;
	for (const size_t part : parts)
		DrawPart(shown, part, rows, filter);
	for (const RagdollChange* const change : others)
		DrawOther(shown, *change, rows);
	if (!isFiltered)
		DrawAdding(shown, rows);
	m_LastChosen = shown.Chosen;
	return listed;
}

void RagdollRows::DrawPart(const Shown& shown, size_t part, PropertyRows& rows, const PropertyRows::Filter& filter)
{
	const RagdollShape& shape = *shown.Figure.Shape;
	const std::string& joint = shown.Figure.NameOf(part);
	const RagdollChange* const change = Find(shown.Own, joint);
	const bool isChosen = joint == shown.Chosen, isOwn = shown.IsOwnOfCopy(joint);
	int depth = 0;
	for (int above = shape.Parts[part].Parent; above >= 0; above = shape.Parts[static_cast<size_t>(above)].Parent)
		depth++;

	ImGui::PushID(joint.c_str());
	const RowFrame row(shown.Shared, "part " + joint);
	const ImRect& seen = ImGui::GetCurrentWindow()->InnerRect;
	if (isChosen && joint != m_LastChosen && (row.Top < seen.Min.y || row.Top + 6 * row.Height > seen.Max.y))
		ImGui::SetScrollHereY(0.2f);
	const size_t count = change ? ChangedFields(*change).size() : 0;
	Hint(std::format("{}{}",
		isChosen ? "Click again to be done with it" : "Click to work on it, here and in the viewport",
		count == 0 ? "" : std::format("\n{} of its values are other than found", count)));
	if (row.IsPressed)
		rows.Later([&workspace = shown.Shared, id = shown.Commands.Id, to = isChosen ? std::string() : joint]
			{ workspace.ChoosePart(id, to); });
	if (isChosen)
		DrawSelectedRow(row.List, {row.Left, row.Top}, {row.Right, row.Top + row.Height}, true);
	row.DrawBack(shown.Component.Copy ? isOwn : change != nullptr);
	const float x = row.Left + Pixels(20) + float(std::min(depth, 8)) * Pixels(9), end = row.Right - Pixels(28);
	const RagdollPlace place = shape.Parts[part].Place;
	const std::string what = place == RagdollPlace::Other ? "" : WordsOf(ToJson(place).AsString());
	const float from = std::max(row.Split + Pixels(2), end - TextWidth(what));
	TextIn(row.List, {x, row.Top}, {from - Pixels(6), row.Top + row.Height}, joint,
		isChosen || row.IsHovered ? s_Colors.Bright : s_Colors.Text);
	TextIn(row.List, {from, row.Top}, {end + 1, row.Top + row.Height}, what, s_Colors.Dim);
	if ((change || isOwn) && row.ButtonAtEnd("##reset part " + joint, Icon::Reset,
								 isOwn ? "Back to how the prefab has this part" : "Back to how this part was found"))
		shown.TakeBack(joint, rows);
	row.End();
	if (isChosen)
	{
		DrawHandles(shown, part);
		const RagdollPartValues now = ValuesOf(shape.Parts[part]);
		PropertySource source{.Name = "Ragdoll part " + joint,
			.What = &TypeOf<RagdollPartValues>(),
			.Values = {&now},
			.Standard = &shape.Found[part],
			.Depth = 2};
		if (shape.Parts[part].Parent < 0)
			for (const Field& field : source.What->Fields)
				if (IsBend(field.Name) || field.Name == "IsPart")
					source.Without.push_back(field.Name);
		source.Set = [commands = shown.Commands, joint, found = shape.Found[part]](const PropertyChange& change)
		{
			Json values = Json::MakeObject(), back = Json::MakeArray();
			for (const Json::Member& each : change.Values.AsObject())
			{
				// What is put back is as it was found on the other side as well, which is not quite the same there.
				const Field* const field = TypeOf<RagdollPartValues>().FindField(each.Name);
				if (field &&
					each.Value == ToJson(*field->ValueType, reinterpret_cast<const std::byte*>(&found) + field->Offset))
					back.Append(each.Name);
				else
					values.Set(each.Name, each.Value);
			}
			if (!back.AsArray().empty())
				commands.Run("Ragdoll.ResetPart", joint, "Values", std::move(back));
			if (!values.AsObject().empty())
				commands.Run("Ragdoll.SetPart", joint, "Values", std::move(values));
			if (change.IsDone)
				commands.Shared->EndDrag();
		};
		rows.Draw(shown.Shared, source, {.HasOnlyChanged = filter.HasOnlyChanged});
	}
	ImGui::PopID();
}

// What the handles in the viewport do to it, and whether to the other side as well.
void RagdollRows::DrawHandles(const Shown& shown, size_t part)
{
	Workspace::RagdollChoice* const choice = shown.Shared.PartInUse();
	const bool bends = shown.Figure.Shape->Parts[part].Parent >= 0;
	const ImVec2 at(ImGui::GetCurrentWindow()->InnerRect.Min.x, ImGui::GetCursorScreenPos().y);
	ImGui::SetCursorScreenPos({at.x + Pixels(34), at.y + Pixels(3)});
	if (Button("Shape##handles", Icon::Cube, {.IsOn = !choice->IsBend || !bends},
			"The handles in the viewport move, turn and scale the shape of this part, as the viewport's tools say"))
		choice->IsBend = false;
	ImGui::SameLine(0, Pixels(2));
	if (Button("Bend##handles", Icon::Angle, {.IsOn = choice->IsBend && bends, .IsEnabled = bends},
			"The rings in the viewport turn the middle of what its joint can do. How far it goes from there is said by "
			"Swing, Aside and Twist"))
		choice->IsBend = true;
	ImGui::SameLine(0, Pixels(10));
	if (Button("Both Sides##handles", Icon::Flip, {.IsOn = shown.Shared.ChangesBothSides},
			"What is changed on one side of the body is changed on the other as well, mirrored: LeftArm and RightArm"))
		shown.Shared.ChangesBothSides = !shown.Shared.ChangesBothSides;
	ImGui::SetCursorScreenPos(at);
	ImGui::Dummy({1, FieldHeight() + Pixels(6)});
}

void RagdollRows::DrawOther(const Shown& shown, const RagdollChange& change, PropertyRows& rows)
{
	const RagdollShape& shape = *shown.Figure.Shape;
	const int number = shape.Bones->Find(change.Joint);
	const std::string& joint = change.Joint;
	ImGui::PushID(joint.c_str());
	const RowFrame row(shown.Shared, "other part " + joint);
	row.DrawBack(!shown.Component.Copy || shown.IsOwnOfCopy(joint));
	const float end = row.Right - Pixels(28);
	TextIn(row.List, {row.Left + Pixels(20), row.Top}, {row.Split - Pixels(6), row.Top + row.Height}, joint,
		s_Colors.Faint);
	const auto drawRemark = [&](const std::string& text, ImU32 color)
	{ TextIn(row.List, {row.Split + Pixels(2), row.Top}, {end, row.Top + row.Height}, text, color); };
	if (number < 0)
	{
		drawRemark("Not in its skeleton", s_Colors.Warning);
		if (row.ButtonAtEnd("##take out " + joint, Icon::Close, "Take it out: it does nothing"))
			shown.TakeBack(joint, rows);
	}
	else
	{
		const RagdollPart& above = shape.Parts[static_cast<size_t>(shape.PartOf[static_cast<size_t>(number)])];
		const Json* const isPart = change.Values.IsObject() ? change.Values.Find("IsPart") : nullptr;
		const bool isLeftOut = isPart && !isPart->AsBool();
		drawRemark(isLeftOut
					   ? std::format("Goes along with {}", shape.Bones->Joints[static_cast<size_t>(above.Joint)].Name)
					   : "No part, so what is changed of it does nothing",
			s_Colors.Dim);
		if (row.ButtonAtEnd("##reset part " + joint, Icon::Reset,
				isLeftOut ? "Make it a part again, as it was found" : "Take back what was changed"))
			shown.TakeBack(joint, rows);
	}
	row.End();
	ImGui::PopID();
}

void RagdollRows::DrawAdding(const Shown& shown, PropertyRows& rows)
{
	const RagdollShape& shape = *shown.Figure.Shape;
	ImGui::Dummy({1, Pixels(4)});
	ImGui::SetCursorPosX(Pixels(20));
	const bool isPressed = Button("Add Part", Icon::Plus, {.IsFlat = false},
		"Let another joint move by itself, one that goes along with a part so far");
	const float wide = Pixels(240);
	if (BeginPicker("joints", isPressed, m_Words, wide))
	{
		ImGui::BeginChild("list", {wide, Pixels(300)});
		bool isAny = false;
		for (size_t i = 0; i < shape.Bones->Joints.size(); i++)
		{
			const std::string& joint = shape.Bones->Joints[i].Name;
			if (!shape.CanBePart[i] || shape.Find(joint) >= 0 || !HasWords(joint, m_Words))
				continue;
			isAny = true;
			if (ChoiceRow(std::format("{}###joint {}", joint, joint).c_str(), Icon::None, false))
			{
				rows.Later(
					[commands = shown.Commands, joint]
					{
						commands.Run("Ragdoll.SetPart", joint, "Values", Json::MakeObject({{"IsPart", true}}));
						commands.Shared->EndDrag();
						commands.Shared->ChoosePart(commands.Id, joint);
					});
				ImGui::CloseCurrentPopup();
			}
		}
		if (!isAny)
			ImGui::TextDisabled(
				"%s", m_Words.empty() ? "All that could be parts are" : "No other joint is called that");
		ImGui::EndChild();
		EndPopupMenu();
	}
	ImGui::Dummy({1, Pixels(6)});
}

} // namespace Engine::Editor::Ui
