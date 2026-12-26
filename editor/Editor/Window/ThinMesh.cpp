#include "Editor/Window/ThinMesh.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace Engine::Editor::Ui
{

namespace
{

// Along the longest side of the mesh. There are as many at first as the picture has pixels, and where they are larger
// than four of those one would see it.
constexpr uint32_t s_MostCells = 256, s_FewestCells = 64;
constexpr double s_LargestChange = 0.1; // Of the area of all triangles.

struct Corners
{
	std::vector<uint32_t> Left;      // Those that are left, by their numbers in the whole mesh.
	std::vector<uint32_t> Places;    // Where each of those lies now: at the first corner in its cell, so nothing tears.
	std::vector<uint32_t> InsteadOf; // For each corner of the mesh, which one of those that are left is there for it.
};

// None are left: there would be more than `most`.
Corners Choose(const Mesh& mesh, uint32_t cells, size_t most)
{
	const vec3 low = mesh.Box.Min, size = mesh.Box.Max - low;
	const float perMetre = float(cells) / std::max({size.x, size.y, size.z, 1e-20f});
	const float perTexture = float(cells) / 8; // Coarse, but no triangle reaches from one edge of a texture to another.
	std::unordered_map<uint64_t, uint32_t> places, found;
	Corners out;
	out.InsteadOf.resize(mesh.Positions.size());
	for (uint32_t i = 0; i < mesh.Positions.size(); i++)
	{
		const glm::uvec3 cell((mesh.Positions[i] - low) * perMetre);
		uint64_t key = (uint64_t(cell.x & 1023) * 1024 + uint64_t(cell.y & 1023)) * 1024 + uint64_t(cell.z & 1023);
		const uint32_t place = places.try_emplace(key, i).first->second;
		if (!mesh.Uvs.empty())
		{
			const ivec2 at(glm::floor(mesh.Uvs[i] * perTexture));
			key = key * 65536 + uint64_t(at.x & 255) * 256 + uint64_t(at.y & 255);
		}
		if (!mesh.Normals.empty())
			for (int axis = 0; axis < 3; axis++)
				key = key * 2 + (mesh.Normals[i][axis] < 0 ? 1 : 0);
		const auto [left, isNew] = found.try_emplace(key, uint32_t(out.Left.size()));
		if (isNew && out.Left.size() == most)
			return {};
		if (isNew)
		{
			out.Left.push_back(i);
			out.Places.push_back(place);
		}
		out.InsteadOf[i] = left->second;
	}
	return out;
}

double AreaOf(const Mesh& mesh)
{
	double area = 0;
	for (size_t i = 0; i + 2 < mesh.Indices.size(); i += 3)
	{
		const vec3 a = mesh.Positions[mesh.Indices[i]], b = mesh.Positions[mesh.Indices[i + 1]],
				   c = mesh.Positions[mesh.Indices[i + 2]];
		area += glm::length(glm::cross(b - a, c - a));
	}
	return area / 2;
}

} // namespace

std::shared_ptr<const Mesh> Thinned(std::shared_ptr<const Mesh> mesh, size_t mostCorners)
{
	if (mesh->Positions.size() <= mostCorners || mesh->Box.IsEmpty())
		return mesh;
	Corners corners;
	for (uint32_t cells = s_MostCells; corners.Left.empty(); cells /= 2)
	{
		if (cells < s_FewestCells)
			return mesh;
		corners = Choose(*mesh, cells, mostCorners);
	}

	const auto thin = std::make_shared<Mesh>();
	const auto take = [&](const auto& from, auto& to)
	{
		for (const uint32_t corner : from.empty() ? std::vector<uint32_t>() : corners.Left)
			to.push_back(from[corner]);
	};
	for (const uint32_t corner : corners.Places)
		thin->Positions.push_back(mesh->Positions[corner]);
	take(mesh->Normals, thin->Normals);
	take(mesh->Tangents, thin->Tangents);
	take(mesh->Uvs, thin->Uvs);
	take(mesh->SecondUvs, thin->SecondUvs);
	take(mesh->Colors, thin->Colors);
	take(mesh->Skin, thin->Skin);
	for (MeshPart part : mesh->Parts)
	{
		const size_t end = size_t(part.FirstIndex) + part.IndexCount;
		const auto first = static_cast<uint32_t>(thin->Indices.size());
		for (size_t i = part.FirstIndex; i + 2 < end; i += 3)
		{
			const uint32_t a = corners.InsteadOf[mesh->Indices[i]], b = corners.InsteadOf[mesh->Indices[i + 1]],
						   c = corners.InsteadOf[mesh->Indices[i + 2]];
			const uint32_t atA = corners.Places[a], atB = corners.Places[b], atC = corners.Places[c];
			if (atA != atB && atB != atC && atC != atA) // Otherwise nothing of the triangle is left.
				thin->Indices.insert(thin->Indices.end(), {a, b, c});
		}
		part.FirstIndex = first;
		part.IndexCount = static_cast<uint32_t>(thin->Indices.size()) - first;
		thin->Parts.push_back(part);
	}
	const double before = AreaOf(*mesh);
	if (!(std::abs(AreaOf(*thin) - before) <= s_LargestChange * before)) // What is smaller than a cell is gone.
		return mesh;
	thin->SkinJoints = mesh->SkinJoints;
	thin->Box = mesh->Box;
	return thin;
}

} // namespace Engine::Editor::Ui
