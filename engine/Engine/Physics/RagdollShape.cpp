#include "Engine/Physics/RagdollShape.h"

#include "Engine/Animation/Animator.h"
#include "Engine/Assets/Mesh.h"
#include "Engine/Physics/SolidShape.h"
#include "Engine/Reflect/Value.h"
#include "Engine/Render/Components.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <numbers>

namespace Engine
{

namespace
{

constexpr float s_LeastPart = 0.1f;      // Of the size of the whole: what is smaller goes along with the part above it.
constexpr size_t s_FewestPoints = 8;     // With fewer nothing can be measured.
constexpr size_t s_MostPoints = 512;     // Of each joint. More do not make its size any more exact.
constexpr float s_BesideLimb = 0.35f;    // Of the length of a limb: a twist joint is not farther away from it.
constexpr float s_ThinnestPart = 0.015f; // Of the size of the whole.
constexpr float s_Hidden = 0.01f;        // Of its size at rest: what is scaled to less is put away.
constexpr float s_LeastShare = 0.015f;   // Of the weight. A hand that weighs nothing makes joints tremble.
constexpr float s_Outside = 0.02f;       // Of all points at each end: a buckle does not make a leg thicker.
constexpr float s_LeastBend = 0.5f;      // In degrees: a joint that cannot bend at all has no middle of what it can.
constexpr size_t s_MostShapes = 256;     // Kept. Whoever pulls at a part makes a new one with every picture.
constexpr vec3 s_Up{0, 1, 0};

float Largest(const vec3& vector)
{
	return std::max({vector.x, vector.y, vector.z});
}
vec3 ScaleOf(const mat4& place)
{
	return {glm::length(vec3(place[0])), glm::length(vec3(place[1])), glm::length(vec3(place[2]))};
}
vec3 Across(const vec3& axis) // Any at a right angle to it.
{
	return glm::normalize(glm::cross(axis, std::abs(axis.y) < 0.9f ? s_Up : vec3(1, 0, 0)));
}
// What of a vector lies at a right angle to the axis, or any such if that is next to nothing.
vec3 Beside(const vec3& vector, const vec3& axis)
{
	const vec3 out = vector - axis * glm::dot(vector, axis);
	return glm::length(out) > 1e-3f ? glm::normalize(out) : Across(axis);
}
vec3 NormalizedOr(const vec3& vector, const vec3& otherwise)
{
	const float length = glm::length(vector);
	return length > 1e-5f ? vector / length : otherwise;
}
quat Between(const vec3& from, const vec3& to) // The shortest way round.
{
	const float along = glm::dot(from, to);
	if (along < -0.9999f)
		return glm::angleAxis(std::numbers::pi_v<float>, Across(from));
	return glm::normalize(quat(1 + along, glm::cross(from, to)));
}

struct Range
{
	float From = 0, To = 0;
	float Size() const { return To - From; }
	float Middle() const { return (From + To) / 2; }
};
Range RangeAlong(std::span<const vec3> points, const vec3& axis)
{
	std::vector<float> values;
	values.reserve(points.size());
	for (const vec3& point : points)
		values.push_back(glm::dot(point, axis));
	const auto outside = static_cast<std::ptrdiff_t>(static_cast<float>(values.size()) * s_Outside);
	std::ranges::nth_element(values, values.begin() + outside);
	const float from = values[static_cast<size_t>(outside)];
	std::ranges::nth_element(values, values.end() - 1 - outside);
	return {from, *(values.end() - 1 - outside)};
}

vec3 MiddleOf(std::span<const vec3> points)
{
	dvec3 sum(0);
	for (const vec3& point : points)
		sum += dvec3(point);
	return vec3(sum / static_cast<double>(points.size()));
}

// The way along which they reach the farthest: how they are spread out, applied to a direction again and again.
vec3 LongestWay(std::span<const vec3> points)
{
	const vec3 middle = MiddleOf(points);
	mat3 spread(0);
	for (const vec3& point : points)
		spread += glm::outerProduct(point - middle, point - middle);
	vec3 way = spread[0];
	for (int i = 1; i < 3; i++)
		if (glm::length(spread[i]) > glm::length(way))
			way = spread[i];
	way = NormalizedOr(way, s_Up);
	for (int i = 0; i < 64; i++)
		way = NormalizedOr(spread * way, way);
	return way;
}
// The same of what one sees of them from along the axis.
vec3 WidestWay(std::span<const vec3> points, const vec3& axis)
{
	const vec3 first = Across(axis), second = glm::cross(axis, first), middle = MiddleOf(points);
	float along = 0, across = 0, both = 0;
	for (const vec3& point : points)
	{
		const float a = glm::dot(point - middle, first), b = glm::dot(point - middle, second);
		along += a * a;
		across += b * b;
		both += a * b;
	}
	const float angle = 0.5f * std::atan2(2 * both, along - across);
	return first * std::cos(angle) + second * std::sin(angle);
}

// `points`: seen from its joint. `axis`: along the bone, or 0 for one that leads nowhere.
void Fit(RagdollPart& part, std::span<const vec3> points, vec3 axis, float height)
{
	const vec3 middle = MiddleOf(points);
	if (axis == vec3(0))
	{
		axis = LongestWay(points);
		if (glm::dot(axis, middle) < 0)
			axis = -axis;
	}
	const vec3 wide = WidestWay(points, axis), deep = glm::cross(wide, axis);
	const Range x = RangeAlong(points, wide), y = RangeAlong(points, axis), z = RangeAlong(points, deep);
	const float least = s_ThinnestPart * height;
	const vec3 size = glm::max(vec3(x.Size(), y.Size(), z.Size()), least);
	const float across = std::max(size.x, size.z);
	part.At.Rotation = glm::normalize(glm::quat_cast(mat3(wide, axis, deep)));
	if (across < 1.5f * std::min(size.x, size.z) && size.y > 0.9f * across)
	{
		// Not the middle of all: what is inside a helmet does not make it any thinner.
		std::vector<float> away;
		for (const vec3& point : points)
			away.push_back(glm::length(point - middle - axis * glm::dot(point - middle, axis)));
		const auto outer = away.begin() + static_cast<std::ptrdiff_t>(away.size() * 7 / 10);
		std::ranges::nth_element(away, outer);
		part.Solid.Shape = ColliderShape::Capsule;
		part.Solid.Radius = std::clamp(*outer, least / 2, across / 2);
		part.Solid.Height = std::max(size.y, part.Solid.Radius * 2);
		part.At.Position = middle + axis * (y.Middle() - glm::dot(middle, axis));
	}
	else
	{
		part.Solid.Shape = ColliderShape::Box;
		part.Solid.Size = size;
		part.At.Position = wide * x.Middle() + axis * y.Middle() + deep * z.Middle();
	}
}

float VolumeOf(const Collider& solid)
{
	if (solid.Shape == ColliderShape::Box)
		return solid.Size.x * solid.Size.y * solid.Size.z;
	const float radius = solid.Radius;
	return std::numbers::pi_v<float> * radius * radius * (solid.Height - radius * 2 + radius * 4 / 3);
}

// Its joint has been told to bend another way: what follows from that is made as Finder makes it. A limb bends around
// where its bone points, and a hinge around what is at a right angle to it.
void TurnJoint(RagdollPart& part, const quat& turn)
{
	part.OfParent = FrameOf(turn);
	const quat back = glm::inverse(part.FromParent);
	const vec3 axis = back * part.OfParent.Axis, side = back * part.OfParent.Side;
	if (!part.IsHinge)
	{
		part.Own = {part.Bone, Between(axis, part.Bone) * side};
		return;
	}
	const vec3 around = Beside(axis, part.Bone);
	part.Own = {around, part.Bone};
	part.OfParent = {part.FromParent * around, part.FromParent * Beside(side, around)};
}

// `changes`: which of the values count.
void Put(RagdollPart& part, const RagdollPartValues& values, const Json& changes)
{
	const auto has = [&](std::string_view field)
	{
		return std::ranges::any_of(changes.AsObject(),
			[&](const Json::Member& each)
			{
				return each.Name.starts_with(field) &&
					   (each.Name.size() == field.size() || each.Name[field.size()] == '.');
			});
	};
	if (has("Shape") || has("Radius") || has("Height") || has("Size"))
	{
		part.Solid.Shape = values.Shape == RagdollPartShape::Box ? ColliderShape::Box : ColliderShape::Capsule;
		part.Solid.Radius = values.Radius;
		part.Solid.Height = std::max(values.Height, values.Radius * 2);
		part.Solid.Size = values.Size;
	}
	if (has("Position"))
		part.At.Position = values.Position;
	if (has("Rotation"))
		part.At.Rotation = glm::normalize(values.Rotation);
	if (has("Swing"))
		part.Swing = glm::radians(std::max(values.Swing, s_LeastBend));
	if (has("Aside"))
		part.Aside = glm::radians(std::max(values.Aside, s_LeastBend));
	if (has("Twist"))
		part.Twist = glm::radians(std::max(values.Twist, s_LeastBend));
	if (has("Towards"))
		TurnJoint(part, glm::normalize(values.Towards));
}

// What a Ragdoll says of a joint before its parts are found, because all others follow from it.
struct Wish
{
	std::optional<bool> IsPart;
	std::optional<RagdollPlace> Place;
};
std::vector<Wish> WishesOf(const Skeleton& skeleton, std::span<const RagdollChange> changes)
{
	std::vector<Wish> wishes(skeleton.Joints.size());
	for (const RagdollChange& change : changes)
	{
		const int joint = skeleton.Find(change.Joint);
		if (joint < 0 || !change.Values.IsObject())
			continue;
		RagdollPartValues values;
		if (!SetFields(TypeOf<RagdollPartValues>(), &values, change.Values, change.Joint))
			continue;
		if (change.Values.Find("IsPart"))
			wishes[static_cast<size_t>(joint)].IsPart = values.IsPart;
		if (change.Values.Find("Place"))
			wishes[static_cast<size_t>(joint)].Place = values.Place;
	}
	return wishes;
}

// All the numbers that a Ragdoll says of its parts, once they have been found.
void PutAll(RagdollShape& shape, std::span<const RagdollChange> changes)
{
	std::vector<bool> hasShare(shape.Parts.size());
	float taken = 0;
	for (const RagdollChange& change : changes)
	{
		const int number = shape.Find(change.Joint);
		if (number < 0 || !change.Values.IsObject())
			continue;
		const auto part = static_cast<size_t>(number);
		RagdollPartValues values = shape.Found[part];
		if (!SetFields(TypeOf<RagdollPartValues>(), &values, change.Values, change.Joint))
			continue;
		Put(shape.Parts[part], values, change.Values);
		// It is higher because it is thicker, and not because anybody changed the Height.
		if (!change.Values.Find("Height"))
			shape.Found[part].Height = std::max(shape.Found[part].Height, values.Radius * 2);
		if (change.Values.Find("Share"))
		{
			hasShare[part] = true;
			taken += shape.Parts[part].Share = values.Share / 100;
		}
	}
	if (taken == 0)
		return;
	// The others share what is left, as they did before. There is always a little: nothing weighs nothing.
	float others = 0, all = 0;
	for (size_t i = 0; i < shape.Parts.size(); i++)
		others += hasShare[i] ? 0 : shape.Parts[i].Share;
	const float left = std::max(1 - taken, others * 0.05f);
	for (size_t i = 0; i < shape.Parts.size(); i++)
		all += shape.Parts[i].Share *= hasShare[i] || others == 0 ? 1 : left / others;
	for (size_t i = 0; i < shape.Parts.size(); i++)
	{
		shape.Parts[i].Share /= all;
		if (!hasShare[i])
			shape.Found[i].Share = ValuesOf(shape.Parts[i]).Share;
	}
}

// All that has to do with one skeleton while its parts are found. Places and directions are those of the whole.
class Finder
{
public:
	Finder(const Skeleton& skeleton, std::vector<std::vector<vec3>> points, std::vector<Wish> wishes)
		: m_Joints(skeleton.Joints),
		  m_Wishes(std::move(wishes)),
		  m_IsFound(skeleton.Joints.size()),
		  m_CanBePart(skeleton.Joints.size()),
		  m_Points(std::move(points)),
		  m_Rest(RestOf(skeleton)),
		  m_Children(skeleton.Joints.size())
	{
		for (size_t i = 0; i < m_Joints.size(); i++)
		{
			m_Turns.push_back(FromMatrix(m_Rest[i]).Rotation);
			if (m_Joints[i].Parent >= 0)
				m_Children[static_cast<size_t>(m_Joints[i].Parent)].push_back(i);
			for (const vec3& point : m_Points[i])
				m_Box.Add(point);
		}
	}

