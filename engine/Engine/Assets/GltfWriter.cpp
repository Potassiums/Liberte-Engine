#include "Engine/Assets/GltfWriter.h"

#include "Engine/Assets/Material.h"
#include "Engine/Assets/Texture.h"
#include "Engine/Core/Json.h"
#include "Engine/Core/Product.h"

#include <algorithm>
#include <array>
#include <format>
#include <map>
#include <set>

namespace Engine
{

Result<GltfScene> ToGltfScene(AssetView& assets, const Model& model)
{
	GltfScene scene;
	if (model.Skeleton)
	{
		Result<std::shared_ptr<const Skeleton>> joints = assets.Load<Skeleton>(model.Skeleton);
		if (!joints)
			return joints.GetError();
		scene.Joints = joints.Take();
		scene.Sources.push_back(model.Skeleton);
	}
	for (const ModelNode& from : model.Nodes)
	{
		GltfNode node{.Name = from.Name, .Parent = from.Parent, .Place = from.Place, .Joint = from.Joint};
		if (from.Mesh)
		{
			Result<std::shared_ptr<const Mesh>> mesh = assets.Load<Mesh>(from.Mesh);
			if (!mesh)
				return mesh.GetError();
			node.Shape = mesh.Take();
			node.MeshName = assets.Find(from.Mesh)->Name;
			scene.Sources.push_back(from.Mesh);
		}
		scene.Nodes.push_back(std::move(node));
	}
	return scene;
}

namespace
{

Json Numbers(std::span<const float> values)
{
	Json out = Json::MakeArray();
	for (const float value : values)
		out.Append(value);
	return out;
}
template <class T>
Json NumbersOf(const T& value)
{
	return Numbers(std::span(&value[0], sizeof(T) / sizeof(float)));
}

class Writer
{
public:
	explicit Writer(AssetView& assets)
		: m_Assets(assets)
	{
	}

	Result<WrittenGltf> Write(const GltfScene& scene)
	{
		m_Scene = &scene;
		FindRests();
		// The joints come first, so that nothing else takes their names.
		const size_t bones = scene.Joints ? scene.Joints->Joints.size() : 0;
		const std::vector<const SkinJoint*> loose = FindLooseJoints(bones);
		const size_t joints = bones + loose.size();
		std::vector<Json> nodes;
		std::vector<std::vector<size_t>> children(joints + scene.Nodes.size());
		std::vector<size_t> tops;
		const auto hang = [&](size_t node, int parent)
		{ (parent < 0 ? tops : children[static_cast<size_t>(parent)]).push_back(node); };
		for (size_t i = 0; i < bones; i++)
		{
			const SkeletonJoint& joint = scene.Joints->Joints[i];
			nodes.push_back(MakeNode(joint.Name, joint.Rest));
			hang(i, joint.Parent);
		}
		for (size_t i = 0; i < loose.size(); i++)
		{
			nodes.push_back(MakeNode(loose[i]->Name, FromMatrix(glm::inverse(loose[i]->JointFromMesh))));
			hang(bones + i, -1);
		}
		for (size_t i = 0; i < scene.Nodes.size(); i++)
		{
			const GltfNode& from = scene.Nodes[i];
			const int joint = scene.Joints && !from.Joint.empty() ? scene.Joints->Find(from.Joint) : -1;
			Json node = MakeNode(from.Name,
				joint < 0 ? from.Place
						  : FromMatrix(glm::inverse(m_Rests[static_cast<size_t>(joint)]) * ToMatrix(from.Place)));
			if (from.Shape)
			{
				Result<int64_t> mesh = AddMesh(from);
				if (!mesh)
					return mesh.GetError();
				node.Set("mesh", *mesh);
				if (!from.Shape->Skin.empty())
					node.Set("skin", AddSkin(*from.Shape));
			}
			nodes.push_back(std::move(node));
			hang(joints + i, joint >= 0 ? joint : from.Parent < 0 ? -1 : static_cast<int>(joints) + from.Parent);
		}
		if (joints > 0 && m_Skins.empty())
			AddSkin({}); // Nothing else says that these nodes are joints.
		const auto indices = [](const std::vector<size_t>& all)
		{
			Json list = Json::MakeArray();
			for (const size_t one : all)
				list.Append(static_cast<int64_t>(one));
			return list;
		};
		for (size_t i = 0; i < nodes.size(); i++)
			if (!children[i].empty())
				nodes[i].Set("children", indices(children[i]));

		Json document = Json::MakeObject({{"asset", Json::MakeObject({{"version", "2.0"}, {"generator", ProductName}})},
			{"scene", 0}, {"scenes", Json::MakeArray({Json::MakeObject({{"nodes", indices(tops)}})})}});
		const auto put = [&](const char* name, std::vector<Json>& all)
		{
			if (all.empty())
				return;
			Json list = Json::MakeArray();
			for (Json& one : all)
				list.Append(std::move(one));
			document.Set(name, std::move(list));
		};
		if (!m_Extensions.empty())
		{
			Json used = Json::MakeArray();
			for (const std::string& name : m_Extensions)
				used.Append(name);
			document.Set("extensionsUsed", std::move(used));
		}
		put("nodes", nodes);
		put("meshes", m_Meshes);
		put("skins", m_Skins);
		put("materials", m_Materials);
		put("textures", m_Textures);
		put("images", m_Images);
		put("samplers", m_Samplers);
		put("accessors", m_Accessors);
		put("bufferViews", m_Views);
		if (!m_Binary.empty())
			document.Set("buffers",
				Json::MakeArray({Json::MakeObject({{"byteLength", static_cast<int64_t>(m_Binary.size())}})}));
		if (m_Binary.size() > 0xf0000000u)
			return Error{"the model is too large for a .glb file"};
		std::vector<AssetId> sources = scene.Sources;
		for (const auto* const read : {&m_MaterialOf, &m_TextureOf})
			for (const auto& [id, number] : *read)
				sources.push_back(id);
		return WrittenGltf{Pack(WriteJson(document, JsonStyle::Compact)), std::move(m_Slots), std::move(sources)};
	}

private:
	void FindRests()
	{
		if (!m_Scene->Joints)
			return;
		for (const SkeletonJoint& joint : m_Scene->Joints->Joints)
			m_Rests.push_back(joint.Parent < 0 ? ToMatrix(joint.Rest)
											   : m_Rests[static_cast<size_t>(joint.Parent)] * ToMatrix(joint.Rest));
	}

