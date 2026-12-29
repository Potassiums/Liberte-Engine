#include "Engine/Assets/Replacement.h"

#include "Engine/Animation/Skeleton.h"

#include <format>

namespace Engine
{

void Describe(StructBuilder<AssetReplacement>& type)
{
	type.Name("AssetReplacement");
	type.Field("Asset", &AssetReplacement::Asset, {.IsRequired = true, .AssetKind = AnyAssetKind});
	type.Field("By", &AssetReplacement::By,
		{.Note = "Takes its place wherever it is used. A model can also replace a mesh",
			.IsRequired = true,
			.AssetKind = AnyAssetKind});
}

std::optional<std::string> WhyNotReplace(const AssetEntry& asset, const AssetEntry& by)
{
	if (asset.Id == by.Id)
		return std::format("'{}' cannot replace itself", asset.Name);
	if (asset.Whole == by.Id)
		return std::format("'{}' cannot replace '{}', which is a part of it", by.Name, asset.Name);
	if (asset.Kind == by.Kind || (asset.Kind == Mesh::s_AssetKind && by.Kind == Model::s_AssetKind))
		return {};
	return std::format("'{}' is an asset of type {} and cannot replace '{}', which is of type {}", by.Name, by.Kind,
		asset.Name, asset.Kind);
}

namespace
{

// `to` has `before` vertices without what `from` brings: such lists are filled up.
template <class T>
void Append(std::vector<T>& to, const std::vector<T>& from, size_t before, size_t count, T otherwise)
{
	if (to.empty() && from.empty())
		return;
	to.resize(before, otherwise);
	to.insert(to.end(), from.begin(), from.end());
	to.resize(before + count, otherwise);
}

void Move(Mesh& mesh, const mat4& place)
{
	const mat3 turn(place);
	const mat3 normals = glm::determinant(turn) != 0 ? glm::transpose(glm::inverse(turn)) : turn;
	const auto direction = [](vec3 v, vec3 otherwise)
	{
		const float length = glm::length(v);
		return length > 0 ? v / length : otherwise;
	};
	for (vec3& position : mesh.Positions)
		position = vec3(place * vec4(position, 1));
	for (vec3& normal : mesh.Normals)
		normal = direction(normals * normal, vec3(0, 1, 0));
	const float side = glm::determinant(turn) < 0 ? -1.0f : 1.0f;
	for (vec4& tangent : mesh.Tangents)
		tangent = vec4(direction(turn * vec3(tangent), vec3(1, 0, 0)), tangent.w * side);
	if (side < 0) // Mirrored, so the corners of each triangle go the other way around.
		for (size_t i = 0; i + 2 < mesh.Indices.size(); i += 3)
			std::swap(mesh.Indices[i + 1], mesh.Indices[i + 2]);
}

} // namespace

Result<std::shared_ptr<const Mesh>> ToOneMesh(AssetView& assets, const Model& model)
{
	std::shared_ptr<const Skeleton> skeleton;
	std::vector<mat4> rests;
	if (model.Skeleton)
	{
		Result<std::shared_ptr<const Skeleton>> loaded = assets.Load<Skeleton>(model.Skeleton);
		if (!loaded)
			return loaded.GetError();
		skeleton = loaded.Take();
		for (const SkeletonJoint& joint : skeleton->Joints)
			rests.push_back(joint.Parent < 0 ? ToMatrix(joint.Rest)
											 : rests[static_cast<size_t>(joint.Parent)] * ToMatrix(joint.Rest));
	}
	struct Placed
	{
		std::shared_ptr<const Mesh> Shape;
		mat4 Place;
		std::string Joint;
	};
	std::vector<Placed> all;
	std::vector<mat4> places;
	std::vector<std::string> joints; // That each node hangs on, itself or through one above it.
	bool isSkinned = false;
	for (const ModelNode& node : model.Nodes)
	{
		const size_t parent = static_cast<size_t>(std::max(node.Parent, 0));
		places.push_back(node.Parent < 0 ? ToMatrix(node.Place) : places[parent] * ToMatrix(node.Place));
		joints.push_back(!node.Joint.empty() ? node.Joint : node.Parent < 0 ? std::string() : joints[parent]);
		if (!node.Mesh)
			continue;
		Result<std::shared_ptr<const Mesh>> mesh = assets.Load<Mesh>(node.Mesh);
		if (!mesh)
			return mesh.GetError();
		isSkinned = isSkinned || !(*mesh)->Skin.empty();
		all.push_back({mesh.Take(), places.back(), joints.back()});
	}
	if (all.size() == 1 && (!all[0].Shape->Skin.empty() || all[0].Place == mat4(1.0f)))
		return all[0].Shape;

	auto out = std::make_shared<Mesh>();
	for (const Placed& placed : all)
	{
		Mesh mesh = *placed.Shape;
		if (mesh.Skin.empty()) // What follows joints stands where they are, wherever its node is.
			Move(mesh, placed.Place);
		const size_t before = out->Positions.size(), count = mesh.Positions.size();
		if (isSkinned && mesh.Skin.empty())
		{
			const int joint = skeleton ? std::max(skeleton->Find(placed.Joint), 0) : -1;
			const bool isThere = joint >= 0 && static_cast<size_t>(joint) < rests.size();
			mesh.SkinJoints.push_back({isThere ? skeleton->Joints[static_cast<size_t>(joint)].Name : "",
				isThere ? glm::inverse(rests[static_cast<size_t>(joint)]) : mat4(1.0f), {}});
			mesh.Skin.assign(count, {{0, 0, 0, 0}, {65535, 0, 0, 0}});
		}
		if (out->SkinJoints.size() + mesh.SkinJoints.size() > 65535)
			return Error{"the model has more joints than one mesh can have"};
		for (VertexSkin& skin : mesh.Skin)
			for (uint16_t& joint : skin.Joints)
				joint = static_cast<uint16_t>(joint + out->SkinJoints.size());
		Append(out->Positions, mesh.Positions, before, count, vec3(0));
		Append(out->Normals, mesh.Normals, before, count, vec3(0, 1, 0));
		Append(out->Tangents, mesh.Tangents, before, count, vec4(1, 0, 0, 1));
		Append(out->Uvs, mesh.Uvs, before, count, vec2(0));
		Append(out->SecondUvs, mesh.SecondUvs, before, count, vec2(0));
		Append(out->Colors, mesh.Colors, before, count, 0xffffffffu);
		Append(out->Skin, mesh.Skin, before, count, VertexSkin{});
		out->SkinJoints.insert(out->SkinJoints.end(), mesh.SkinJoints.begin(), mesh.SkinJoints.end());
		const auto firstIndex = static_cast<uint32_t>(out->Indices.size());
		for (const uint32_t index : mesh.Indices)
			out->Indices.push_back(static_cast<uint32_t>(before) + index);
		for (MeshPart part : mesh.Parts)
		{
			part.FirstIndex += firstIndex;
			part.Box = {};
			for (uint32_t i = 0; i < part.IndexCount; i++)
				part.Box.Add(out->Positions[out->Indices[part.FirstIndex + i]]);
			out->Box.Add(part.Box);
			out->Parts.push_back(part);
		}
	}
	MeasureSkin(*out);
	return std::shared_ptr<const Mesh>(std::move(out));
}

} // namespace Engine