	bool IsEmpty() const { return m_Box.IsEmpty(); }
	RagdollShape Find()
	{
		m_Height = Largest(m_Box.HalfSize()) * 2;
		Divide();
		Order();
		NamePlaces();
		FindFront();
		float all = 0;
		for (size_t i = 0; i < m_Parts.size(); i++)
		{
			Fit(m_Parts[i], SeenFrom(i), LeadsTo(i) < 0 ? vec3(0) : Back(i, m_Bones[i]), m_Height);
			m_Parts[i].Share = VolumeOf(m_Parts[i].Solid);
			all += m_Parts[i].Share;
			if (i > 0)
				Bend(i);
		}
		float sum = 0;
		for (RagdollPart& part : m_Parts)
			sum += part.Share = std::max(part.Share / all, s_LeastShare);
		std::vector<RagdollPartValues> found;
		for (size_t i = 0; i < m_Parts.size(); i++)
		{
			RagdollPart& part = m_Parts[i];
			part.Share /= sum;
			part.Bone = Back(i, m_Bones[i]);
			if (part.Parent >= 0)
				part.FromParent =
					glm::inverse(m_Turns[JointOf(static_cast<size_t>(part.Parent))]) * m_Turns[JointOf(i)];
			found.push_back(ValuesOf(part));
			found.back().IsPart = m_IsFound[JointOf(i)];
			found.back().Place = m_FoundPlaces[i];
		}
		return {nullptr, std::move(m_Parts), std::move(m_PartOf), std::move(found), std::move(m_IsFound),
			std::move(m_CanBePart)};
	}

private:
	vec3 At(size_t joint) const { return vec3(m_Rest[joint][3]); }
	size_t JointOf(size_t part) const { return static_cast<size_t>(m_Parts[part].Joint); }
	vec3 Back(size_t part, const vec3& direction) const { return glm::inverse(m_Turns[JointOf(part)]) * direction; }
	std::vector<vec3> SeenFrom(size_t part) const
	{
		const size_t joint = JointOf(part);
		std::vector<vec3> out;
		for (const vec3& point : m_Points[joint])
			out.push_back(glm::inverse(m_Turns[joint]) * (point - At(joint)));
		return out;
	}