	// Joints that meshes follow though the skeleton does not have them, or there is none: of these the name is known,
	// by which a mesh finds them again, and the place that they had when it was bound to them.
	std::vector<const SkinJoint*> FindLooseJoints(size_t first)
	{
		std::vector<const SkinJoint*> loose;
		for (const GltfNode& node : m_Scene->Nodes)
			if (node.Shape)
				for (const SkinJoint& joint : node.Shape->SkinJoints)
					if ((!m_Scene->Joints || m_Scene->Joints->Find(joint.Name) < 0) &&
						m_LooseJoints.try_emplace(joint.Name, static_cast<int>(first + loose.size())).second)
						loose.push_back(&joint);
		return loose;
	}

	static Json MakeNode(const std::string& name, const Placement& place)
	{
		Json node = Json::MakeObject({{"name", name}});
		if (place.Position != vec3(0))
			node.Set("translation", NumbersOf(place.Position));
		if (place.Rotation != quat(1, 0, 0, 0))
			node.Set(
				"rotation", NumbersOf(vec4(place.Rotation.x, place.Rotation.y, place.Rotation.z, place.Rotation.w)));
		if (place.Scale != vec3(1))
			node.Set("scale", NumbersOf(place.Scale));
		return node;
	}

	// --- bytes ---

	int64_t AddView(std::span<const std::byte> bytes, int64_t target = 0)
	{
		m_Binary.resize((m_Binary.size() + 3) / 4 * 4);
		Json view = Json::MakeObject({{"buffer", 0}, {"byteOffset", static_cast<int64_t>(m_Binary.size())},
			{"byteLength", static_cast<int64_t>(bytes.size())}});
		if (target)
			view.Set("target", target);
		m_Binary.insert(m_Binary.end(), bytes.begin(), bytes.end());
		m_Views.push_back(std::move(view));
		return static_cast<int64_t>(m_Views.size() - 1);
	}

	static constexpr int64_t s_ByteCode = 5121, s_ShortCode = 5123, s_IntCode = 5125, s_FloatCode = 5126;
	static constexpr int64_t s_OfVertices = 34962, s_OfIndices = 34963;

