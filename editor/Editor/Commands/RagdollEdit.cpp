#include "Editor/Commands/RagdollEdit.h"

#include "Editor/Animation/ClipFlip.h"
#include "Engine/Core/Text.h"
#include "Engine/Reflect/Value.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine::Editor
{

namespace
{

const Type& PartType()
{
	return TypeOf<RagdollPartValues>();
}

// "Size" of "Size.x".
std::string_view FieldOf(std::string_view path)
{
	return path.substr(0, path.find('.'));
}
bool IsStructure(std::string_view field) // The others follow from these.
{
	return field == "IsPart" || field == "Place";
}

Json Read(const Field& field, const RagdollPartValues& values)
{
	return ToJson(*field.ValueType, reinterpret_cast<const std::byte*>(&values) + field.Offset);
}

// What went through a matrix and back is what it was.
bool IsNear(const Json& a, const Json& b, bool isTurn)
{
	const auto near = [](double one, double other)
	{ return std::abs(one - other) <= 1e-5 * std::max({1.0, std::abs(one), std::abs(other)}); };
	if (a.IsNumber() && b.IsNumber())
		return near(a.AsReal(), b.AsReal());
	if (!a.IsArray() || !b.IsArray() || a.AsArray().size() != b.AsArray().size())
		return a == b;
	double along = 0;
	for (size_t i = 0; i < a.AsArray().size(); i++)
		along += a.AsArray()[i].AsReal() * b.AsArray()[i].AsReal();
	const double sign = isTurn && along < 0 ? -1 : 1; // Both of these turn it the same way.
	for (size_t i = 0; i < a.AsArray().size(); i++)
		if (!near(a.AsArray()[i].AsReal(), sign * b.AsArray()[i].AsReal()))
			return false;
	return true;
}

std::vector<std::string> JointNames(const Skeleton& skeleton)
{
	std::vector<std::string> out;
	for (const SkeletonJoint& joint : skeleton.Joints)
		out.push_back(joint.Name);
	return out;
}

} // namespace

bool IsBend(std::string_view field)
{
	return field == "Towards" || field == "Swing" || field == "Aside" || field == "Twist";
}

std::vector<std::string> ChangedFields(const RagdollChange& change)
{
	std::vector<std::string> out;
	if (change.Values.IsObject())
		for (const Field& field : PartType().Fields)
			if (std::ranges::any_of(change.Values.AsObject(),
					[&](const Json::Member& member) { return FieldOf(member.Name) == field.Name; }))
				out.push_back(field.Name);
	return out;
}

Result<RagdollEdit> RagdollEdit::Begin(std::vector<RagdollChange> changes, Measure measure)
{
	RagdollEdit out(std::move(changes), std::move(measure));
	if (const Result<void> good = out.Refresh(); !good)
		return good.GetError();
	return out;
}

Result<void> RagdollEdit::Refresh()
{
	DropEmpty();
	Result<std::shared_ptr<const RagdollShape>> shape = m_Measure(m_Changes);
	if (!shape)
		return shape.GetError();
	m_Shape = shape.Take();
	return {};
}

Json& RagdollEdit::ValuesFor(const std::string& joint)
{
	auto found = std::ranges::find(m_Changes, joint, &RagdollChange::Joint);
	if (found == m_Changes.end())
		found = m_Changes.insert(
			std::ranges::lower_bound(m_Changes, joint, {}, &RagdollChange::Joint), RagdollChange{.Joint = joint});
	if (!found->Values.IsObject())
		found->Values = Json::MakeObject();
	return found->Values;
}

void RagdollEdit::DropEmpty()
{
	std::erase_if(m_Changes,
		[](const RagdollChange& change) { return !change.Values.IsObject() || change.Values.AsObject().empty(); });
}

Result<size_t> RagdollEdit::FindJoint(const std::string& joint) const
{
	const int number = m_Shape->Bones->Find(joint);
	if (number >= 0)
		return static_cast<size_t>(number);
	return Error{std::format("the skeleton has no joint \"{}\".{} Ragdoll.Read tells the joints of all parts", joint,
		Suggest(joint, JointNames(*m_Shape->Bones)))};
}

Result<std::string> RagdollEdit::Across(const std::string& joint) const
{
	std::string other = NameOnOtherSide(joint);
	if (other == joint)
		return std::string();
	if (m_Shape->Bones->Find(other) < 0)
		return Error{
			std::format("\"{}\" has nothing on the other side: the skeleton has no joint \"{}\"", joint, other)};
	return other;
}

Result<void> RagdollEdit::Set(const std::string& joint, const Json& values, bool onBothSides)
{
	if (!values.IsObject() || values.AsObject().empty())
		return Error{std::format("nothing is said of the part \"{}\": Values has to be an object with what is to be "
								 "changed, such as {{\"Radius\": 0.06}}",
			joint)};
	if (const Result<size_t> number = FindJoint(joint); !number)
		return number.GetError();
	RagdollPartValues probe;
	if (const Result<void> good = SetFields(PartType(), &probe, values, joint); !good)
		return good.GetError();
	Json structure = Json::MakeObject(), numbers = Json::MakeObject();
	for (const Json::Member& member : values.AsObject())
		(IsStructure(FieldOf(member.Name)) ? structure : numbers).Set(member.Name, member.Value);

	if (const Result<void> good = SetStructure(joint, structure); !good)
		return good.GetError();
	if (const Result<void> good = SetNumbers(joint, numbers); !good)
		return good.GetError();
	if (!onBothSides)
		return {};
	const Result<std::string> other = Across(joint);
	if (!other)
		return other.GetError();
	if (other->empty())
		return {};
	if (const Result<void> good = SetStructure(*other, structure); !good)
		return good.GetError();
	if (numbers.AsObject().empty())
		return {};
	const int from = m_Shape->Find(joint), to = m_Shape->Find(*other);
	if (to < 0)
		return SetNumbers(*other, numbers); // Which says that it is no part.
	const RagdollPartValues mirrored = Mirrored(static_cast<size_t>(from), static_cast<size_t>(to));
	Json same = Json::MakeObject();
	for (const Json::Member& member : numbers.AsObject())
	{
		const Field& field = *PartType().FindField(FieldOf(member.Name));
		same.Set(field.Name, Read(field, mirrored));
	}
	return SetNumbers(*other, same);
}

Result<void> RagdollEdit::SetStructure(const std::string& joint, const Json& values)
{
	const Result<size_t> number = FindJoint(joint);
	if (!number)
		return number.GetError();
	if (const Json* isPart = values.Find("IsPart"))
	{
		if (isPart->AsBool() == m_Shape->IsFound[*number])
			ValuesFor(joint).Remove("IsPart");
		else
			ValuesFor(joint).Set("IsPart", *isPart);
		if (const Result<void> good = Refresh(); !good)
			return good.GetError();
		const bool isThere = m_Shape->Find(joint) >= 0;
		if (isPart->AsBool() && !isThere)
			return Error{std::format("\"{}\" cannot be a part: nothing that is seen of the character follows it more "
									 "than other joints",
				joint)};
		if (!isPart->AsBool() && isThere)
			return Error{
				std::format("\"{}\" has to be a part: there is no other above it that it could go along with", joint)};
	}
	const Json* place = values.Find("Place");
	if (!place)
		return {};
	const int part = m_Shape->Find(joint);
	if (part < 0)
		return SetNumbers(joint, values);
	if (*place == ToJson(m_Shape->Found[static_cast<size_t>(part)].Place))
		ValuesFor(joint).Remove("Place");
	else
		ValuesFor(joint).Set("Place", *place);
	return Refresh();
}

Result<void> RagdollEdit::SetNumbers(const std::string& joint, const Json& values)
{
	if (values.AsObject().empty())
		return {};
	const int found = m_Shape->Find(joint);
	if (found < 0)
	{
		const auto number = static_cast<size_t>(m_Shape->Bones->Find(joint));
		const RagdollPart& above = m_Shape->Parts[static_cast<size_t>(m_Shape->PartOf[number])];
		return Error{std::format("\"{}\" is no part of its own: it goes along with \"{}\". Set IsPart to true first",
			joint, m_Shape->Bones->Joints[static_cast<size_t>(above.Joint)].Name)};
	}
	const RagdollPart& part = m_Shape->Parts[static_cast<size_t>(found)];
	RagdollPartValues now = ValuesOf(part);
	if (const Result<void> good = SetFields(PartType(), &now, values, joint); !good)
		return good.GetError();
	Json& own = ValuesFor(joint);
	for (const Json::Member& member : values.AsObject())
	{
		const Field& field = *PartType().FindField(FieldOf(member.Name));
		if (part.Parent < 0 && IsBend(field.Name))
			return Error{std::format(
				"\"{}\" bends nowhere: it is the first part, on which all others hang, so {} says nothing of it", joint,
				field.Name)};
		std::erase_if(own.AsObject(), [&](const Json::Member& each) { return FieldOf(each.Name) == field.Name; });
		own.Set(field.Name, Read(field, now));
	}
	if (const Result<void> good = Refresh(); !good)
		return good.GetError();
	KeepDifferences(joint);
	return Refresh();
}

// After something was set: what is now as it was found is no change anymore.
void RagdollEdit::KeepDifferences(const std::string& joint)
{
	const auto part = static_cast<size_t>(m_Shape->Find(joint));
	const RagdollPartValues &found = m_Shape->Found[part], now = ValuesOf(m_Shape->Parts[part]);
	Json& own = ValuesFor(joint);
	for (const Field& field : PartType().Fields)
	{
		const Json* said = own.Find(field.Name);
		if (!said || IsStructure(field.Name) || !Counts(PartType(), field, &now))
			continue; // What does not count waits until it does.
		// Shares that are more than all there is are cut down, but nobody asked for that number.
		const Json is = field.Name == "Share" ? *said : Read(field, now);
		if (IsNear(is, Read(field, found), field.ValueType->Kind == TypeKind::Rotation))
			own.Remove(field.Name);
		else
			own.Set(field.Name, is);
	}
}

Result<void> RagdollEdit::ResetAll(std::span<const std::string> fields)
{
	if (const Result<void> good = CheckFields(fields); !good)
		return good;
	const std::vector<RagdollChange> all = m_Changes;
	for (const RagdollChange& each : all)
		if (const Result<void> good = Restore(each.Joint, fields); !good)
			return good;
	return {};
}

Result<void> RagdollEdit::CheckFields(std::span<const std::string> fields)
{
	std::vector<std::string> known;
	for (const Field& field : PartType().Fields)
		known.push_back(field.Name);
	for (const std::string& field : fields)
		if (std::ranges::find(known, field) == known.end())
			return Error{
				std::format("a part has no '{}'.{} It has {}", field, Suggest(field, known), JoinWords(known))};
	return {};
}

Result<void> RagdollEdit::Reset(const std::string& joint, std::span<const std::string> fields, bool onBothSides)
{
	if (const Result<void> good = CheckFields(fields); !good)
		return good;
	if (const Result<void> good = Restore(joint, fields); !good || !onBothSides)
		return good;
	const Result<std::string> other = Across(joint);
	if (!other)
		return other.GetError();
	return other->empty() ? Result<void>() : Restore(*other, fields);
}

Result<void> RagdollEdit::Restore(const std::string& joint, std::span<const std::string> fields)
{
	const auto own = std::ranges::find(m_Changes, joint, &RagdollChange::Joint);
	if (own == m_Changes.end())
	{
		const Result<size_t> number = FindJoint(joint);
		return number ? Result<void>() : number.GetError();
	}
	if (fields.empty())
		m_Changes.erase(own);
	else if (own->Values.IsObject())
		std::erase_if(own->Values.AsObject(), [&](const Json::Member& member)
			{ return std::ranges::find(fields, FieldOf(member.Name)) != fields.end(); });
	return Refresh();
}

// What `from` is now, as it is for `to` across the body. Where the middle of that lies is seen from where the two
// joints rest.
RagdollPartValues RagdollEdit::Mirrored(size_t from, size_t to) const
{
	const std::vector<mat4> rest = RestOf(*m_Shape->Bones);
	const RagdollPart &one = m_Shape->Parts[from], &other = m_Shape->Parts[to];
	const auto placeOf = [&](const RagdollPart& part) { return FromMatrix(rest[static_cast<size_t>(part.Joint)]); };
	const Placement a = placeOf(one), b = placeOf(other);

	vec3 across = b.Position - a.Position, middle = (a.Position + b.Position) / 2.0f;
	const float apart = glm::length(across);
	if (apart > 1e-4f)
		across /= apart;
	else
		across = vec3(1, 0, 0), middle = vec3(0);
	for (int axis = 0; axis < 3; axis++)
		if (std::abs(across[axis]) > 0.95f) // Nobody rests exactly straight.
		{
			across = vec3(0);
			across[axis] = 1;
		}
	const mat3 mirror = mat3(1) - 2.0f * glm::outerProduct(across, across);

	RagdollPartValues out = ValuesOf(one);
	const vec3 at = a.Position + a.Rotation * one.At.Position;
	out.Position = glm::inverse(b.Rotation) * (middle + mirror * (at - middle) - b.Position);

	// Their shapes can have been found with other axes: long along Y both of them, but what is X here can be Z there or
	// point the other way. How that is follows from what was found, or it would change while somebody turns a part.
	const mat3 ownFound = mirror * glm::mat3_cast(a.Rotation * m_Shape->Found[from].Rotation);
	const mat3 match = glm::transpose(ownFound) * glm::mat3_cast(b.Rotation * m_Shape->Found[to].Rotation);
	const bool isSwapped = std::abs(match[0][2]) > std::abs(match[0][0]);
	const int axes[3] = {isSwapped ? 2 : 0, 1, isSwapped ? 0 : 2};
	mat3 same(0);
	int weakest = 0;
	for (int axis = 0; axis < 3; axis++)
	{
		same[axis][axes[axis]] = match[axis][axes[axis]] < 0 ? -1.0f : 1.0f;
		if (std::abs(match[axis][axes[axis]]) < std::abs(match[weakest][axes[weakest]]))
			weakest = axis;
		out.Size[axis] = ValuesOf(one).Size[axes[axis]];
	}
	if (glm::determinant(same) > 0) // A mirrored thing can only be turned if one of its axes is turned back.
		same[weakest] = -same[weakest];
	out.Rotation = glm::normalize(
		glm::inverse(b.Rotation) * glm::quat_cast(mirror * glm::mat3_cast(a.Rotation * one.At.Rotation) * same));

	if (one.Parent >= 0 && other.Parent >= 0)
	{
		const auto turnAbove = [&](const RagdollPart& part)
		{ return placeOf(m_Shape->Parts[static_cast<size_t>(part.Parent)]).Rotation; };
		const quat above = turnAbove(one), back = glm::inverse(turnAbove(other));
		// What a hinge turns around says which way it turns, and seen in a mirror that is the other way.
		const vec3 axis = mirror * (above * one.OfParent.Axis), side = mirror * (above * one.OfParent.Side);
		out.Towards = TurnOf({back * (one.IsHinge ? -axis : axis), back * side});
	}
	return out;
}

} // namespace Engine::Editor