	// Lies along the way from its parent to the next joint: it only spreads how the limb twists, and is no limb itself.
	bool IsTwist(size_t joint) const
	{
		if (m_Joints[joint].Parent < 0 || !m_Children[joint].empty() || m_Points[joint].empty())
			return false;
		const auto parent = static_cast<size_t>(m_Joints[joint].Parent);
		const vec3 middle = MiddleOf(m_Points[joint]);
		return std::ranges::any_of(m_Children[parent],
			[&](size_t next)
			{
				if (next == joint || m_Children[next].empty())
					return false;
				const vec3 way = At(next) - At(parent);
				const float length = glm::length(way);
				const float along =
					length > 0 ? std::clamp(glm::dot(middle - At(parent), way) / (length * length), 0.0f, 1.0f) : 0;
				return glm::distance(middle, At(parent) + way * along) < length * s_BesideLimb;
			});
	}

	// Leaves m_Points of only those joints that are parts of their own.
	void Divide()
	{
		for (size_t i = m_Joints.size(); i-- > 0;) // Children first.
		{
			std::vector<vec3>& points = m_Points[i];
			m_CanBePart[i] = !points.empty();
			if (points.size() >= s_FewestPoints && !IsTwist(i))
			{
				Bounds box;
				for (const vec3& point : points)
					box.Add(glm::inverse(m_Turns[i]) * point);
				m_IsFound[i] = Largest(box.HalfSize()) * 2 >= s_LeastPart * m_Height;
			}
			const bool isLast = m_IsFound[i] && m_Joints[i].Parent < 0; // It has nothing to go along with.
			if ((m_Wishes[i].IsPart.value_or(m_IsFound[i]) || isLast) && !points.empty())
				continue;
			if (m_Joints[i].Parent >= 0)
			{
				std::vector<vec3>& above = m_Points[static_cast<size_t>(m_Joints[i].Parent)];
				above.insert(above.end(), points.begin(), points.end());
			}
			points.clear();
		}
	}