	template <class T>
	int64_t AddList(const std::vector<T>& values, int64_t code, const char* shape, bool isNormalized = false,
		int64_t target = s_OfVertices)
	{
		Json accessor = Json::MakeObject({{"bufferView", AddView(std::as_bytes(std::span(values)), target)},
			{"componentType", code}, {"count", static_cast<int64_t>(values.size())}, {"type", shape}});
		if (isNormalized)
			accessor.Set("normalized", true);
		m_Accessors.push_back(std::move(accessor));
		return static_cast<int64_t>(m_Accessors.size() - 1);
	}

	std::vector<std::byte> Pack(const std::string& json) const
	{
		std::vector<std::byte> out;
		const auto number = [&](uint32_t value)
		{
			for (int shift = 0; shift < 32; shift += 8)
				out.push_back(std::byte(value >> shift & 0xff));
		};
		const auto filled = [](size_t size) { return static_cast<uint32_t>((size + 3) / 4 * 4); };
		const uint32_t text = filled(json.size()), binary = filled(m_Binary.size());
		number(0x46546c67); // "glTF"
		number(2);
		number(12 + 8 + text + (binary ? 8 + binary : 0));
		number(text);
		number(0x4e4f534a); // "JSON"
		const std::span<const std::byte> letters = std::as_bytes(std::span(json));
		out.insert(out.end(), letters.begin(), letters.end());
		out.resize(20 + text, std::byte(' '));
		if (binary)
		{
			number(binary);
			number(0x004e4942); // "BIN"
			out.insert(out.end(), m_Binary.begin(), m_Binary.end());
			out.resize(28 + text + binary);
		}
		return out;
	}

	// --- meshes ---

	Result<int64_t> AddMesh(const GltfNode& node)
	{
		const Mesh& mesh = *node.Shape;
		if (const auto known = m_MeshOf.find(&mesh); known != m_MeshOf.end())
			return known->second;
		Json primitives = Json::MakeArray();
		for (const MeshPart& part : mesh.Parts)
		{
			if (part.IndexCount == 0)
				continue;
			// A part has its own vertices in the file, in the order they had.
			const std::span<const uint32_t> corners = std::span(mesh.Indices).subspan(part.FirstIndex, part.IndexCount);
			std::vector<uint32_t> used(corners.begin(), corners.end());
			std::ranges::sort(used);
			used.erase(std::unique(used.begin(), used.end()), used.end());
			std::vector<uint32_t> indices;
			for (const uint32_t corner : corners)
				indices.push_back(static_cast<uint32_t>(std::ranges::lower_bound(used, corner) - used.begin()));
			const auto only = [&](const auto& all)
			{
				std::decay_t<decltype(all)> some;
				if (all.empty())
					return some;
				some.reserve(used.size());
				for (const uint32_t vertex : used)
					some.push_back(all[vertex]);
				return some;
			};
			Json attributes = Json::MakeObject();
			const std::vector<vec3> positions = only(mesh.Positions);
			attributes.Set("POSITION", AddList(positions, s_FloatCode, "VEC3"));
			Bounds box;
			for (const vec3 position : positions)
				box.Add(position);
			m_Accessors.back().Set("min", NumbersOf(box.Min));
			m_Accessors.back().Set("max", NumbersOf(box.Max));
			const auto add = [&](const char* name, const auto& all, int64_t code, const char* shape, bool isNormalized)
			{
				if (!all.empty())
					attributes.Set(name, AddList(only(all), code, shape, isNormalized));
			};
			add("NORMAL", mesh.Normals, s_FloatCode, "VEC3", false);
			add("TANGENT", mesh.Tangents, s_FloatCode, "VEC4", false);
			add("TEXCOORD_0", mesh.Uvs, s_FloatCode, "VEC2", false);
			if (std::ranges::any_of(mesh.SecondUvs, [](vec2 uv) { return uv != vec2(0); }))
				add("TEXCOORD_1", mesh.SecondUvs, s_FloatCode, "VEC2", false);
			if (std::ranges::any_of(mesh.Colors, [](uint32_t color) { return color != 0xffffffffu; }))
				add("COLOR_0", mesh.Colors, s_ByteCode, "VEC4", true);
			if (!mesh.Skin.empty())
			{
				std::vector<std::array<uint16_t, 4>> joints, weights;
				for (const uint32_t vertex : used)
				{
					joints.push_back(mesh.Skin[vertex].Joints);
					weights.push_back(mesh.Skin[vertex].Weights);
				}
				attributes.Set("JOINTS_0", AddList(joints, s_ShortCode, "VEC4"));
				attributes.Set("WEIGHTS_0", AddList(weights, s_ShortCode, "VEC4", true));
			}
			Json primitive = Json::MakeObject({{"attributes", std::move(attributes)},
				{"indices", AddList(indices, s_IntCode, "SCALAR", false, s_OfIndices)}});
			if (part.Material)
			{
				const Result<int64_t> material = AddMaterial(part.Material);
				if (!material)
					return material.GetError();
				primitive.Set("material", *material);
			}
			primitives.Append(std::move(primitive));
		}
		m_Meshes.push_back(Json::MakeObject(
			{{"name", node.MeshName.empty() ? node.Name : node.MeshName}, {"primitives", std::move(primitives)}}));
		return m_MeshOf[&mesh] = static_cast<int64_t>(m_Meshes.size() - 1);
	}

