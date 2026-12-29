// Moves the vertices of meshes that are bound to joints, or that somebody has set (MeshShape), once for each picture:
// whatever draws them then finds them as it finds those of any other mesh.
#include "SharedTypes.hlsli"

[[vk::push_constant]] ConstantBuffer<SkinPush> g_Push;
ByteAddressBuffer g_Positions : register(t0);
ByteAddressBuffer g_Attributes : register(t1);
ByteAddressBuffer g_Weights : register(t2); // For each vertex four numbers of joints and four weights, 16 bits each.
StructuredBuffer<JointMatrix> g_Joints : register(t3);
StructuredBuffer<ShapeVertex> g_Shape : register(t4);
RWByteAddressBuffer g_MovedPositions : register(u0);
RWByteAddressBuffer g_MovedAttributes : register(u1);

static const uint AttributesSize = 36;

float3 UnpackUnit(uint2 packed) // Three of four signed 16-bit numbers.
{
	const int3 whole = int3(int(packed.x << 16) >> 16, int(packed.x) >> 16, int(packed.y << 16) >> 16);
	return max(float3(whole) / 32767, -1);
}

uint2 PackUnit(float3 value, uint last) // `last` is the fourth, in the upper half already.
{
	const int3 whole = int3(round(clamp(value, -1, 1) * 32767));
	return uint2((uint(whole.x) & 0xffff) | (uint(whole.y) << 16), (uint(whole.z) & 0xffff) | (last & 0xffff0000));
}

float3 Direct(float3 v, float3 otherwise)
{
	const float squared = dot(v, v);
	return squared > 1e-20 && squared < 1e30 ? v / sqrt(squared) : otherwise; // Also for what is no number.
}

struct Moved // From where a vertex is in its mesh to where it is in the model.
{
	float4 Rows[3];
	float3 Place;
	uint To; // Its number among all that are moved.
};

Moved Move(uint vertex, uint character)
{
	const uint4 weights = g_Weights.Load4(vertex * 16);
	const uint firstJoint = g_Push.FirstJoint + character * g_Push.JointCount;
	Moved moved;
	moved.Rows[0] = moved.Rows[1] = moved.Rows[2] = float4(0, 0, 0, 0);
	for (uint i = 0; i < 4; i++)
	{
		const uint shift = (i & 1) * 16;
		const float weight = float((weights[2 + i / 2] >> shift) & 0xffff) / 65535;
		if (weight == 0)
			continue;
		const JointMatrix joint = g_Joints[firstJoint + ((weights[i / 2] >> shift) & 0xffff)];
		moved.Rows[0] += joint.Row0 * weight;
		moved.Rows[1] += joint.Row1 * weight;
		moved.Rows[2] += joint.Row2 * weight;
	}
	const float4 position = float4(asfloat(g_Positions.Load3(vertex * 12)), 1);
	moved.Place = float3(dot(moved.Rows[0], position), dot(moved.Rows[1], position), dot(moved.Rows[2], position));
	moved.To = g_Push.FirstVertex + character * g_Push.VertexCount + vertex;
	return moved;
}

[numthreads(64, 1, 1)] void SkinMain(uint3 id : SV_DispatchThreadID)
{
	const uint vertex = id.x;
	if (vertex >= g_Push.VertexCount)
		return;
	const Moved moved = Move(vertex, id.y);
	const float4 rows[3] = moved.Rows;
	const uint from = vertex * AttributesSize;
	const uint4 directions = g_Attributes.Load4(from);
	const float3 normal = UnpackUnit(directions.xy), tangent = UnpackUnit(directions.zw);
	// A normal stays at right angles to its surface when that is stretched, as the cofactors have it.
	const float3 movedNormal = float3(dot(cross(rows[1].xyz, rows[2].xyz), normal),
		dot(cross(rows[2].xyz, rows[0].xyz), normal), dot(cross(rows[0].xyz, rows[1].xyz), normal));
	const float3 movedTangent =
		float3(dot(rows[0].xyz, tangent), dot(rows[1].xyz, tangent), dot(rows[2].xyz, tangent));

	const uint to = moved.To;
	g_MovedPositions.Store3(to * 12, asuint(moved.Place));
	g_MovedAttributes.Store4(to * AttributesSize,
		uint4(PackUnit(Direct(movedNormal, normal), directions.y), PackUnit(Direct(movedTangent, tangent), directions.w)));
	g_MovedAttributes.Store4(to * AttributesSize + 16, g_Attributes.Load4(from + 16));
	g_MovedAttributes.Store(to * AttributesSize + 32, g_Attributes.Load(from + 32));
}

// Only where they are, for whoever wants to know where they were.
[numthreads(64, 1, 1)] void PlaceMain(uint3 id : SV_DispatchThreadID)
{
	if (id.x >= g_Push.VertexCount)
		return;
	const Moved moved = Move(id.x, id.y);
	g_MovedPositions.Store3(moved.To * 12, asuint(moved.Place));
}

// The vertices are given, and all else is that of the mesh.
[numthreads(64, 1, 1)] void ShapeMain(uint3 id : SV_DispatchThreadID)
{
	const uint vertex = id.x;
	if (vertex >= g_Push.VertexCount)
		return;
	const ShapeVertex shape = g_Shape[g_Push.FirstJoint + vertex];
	const uint from = vertex * AttributesSize, to = g_Push.FirstVertex + vertex;
	const uint4 directions = g_Attributes.Load4(from);
	const float3 ownNormal = UnpackUnit(directions.xy), ownTangent = UnpackUnit(directions.zw);
	const float3 normal = Direct(shape.Normal.xyz, ownNormal), tangent = Direct(shape.Tangent.xyz, ownTangent);
	const uint side = shape.Tangent.w == 0 ? directions.w : shape.Tangent.w < 0 ? 0x80010000 : 0x7fff0000;
	// At right angles to each other, whichever of them is new.
	const float3 along = Direct(tangent - normal * dot(normal, tangent), tangent);
	g_MovedPositions.Store3(to * 12, asuint(shape.Position));
	g_MovedAttributes.Store4(
		to * AttributesSize, uint4(PackUnit(normal, directions.y), PackUnit(along, side)));
	g_MovedAttributes.Store4(to * AttributesSize + 16, g_Attributes.Load4(from + 16));
	g_MovedAttributes.Store(to * AttributesSize + 32, g_Attributes.Load(from + 32));
}