	// Makes the parts, the one that all others hang on first.
	void Order()
	{
		std::vector<size_t> top(m_Joints.size()), weights(m_Joints.size());
		std::vector<int> partAbove(m_Joints.size(), -1); // As the number of its joint, itself included.
		for (size_t i = 0; i < m_Joints.size(); i++)
		{
			const int parent = m_Joints[i].Parent;
			partAbove[i] = !m_Points[i].empty() ? static_cast<int>(i)
						   : parent < 0         ? -1
												: partAbove[static_cast<size_t>(parent)];
			const int next = parent < 0 ? -1 : partAbove[static_cast<size_t>(parent)];
			top[i] = m_Points[i].empty() ? i : next < 0 ? i : top[static_cast<size_t>(next)];
			if (!m_Points[i].empty())
				weights[top[i]] += m_Points[i].size();
		}
		const auto first = static_cast<size_t>(std::ranges::max_element(weights) - weights.begin());
		std::vector<int> numbers(m_Joints.size(), -1);
		for (const bool isMain : {true, false})
			for (size_t i = 0; i < m_Joints.size(); i++)
				if (!m_Points[i].empty() && (top[i] == first) == isMain)
				{
					RagdollPart part{.Joint = static_cast<int>(i)};
					const int parent = m_Joints[i].Parent;
					const int above = parent < 0 ? -1 : partAbove[static_cast<size_t>(parent)];
					part.Parent = above >= 0 ? numbers[static_cast<size_t>(above)] : m_Parts.empty() ? -1 : 0;
					numbers[i] = static_cast<int>(m_Parts.size());
					m_Parts.push_back(part);
				}
		for (const int above : partAbove)
			m_PartOf.push_back(above < 0 ? 0 : numbers[static_cast<size_t>(above)]);

		m_Below.resize(m_Parts.size());
		m_Reach.resize(m_Parts.size());
		for (size_t i = m_Parts.size(); i-- > 1;)
		{
			const auto parent = static_cast<size_t>(m_Parts[i].Parent);
			m_Below[parent].push_back(i);
			m_Reach[parent] = std::max(
				m_Reach[parent], m_Reach[i] + glm::distance(At(JointOf(i)), At(JointOf(parent))) + m_Height * 0.01f);
		}
	}

	// The part that its bone leads to: up the spine to the head, otherwise the one from which it goes on the farthest.
	int LeadsTo(size_t part) const
	{
		const auto rank = [&](size_t below)
		{
			const RagdollPlace place = m_Parts[below].Place;
			const bool isUp =
				place == RagdollPlace::Spine || place == RagdollPlace::Neck || place == RagdollPlace::Head;
			return std::pair(isUp, m_Reach[below]);
		};
		int best = -1;
		for (const size_t below : m_Below[part])
			if (best < 0 || rank(below) > rank(static_cast<size_t>(best)))
				best = static_cast<int>(below);
		return best;
	}

	void NamePlaces()
	{
		for (RagdollPart& part : m_Parts)
			part.Place = PlaceByName(m_Joints[static_cast<size_t>(part.Joint)].Name);
		const auto placeOf = [&](int part) { return part < 0 ? RagdollPlace::Other : m_Parts[size_t(part)].Place; };
		const auto wishOf = [&](size_t part) { return m_Wishes[JointOf(part)].Place; };
		for (size_t i = 0; i < m_Parts.size(); i++)
			if (wishOf(i)) // What is around it goes by that.
				m_Parts[i].Place = *wishOf(i);
		for (size_t i = 0; i < m_Parts.size(); i++)
		{
			RagdollPlace place = wishOf(i) ? PlaceByName(m_Joints[JointOf(i)].Name) : m_Parts[i].Place;
			const RagdollPlace above = placeOf(m_Parts[i].Parent), below = placeOf(LeadsTo(i));
			// Some name a bone by the joint it begins at: shoulder, elbow, wrist, and hip, knee, ankle.
			if (place == RagdollPlace::Collar && below == RagdollPlace::Forearm)
				place = RagdollPlace::UpperArm;
			if (i > 0 && place == RagdollPlace::Hips)
				place = below == RagdollPlace::Shin ? RagdollPlace::Thigh : RagdollPlace::Spine;
			if (place == RagdollPlace::Shin && (above == RagdollPlace::Hips || above == RagdollPlace::Spine))
				place = RagdollPlace::Thigh; // Called a leg only.
			m_FoundPlaces.push_back(place);
			m_Parts[i].Place = wishOf(i).value_or(place);
		}
		for (size_t i = 0; i < m_Parts.size(); i++)
		{
			const int next = LeadsTo(i);
			const vec3 to = next < 0 ? MiddleOf(m_Points[JointOf(i)]) : At(JointOf(static_cast<size_t>(next)));
			m_Bones.push_back(NormalizedOr(to - At(JointOf(i)), s_Up));
		}
	}