	int64_t AddSkin(const Mesh& mesh)
	{
		Json joints = Json::MakeArray();
		std::vector<mat4> matrices;
		std::set<int> used;
		for (const SkinJoint& joint : mesh.SkinJoints)
		{
			const auto loose = m_LooseJoints.find(joint.Name);
			const int number = loose != m_LooseJoints.end() ? loose->second : m_Scene->Joints->Find(joint.Name);
			used.insert(number);
			joints.Append(number);
			matrices.push_back(joint.JointFromMesh);
		}
		// All others as well, since programs forget those that no mesh follows.
		for (int joint = 0; joint < static_cast<int>(m_Rests.size()); joint++)
			if (!used.contains(joint))
			{
				joints.Append(joint);
				matrices.push_back(glm::inverse(m_Rests[static_cast<size_t>(joint)]));
			}
		m_Skins.push_back(Json::MakeObject({{"joints", std::move(joints)},
			{"inverseBindMatrices", AddList(matrices, s_FloatCode, "MAT4", false, 0)}}));
		return static_cast<int64_t>(m_Skins.size() - 1);
	}

	// --- materials ---

	Result<int64_t> AddMaterial(AssetId id)
	{
		if (const auto known = m_MaterialOf.find(id); known != m_MaterialOf.end())
			return known->second;
		const Result<std::shared_ptr<const Material>> loaded = m_Assets.Load<Material>(id);
		if (!loaded)
			return loaded.GetError();
		const Material& material = **loaded;
		std::string name = m_Assets.Find(id)->Name;
		const std::string first = name;
		for (int number = 2; !m_MaterialNames.insert(name).second; number++)
			name = std::format("{} {}", first, number);

		std::optional<Error> problem;
		const auto texture = [&](AssetId from, bool isOnSecondUv = false)
		{
			Json use;
			const Result<int64_t> index = from ? AddTexture(from) : Result<int64_t>(int64_t{-1});
			if (!index)
				problem = index.GetError();
			else if (*index >= 0)
			{
				use = Json::MakeObject({{"index", *index}});
				if (isOnSecondUv)
					use.Set("texCoord", 1);
				if (material.Tiling != vec2(1) || material.Offset != vec2(0) || material.Rotation != 0)
				{
					m_Extensions.insert("KHR_texture_transform");
					use.Set("extensions", Json::MakeObject({{"KHR_texture_transform",
											  Json::MakeObject({{"scale", NumbersOf(material.Tiling)},
												  {"offset", NumbersOf(material.Offset)},
												  {"rotation", glm::radians(material.Rotation)}})}}));
				}
			}
			return use;
		};
		const auto put = [](Json& object, const char* member, Json value)
		{
			if (!value.IsNull())
				object.Set(member, std::move(value));
		};
		Json surface = Json::MakeObject({{"baseColorFactor", NumbersOf(material.Color)},
			{"metallicFactor", material.Metallic}, {"roughnessFactor", material.Roughness}});
		put(surface, "baseColorTexture", texture(material.ColorTexture));
		put(surface, "metallicRoughnessTexture", texture(material.MetalRoughTexture));
		Json out = Json::MakeObject({{"name", name}, {"pbrMetallicRoughness", std::move(surface)}});
		if (Json normal = texture(material.NormalTexture); !normal.IsNull())
		{
			normal.Set("scale", material.NormalStrength);
			out.Set("normalTexture", std::move(normal));
		}
		if (Json occlusion = texture(material.OcclusionTexture, material.OcclusionOnSecondUv); !occlusion.IsNull())
		{
			occlusion.Set("strength", material.OcclusionStrength);
			out.Set("occlusionTexture", std::move(occlusion));
		}
		put(out, "emissiveTexture", texture(material.EmissionTexture));
		out.Set("emissiveFactor", NumbersOf(glm::clamp(material.Emission, vec3(0), vec3(1))));
		Json extensions = Json::MakeObject();
		if (material.EmissionStrength != 1)
		{
			m_Extensions.insert("KHR_materials_emissive_strength");
			extensions.Set(
				"KHR_materials_emissive_strength", Json::MakeObject({{"emissiveStrength", material.EmissionStrength}}));
		}
		if (material.IsUnlit)
		{
			m_Extensions.insert("KHR_materials_unlit");
			extensions.Set("KHR_materials_unlit", Json::MakeObject());
		}
		if (!extensions.AsObject().empty())
			out.Set("extensions", std::move(extensions));
		if (material.Mode == MaterialMode::Cutout)
			out.Set("alphaCutoff", material.AlphaCutoff);
		if (material.Mode != MaterialMode::Opaque)
			out.Set("alphaMode", material.Mode == MaterialMode::Cutout ? "MASK" : "BLEND");
		if (material.IsTwoSided)
			out.Set("doubleSided", true);
		if (problem)
			return *problem;
		m_Materials.push_back(std::move(out));
		m_Slots.push_back({name, id});
		return m_MaterialOf[id] = static_cast<int64_t>(m_Materials.size() - 1);
	}

