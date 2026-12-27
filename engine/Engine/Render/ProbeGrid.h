#pragma once
// Where the probes of a volume stand: the box is cut into cells, and one stands in the middle of each. So none stands
// on the sides of the box, where the ground and the outer walls are when it is as large as the scene.
#include "Engine/Math/Bounds.h"
#include "Engine/Math/Math.h"

namespace Engine
{

inline constexpr uint32_t s_MostProbesInBox = 16384;

struct ProbeGrid
{
	uvec3 Count{1};          // Along each side.
	vec3 Spacing{1.0f};      // Metres between two of them.
	mat4 WorldFromBox{1.0f}; // Without any stretching. The origin is the first probe's place.

	bool operator==(const ProbeGrid&) const = default;
	uint32_t Probes() const { return Count.x * Count.y * Count.z; }
	vec3 Size() const { return vec3(Count) * Spacing; } // Of the box.
	mat4 GridFromWorld() const;                         // To numbers of probes, 0 to Count - 1.
	vec3 PlaceOf(uvec3 cell) const { return vec3(WorldFromBox * vec4(vec3(cell) * Spacing, 1)); }
	Bounds Box() const; // Around the whole box, in the world.
	// So wide the triangles of ground in it may be, in metres: fine enough for all that its probes know of it. In wide
	// low boxes they are so coarse that there is hardly ever more ground than there may be at once (GroundCut).
	float GroundWidth() const;
};

// `size`: of the box around the place, in metres before its scale. `spacing`: at most so many metres between two
// probes, or more if there would be more than `most` then.
ProbeGrid MakeProbeGrid(const mat4& worldFromLocal, vec3 size, float spacing, uint32_t most);

// So many cells of this size, around the same place.
ProbeGrid PlaceProbeGrid(const mat4& worldFromLocal, uvec3 count, vec3 spacing);

// The numbers of all probes whose sight something in this box of the world can matter to: they know the places as far
// as their neighbours, and of each how far before a surface it lies.
struct ProbeRange
{
	uvec3 First{0};
	uvec3 End{0}; // One beyond the last. No larger than First: none.
	bool IsEmpty() const { return !(First.x < End.x && First.y < End.y && First.z < End.z); }
};
ProbeRange ProbesNear(const ProbeGrid& grid, const Bounds& box);

} // namespace Engine