	// Feet say where that is. Without any it is where glTF has it.
	void FindFront()
	{
		vec3 sum(0);
		for (size_t i = 0; i < m_Parts.size(); i++)
			if (m_Parts[i].Place == RagdollPlace::Foot)
				sum += MiddleOf(m_Points[JointOf(i)]) - At(JointOf(i));
		sum.y = 0;
		m_Front = glm::length(sum) > m_Height * 0.01f ? glm::normalize(sum) : vec3(0, 0, 1);
	}

	void Take(size_t number, const RagdollPart::Frame& own, const RagdollPart::Frame& ofParent)
	{
		RagdollPart& part = m_Parts[number];
		const auto parent = static_cast<size_t>(part.Parent);
		part.Own = {Back(number, own.Axis), Back(number, own.Side)};
		part.OfParent = {Back(parent, ofParent.Axis), Back(parent, ofParent.Side)};
	}
	// `middle`: where its bone points in the middle of all it can do. Angles in degrees.
	void Swing(size_t number, const vec3& middle, const vec3& side, float swing, float aside, float twist)
	{
		const vec3 axis = glm::normalize(middle), across = Beside(side, axis);
		Take(number, {m_Bones[number], Between(axis, m_Bones[number]) * across}, {axis, across});
		m_Parts[number].Swing = glm::radians(swing);
		m_Parts[number].Aside = glm::radians(aside);
		m_Parts[number].Twist = glm::radians(twist);
	}
	// One that bends to one side only, up to `most` degrees away from where it goes straight on.
	void Hinge(size_t number, const vec3& towards, float most)
	{
		const vec3 bone = m_Bones[number], above = m_Bones[static_cast<size_t>(m_Parts[number].Parent)];
		vec3 axis = glm::cross(above, bone);
		float bent = std::atan2(glm::length(axis), glm::dot(above, bone));
		if (bent > glm::radians(8.0f)) // It rests a little bent, which says best around what.
		{
			axis = glm::normalize(axis);
			if (glm::dot(glm::cross(axis, bone), towards) < -0.3f)
			{
				axis = -axis;
				bent = -bent;
			}
		}
		else
		{
			bent = 0;
			axis = glm::cross(bone, towards);
			axis = glm::length(axis) > 0.2f ? glm::normalize(axis) : NormalizedOr(glm::cross(bone, s_Up), Across(bone));
		}
		const float from = -bent - glm::radians(3.0f), to = std::max(glm::radians(most) - bent, from + 0.1f);
		const vec3 side = Beside(bone, axis);
		Take(number, {axis, side}, {axis, glm::angleAxis((from + to) / 2, axis) * side});
		m_Parts[number].IsHinge = true;
		m_Parts[number].Swing = m_Parts[number].Aside = glm::radians(5.0f);
		m_Parts[number].Twist = (to - from) / 2;
	}

	void Bend(size_t number)
	{
		const RagdollPart& part = m_Parts[number];
		const vec3 bone = m_Bones[number];
		const RagdollPlace above = m_Parts[static_cast<size_t>(part.Parent)].Place;
		vec3 out = At(JointOf(number)) - At(JointOf(0)); // To its own side of the body.
		out.y = 0;
		out = NormalizedOr(out - m_Front * glm::dot(out, m_Front), glm::cross(s_Up, m_Front));
		if (part.Place == above && part.Place != RagdollPlace::Spine && part.Place != RagdollPlace::Neck &&
			part.Place != RagdollPlace::Other)
		{
			Swing(number, bone, m_Front, 8, 8, 10); // A second bone of the same thigh.
			return;
		}
		switch (part.Place)
		{
		case RagdollPlace::Hips:
		case RagdollPlace::Spine:
			Swing(number, bone, m_Front, 22, 15, 15);
			break;
		case RagdollPlace::Neck:
			Swing(number, bone, m_Front, 25, 20, 25);
			break;
		case RagdollPlace::Head:
			Swing(number, bone, m_Front, 35, 25, 35);
			break;
		case RagdollPlace::Collar:
			Swing(number, bone, s_Up, 10, 10, 5);
			break;
		case RagdollPlace::UpperArm:
			Swing(number, out * 0.75f + m_Front * 0.45f - s_Up * 0.35f, s_Up, 85, 70, 55);
			break;
		case RagdollPlace::Forearm:
			Hinge(number, m_Front, 145);
			break;
		case RagdollPlace::Hand:
			Swing(number, bone, m_Front, 45, 45, 40);
			break;
		case RagdollPlace::Thigh:
			Swing(number, m_Front * 0.5f - s_Up * 0.85f + out * 0.1f, m_Front, 65, 35, 25);
			break;
		case RagdollPlace::Shin:
			Hinge(number, -m_Front, 140);
			break;
		case RagdollPlace::Foot:
			Swing(number, bone, s_Up, 35, 15, 15);
			break;
		case RagdollPlace::Other:
			if (above == RagdollPlace::Hand)
				Swing(number, bone, m_Front, 5, 5, 5); // It is held.
			else
				Swing(number, bone, m_Front, 40, 40, 25);
			break;
		}
	}