	// Less than 0: glTF has no place for it.
	Result<int64_t> AddTexture(AssetId id)
	{
		if (const auto known = m_TextureOf.find(id); known != m_TextureOf.end())
			return known->second;
		const Result<std::shared_ptr<const Texture>> loaded = m_Assets.Load<Texture>(id);
		if (!loaded)
			return loaded.GetError();
		const Texture& texture = **loaded;
		if (texture.IsHdr())
			return m_TextureOf[id] = -1;
		const std::string& name = m_Assets.Find(id)->Name;
		m_Images.push_back(Json::MakeObject(
			{{"name", name}, {"mimeType", "image/png"}, {"bufferView", AddView(EncodePng(texture.Picture))}}));
		const auto wrap = [](TextureWrap way)
		{
			return way == TextureWrap::Clamp ? 33071 : way == TextureWrap::Mirror ? 33648 : 10497;
		};
		const int filter = texture.Settings.Filter == TextureFilter::Pixelated ? 9728 : 9729;
		m_Samplers.push_back(Json::MakeObject(
			{{"magFilter", filter}, {"wrapS", wrap(texture.Settings.WrapU)}, {"wrapT", wrap(texture.Settings.WrapV)}}));
		const auto number = static_cast<int64_t>(m_Images.size() - 1);
		m_Textures.push_back(Json::MakeObject({{"name", name}, {"source", number}, {"sampler", number}}));
		return m_TextureOf[id] = number;
	}

	AssetView& m_Assets;
	const GltfScene* m_Scene = nullptr;
	std::vector<mat4> m_Rests;                // Of the joints, in the model.
	std::map<std::string, int> m_LooseJoints; // Their nodes.
	std::vector<std::byte> m_Binary;
	std::vector<Json> m_Views, m_Accessors, m_Meshes, m_Skins, m_Materials, m_Textures, m_Images, m_Samplers;
	std::set<std::string> m_Extensions, m_MaterialNames;
	std::map<const Mesh*, int64_t> m_MeshOf;
	std::map<AssetId, int64_t> m_MaterialOf, m_TextureOf;
	std::vector<MaterialSlot> m_Slots;
};

} // namespace

Result<WrittenGltf> WriteGlb(AssetView& assets, const GltfScene& scene)
{
	return Writer(assets).Write(scene);
}

} // namespace Engine