	const std::vector<SkeletonJoint>& m_Joints;
	std::vector<Wish> m_Wishes; // Of each joint.
	std::vector<bool> m_IsFound, m_CanBePart;
	std::vector<std::vector<vec3>> m_Points; // Of each joint.
	std::vector<mat4> m_Rest;
	std::vector<quat> m_Turns;
	std::vector<std::vector<size_t>> m_Children;
	Bounds m_Box;
	float m_Height = 0;

	std::vector<RagdollPart> m_Parts;
	std::vector<int> m_PartOf;
	std::vector<std::vector<size_t>> m_Below; // The parts that hang on each part.
	std::vector<float> m_Reach;               // How far it goes on from there.
	std::vector<vec3> m_Bones;                // Where each part points.
	std::vector<RagdollPlace> m_FoundPlaces;
	vec3 m_Front{0, 0, 1};
};

} // namespace

quat TurnOf(const RagdollPart::Frame& frame)
{
	return glm::normalize(glm::quat_cast(mat3(frame.Axis, glm::cross(frame.Side, frame.Axis), frame.Side)));
}

RagdollPart::Frame FrameOf(const quat& turn)
{
	return {turn * vec3(1, 0, 0), turn * vec3(0, 0, 1)};
}

RagdollPartValues ValuesOf(const RagdollPart& part)
{
	const auto rounded = [](float value) { return std::round(value * 1000) / 1000; }; // Nobody wants 21.999998.
	const Collider& solid = part.Solid;
	const bool isBox = solid.Shape == ColliderShape::Box;
	// What the other shape would be begins as large as this one.
	const float radius = isBox ? (solid.Size.x + solid.Size.z) / 4 : solid.Radius;
	const float height = isBox ? std::max(solid.Size.y, radius * 2) : solid.Height;
	return {.Place = part.Place,
		.Shape = isBox ? RagdollPartShape::Box : RagdollPartShape::Capsule,
		.Radius = radius,
		.Height = height,
		.Size = isBox ? solid.Size : vec3(radius * 2, height, radius * 2),
		.Position = part.At.Position,
		.Rotation = part.At.Rotation,
		.Share = rounded(part.Share * 100),
		.Towards = TurnOf(part.OfParent),
		.Swing = rounded(glm::degrees(part.Swing)),
		.Aside = rounded(glm::degrees(part.Aside)),
		.Twist = rounded(glm::degrees(part.Twist))};
}

int RagdollShape::Find(std::string_view joint) const
{
	const int number = Bones->Find(joint);
	const auto found = std::ranges::find(Parts, number, &RagdollPart::Joint);
	return number < 0 || found == Parts.end() ? -1 : static_cast<int>(found - Parts.begin());
}

std::vector<mat4> RestOf(const Skeleton& skeleton)
{
	std::vector<mat4> places(skeleton.Joints.size());
	for (size_t i = 0; i < places.size(); i++)
	{
		const SkeletonJoint& joint = skeleton.Joints[i];
		const mat4 local = ToMatrix(joint.Rest);
		places[i] = joint.Parent < 0 ? local : places[static_cast<size_t>(joint.Parent)] * local;
	}
	return places;
}

RagdollPlace PlaceByName(std::string_view joint)
{
	std::string name; // "mixamorig:LeftUpLeg", "upper_arm.L", "Bip01 R Calf": only their letters count.
	for (const char letter : joint)
		if ((letter >= 'a' && letter <= 'z') || (letter >= 'A' && letter <= 'Z'))
			name += static_cast<char>(letter | 0x20);
	struct Word
	{
		std::string_view Text;
		RagdollPlace Place;
	};
	// The first that is in it counts, so what is a part of others comes after them.
	static constexpr Word s_Words[] = {{"forearm", RagdollPlace::Forearm}, {"lowerarm", RagdollPlace::Forearm},
		{"elbow", RagdollPlace::Forearm}, {"upperarm", RagdollPlace::UpperArm}, {"uparm", RagdollPlace::UpperArm},
		{"clav", RagdollPlace::Collar}, {"collar", RagdollPlace::Collar}, {"shoulder", RagdollPlace::Collar},
		{"hand", RagdollPlace::Hand}, {"wrist", RagdollPlace::Hand}, {"palm", RagdollPlace::Hand},
		{"thigh", RagdollPlace::Thigh}, {"upleg", RagdollPlace::Thigh}, {"upperleg", RagdollPlace::Thigh},
		{"shin", RagdollPlace::Shin}, {"calf", RagdollPlace::Shin}, {"lowerleg", RagdollPlace::Shin},
		{"knee", RagdollPlace::Shin}, {"foot", RagdollPlace::Foot}, {"ankle", RagdollPlace::Foot},
		{"pelvis", RagdollPlace::Hips}, {"hip", RagdollPlace::Hips}, {"spine", RagdollPlace::Spine},
		{"chest", RagdollPlace::Spine}, {"torso", RagdollPlace::Spine}, {"abdomen", RagdollPlace::Spine},
		{"stomach", RagdollPlace::Spine}, {"waist", RagdollPlace::Spine}, {"neck", RagdollPlace::Neck},
		{"head", RagdollPlace::Head}, {"armature", RagdollPlace::Other}, {"armo", RagdollPlace::Other},
		{"arm", RagdollPlace::UpperArm}, {"leg", RagdollPlace::Shin}};
	for (const Word& word : s_Words)
		if (name.find(word.Text) != std::string::npos)
			return word.Place;
	return RagdollPlace::Other;
}

JointPoints PointsOf(const Mesh& mesh, const Skeleton& skeleton)
{
	const std::vector<mat4> rest = RestOf(skeleton);
	const std::vector<int> numbers = BindSkin(mesh.SkinJoints, skeleton);
	std::vector<mat4> places;
	for (size_t i = 0; i < numbers.size(); i++)
		places.push_back(PlaceOf(mesh.SkinJoints[i], numbers[i], rest));
	std::vector<std::vector<uint32_t>> followers(skeleton.Joints.size());
	std::vector<int> bound(skeleton.Joints.size());
	for (size_t i = 0; i < mesh.Skin.size() && i < mesh.Positions.size(); i++)
	{
		const VertexSkin& skin = mesh.Skin[i];
		const size_t most = std::ranges::max_element(skin.Weights) - skin.Weights.begin();
		const uint16_t joint = skin.Joints[most];
		if (skin.Weights[most] == 0 || joint >= numbers.size() || numbers[joint] < 0)
			continue;
		const auto number = static_cast<size_t>(numbers[joint]);
		followers[number].push_back(static_cast<uint32_t>(i));
		bound[number] = joint;
	}
	JointPoints out(skeleton.Joints.size());
	for (size_t i = 0; i < out.size(); i++)
	{
		const size_t every = followers[i].size() / s_MostPoints + 1;
		for (size_t k = 0; k < followers[i].size(); k += every)
			if (const vec3 point(places[static_cast<size_t>(bound[i])] * vec4(mesh.Positions[followers[i][k]], 1));
				IsSound(point))
				out[i].push_back(point);
	}
	return out;
}

Result<RagdollShape> MeasureRagdoll(std::shared_ptr<const Skeleton> skeleton,
	std::span<const std::shared_ptr<const JointPoints>> meshes, const std::vector<bool>& isThere,
	std::span<const RagdollChange> changes)
{
	std::vector<std::vector<vec3>> points(skeleton->Joints.size());
	for (const std::shared_ptr<const JointPoints>& mesh : meshes)
		for (size_t i = 0; i < points.size(); i++)
			if (isThere[i])
				points[i].insert(points[i].end(), (*mesh)[i].begin(), (*mesh)[i].end());
	Finder finder(*skeleton, std::move(points), WishesOf(*skeleton, changes));
	if (finder.IsEmpty())
		return Error{"nothing that it shows follows the joints of its skeleton, so there is nothing that could fall"};
	RagdollShape shape = finder.Find();
	if (shape.Parts.empty())
		return Error{"its meshes have too few corners to tell how large its parts are"};
	shape.Bones = std::move(skeleton);
	PutAll(shape, changes);
	return shape;
}

bool IsOnlyHeld(const JointPoints& mesh, const Skeleton& skeleton)
{
	std::vector<bool> isBelowHand(skeleton.Joints.size());
	bool isEmpty = true;
	for (size_t i = 0; i < skeleton.Joints.size(); i++)
	{
		if (const int parent = skeleton.Joints[i].Parent; parent >= 0)
		{
			const auto above = static_cast<size_t>(parent);
			isBelowHand[i] = isBelowHand[above] || PlaceByName(skeleton.Joints[above].Name) == RagdollPlace::Hand;
		}
		if (mesh[i].empty())
			continue;
		if (!isBelowHand[i])
			return false;
		isEmpty = false;
	}
	return !isEmpty;
}

static Result<std::shared_ptr<const RagdollShape>> Find(const World& world, AssetView& assets, Entity entity,
	std::span<const mat4> places, bool isEmptyHanded, const std::vector<RagdollChange>* parts = nullptr)
{
	const Animator* animator = world.TryGet<Animator>(entity);
	if (!animator)
		return Error{"it has no Animator beside it, whose joints it could move"};
	if (!animator->Skeleton)
		return Error{"its Animator has no Skeleton"};
	const Result<std::shared_ptr<const Skeleton>> skeleton = assets.Load<Skeleton>(animator->Skeleton);
	if (!skeleton)
		return Error{"the Skeleton of its Animator cannot be read"};
	std::vector<AssetId> meshes;
	std::vector<Entity> below{entity};
	for (size_t i = 0; i < below.size(); i++)
	{
		if (i > 0 && world.Has<Animator>(below[i])) // From here on it is somebody else.
			continue;
		if (const MeshRenderer* renderer = world.TryGet<MeshRenderer>(below[i]); renderer && renderer->Mesh)
			meshes.push_back(renderer->Mesh);
		const std::vector<Entity>& children = world.ChildrenOf(below[i]);
		below.insert(below.end(), children.begin(), children.end());
	}
	std::vector<bool> isThere((*skeleton)->Joints.size(), true);
	if (places.size() == isThere.size())
	{
		const std::vector<mat4> rest = RestOf(**skeleton);
		for (size_t i = 0; i < places.size(); i++)
			isThere[i] = Largest(ScaleOf(places[i])) >= Largest(ScaleOf(rest[i])) * s_Hidden;
	}
	if (const Ragdoll* own = world.TryGet<Ragdoll>(entity); own && !parts)
		parts = &own->Parts;
	return assets.Kept<RagdollShapes>().Get(animator->Skeleton, meshes, std::move(isThere), isEmptyHanded,
		parts ? std::span<const RagdollChange>(*parts) : std::span<const RagdollChange>());
}

Result<std::shared_ptr<const RagdollShape>> FindRagdoll(const World& world, AssetView& assets, Entity entity,
	std::span<const mat4> places, const std::vector<RagdollChange>* parts)
{
	return Find(world, assets, entity, places, false, parts);
}

Result<std::shared_ptr<const RagdollShape>> FindHitParts(
	const World& world, AssetView& assets, Entity entity, std::span<const mat4> places)
{
	return Find(world, assets, entity, places, true);
}

Result<float> RagdollScale(const mat4& worldFromModel)
{
	const vec3 scale = ScaleOf(worldFromModel);
	const float most = Largest(scale), least = std::min({scale.x, scale.y, scale.z});
	if (!IsSound(vec3(worldFromModel[3])) || !IsSound(scale))
		return Error{"it is nowhere where anything can be"};
	if (most < 1e-2f)
		return Error{"it is scaled to next to nothing"};
	if (most - least > most * 0.02f)
		return Error{"it is stretched one way more than another"};
	if (glm::determinant(mat3(worldFromModel)) < 0)
		return Error{"it is mirrored by a scale below 0"};
	return (scale.x + scale.y + scale.z) / 3;
}

RagdollShapes::Found RagdollShapes::Get(AssetId skeleton, std::span<const AssetId> meshes, std::vector<bool> isThere,
	bool isEmptyHanded, std::span<const RagdollChange> changes)
{
	if (m_Revision != m_Assets.Revision())
	{
		m_Revision = m_Assets.Revision();
		m_Points.clear();
		m_Shapes.clear();
	}
	const auto bones = m_Assets.Load<Skeleton>(skeleton);
	if (!bones)
		return bones.GetError();
	std::string key = std::format("{}", skeleton.Value);
	std::vector<std::shared_ptr<const JointPoints>> points;
	for (const AssetId mesh : meshes)
	{
		std::shared_ptr<const JointPoints> of = PointsOf(mesh, skeleton);
		if (!of || (isEmptyHanded && IsOnlyHeld(*of, **bones)))
			continue;
		points.push_back(std::move(of));
		key += std::format(" {}", mesh.Value);
	}
	// Joints that nothing follows make no difference. So whoever drops a weapon and falls was measured when they were
	// shot at, and does not have to be again.
	for (size_t i = 0; i < isThere.size(); i++)
		isThere[i] = isThere[i] || std::ranges::all_of(points, [&](const auto& of) { return (*of)[i].empty(); });
	key += ' ';
	for (const bool is : isThere)
		key += is ? '1' : '0';
	for (const RagdollChange& change : changes)
		key += std::format(" {} {}", change.Joint, WriteJson(change.Values, JsonStyle::Compact));
	if (const auto found = m_Shapes.find(key); found != m_Shapes.end())
		return found->second;

	// To find the parts takes much longer than to give them other numbers, and only few changes make others of them.
	const auto isAboutParts = [](const Json::Member& value) { return value.Name == "IsPart" || value.Name == "Place"; };
	std::vector<RagdollChange> ofParts;
	bool isMore = false;
	for (const RagdollChange& change : changes)
	{
		Json values = change.Values;
		if (values.IsObject())
			isMore |=
				std::erase_if(values.AsObject(), [&](const Json::Member& each) { return !isAboutParts(each); }) > 0;
		ofParts.push_back({change.Joint, std::move(values)});
	}
	const auto measure = [&]() -> Found
	{
		if (!isMore)
		{
			Result<RagdollShape> shape = MeasureRagdoll(*bones, points, isThere, changes);
			return shape ? Found(std::make_shared<const RagdollShape>(shape.Take())) : Found(shape.GetError());
		}
		std::erase_if(ofParts,
			[](const RagdollChange& change) { return !change.Values.IsObject() || change.Values.AsObject().empty(); });
		const Found first = Get(skeleton, meshes, isThere, isEmptyHanded, ofParts);
		if (!first)
			return first;
		RagdollShape shape = **first;
		PutAll(shape, changes);
		return std::make_shared<const RagdollShape>(std::move(shape));
	};
	const Found found = measure();
	if (m_Shapes.size() >= s_MostShapes)
		m_Shapes.clear();
	m_Shapes.emplace(std::move(key), found);
	return found;
}

std::shared_ptr<const JointPoints> RagdollShapes::PointsOf(AssetId mesh, AssetId skeleton)
{
	const auto [found, isNew] = m_Points.try_emplace(std::format("{} {}", mesh.Value, skeleton.Value));
	if (!isNew)
		return found->second;
	const auto shown = m_Assets.Load<Mesh>(mesh);
	const auto bones = m_Assets.Load<Skeleton>(skeleton);
	if (shown && bones && !(*shown)->Skin.empty())
		found->second = std::make_shared<const JointPoints>(Engine::PointsOf(**shown, **bones));
	return found->second;
}

} // namespace Engine
