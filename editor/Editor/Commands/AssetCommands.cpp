#include "Editor/Commands/AssetCommands.h"

#include "Editor/Commands/Answers.h"
#include "Editor/Commands/Names.h"
#include "Editor/Commands/SoundCommands.h"
#include "Editor/Session.h"
#include "Engine/Animation/Animation.h"
#include "Engine/Animation/AnimationGraph.h"
#include "Engine/Assets/GltfWriter.h"
#include "Engine/Assets/Material.h"
#include "Engine/Assets/Mesh.h"
#include "Engine/Assets/Model.h"
#include "Engine/Assets/Texture.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Text.h"
#include "Engine/Particles/ParticleEffect.h"
#include "Engine/Reflect/Schema.h"
#include "Engine/Render/PlaceModel.h"
#include "Engine/World/Prefab.h"

#include <algorithm>
#include <format>
#include <map>
#include <set>

namespace Engine::Editor
{

namespace
{

struct ListArguments
{
	std::string Name = "*";
	std::string Path = "*";
	std::string Kind;
	int Max = 500;
};
void Describe(StructBuilder<ListArguments>& type)
{
	type.Name("ListArguments");
	type.Field("Name", &ListArguments::Name, {.Note = "* stands for any text: Crate*"});
	type.Field("Path", &ListArguments::Path, {.Note = "Path of the file, relative to the project's folder: Models/*"});
	type.Field("Kind", &ListArguments::Kind,
		{.Note = "Prefab, Model, Mesh, Material, Shader, Texture, Skeleton, Animation, Sound, ParticleEffect. Empty: "
				 "all"});
	type.Field("Max", &ListArguments::Max, {.Note = "The maximum number of assets to return", .Min = 1});
}

struct ReadArguments
{
	std::vector<AssetId> Assets;
};
void Describe(StructBuilder<ReadArguments>& type)
{
	type.Name("ReadArguments").Field("Assets", &ReadArguments::Assets, {.IsRequired = true, .AssetKind = AnyAssetKind});
}

struct ImportArguments
{
	std::vector<std::string> Files;
	std::string Folder;
	bool Overwrite = false;
};
void Describe(StructBuilder<ImportArguments>& type)
{
	type.Name("ImportArguments");
	type.Field("Files", &ImportArguments::Files, {.Note = "Their full paths", .IsRequired = true});
	type.Field("Folder", &ImportArguments::Folder,
		{.Note = "The destination folder in the project: Models/Crate. Created if needed. Empty: the project's folder "
				 "itself"});
	type.Field("Overwrite", &ImportArguments::Overwrite,
		{.Note = "True: files with the same names are replaced. They keep their ids"});
}

struct CreateArguments
{
	std::string Path;
	AssetId From;
	Json Values = Json::MakeObject();
};
void Describe(StructBuilder<CreateArguments>& type)
{
	type.Name("CreateArguments");
	type.Field("Path", &CreateArguments::Path,
		{.Note = "Relative to the project's folder. The file extension decides what is created: Materials/Red.material "
				 "or Clips/Walk.animation",
			.IsRequired = true});
	type.Field("From", &CreateArguments::From,
		{.Note = "Starts as a copy of this asset, which can be part of a model's file. Null: with default values",
			.AssetKind = AnyAssetKind});
	type.Field("Values", &CreateArguments::Values,
		{.Note = "An object: the path of each field with its value, as in {\"Color\": [1, 0, 0, 1], \"Roughness\": "
				 "0.3}"});
}

struct SetArguments
{
	AssetId Asset;
	Json Values;
};
void Describe(StructBuilder<SetArguments>& type)
{
	type.Name("SetArguments");
	type.Field("Asset", &SetArguments::Asset, {.IsRequired = true, .AssetKind = AnyAssetKind});
	type.Field("Values", &SetArguments::Values,
		{.Note = "An object: the path of each field to change with its new value, as in {\"Roughness\": 0.3}",
			.IsRequired = true});
}

struct MoveArguments
{
	AssetId Asset;
	std::string Path;
};
void Describe(StructBuilder<MoveArguments>& type)
{
	type.Name("MoveArguments");
	type.Field("Asset", &MoveArguments::Asset, {.IsRequired = true, .AssetKind = AnyAssetKind});
	type.Field("Path", &MoveArguments::Path,
		{.Note = "The new path with the file's name, relative to the project's folder", .IsRequired = true});
}

struct ReplaceArguments
{
	std::vector<AssetId> Assets;
	AssetId By;
};
void Describe(StructBuilder<ReplaceArguments>& type)
{
	type.Name("ReplaceArguments");
	type.Field("Assets", &ReplaceArguments::Assets, {.IsRequired = true, .AssetKind = AnyAssetKind});
	type.Field("By", &ReplaceArguments::By,
		{.Note = "An asset of the same type; for a mesh also a model. Null: the originals are used again",
			.AssetKind = AnyAssetKind});
}

struct MakeEditableArguments
{
	std::vector<AssetId> Assets;
	std::string Folder;
	bool Replaces = true;
};
void Describe(StructBuilder<MakeEditableArguments>& type)
{
	type.Name("MakeEditableArguments");
	type.Field("Assets", &MakeEditableArguments::Assets,
		{.Note = "Assets from outside the project, or parts of a file", .IsRequired = true, .AssetKind = AnyAssetKind});
	type.Field("Folder", &MakeEditableArguments::Folder,
		{.Note = "Where the copies go, relative to the project's folder. Empty: a folder for each type, such as "
				 "Materials"});
	type.Field("Replaces", &MakeEditableArguments::Replaces,
		{.Note = "True: the copies take the place of the originals wherever they are used"});
}

struct PlaceArguments
{
	AssetId Model;
	std::string Name;
	EntityId Parent;
	vec3 Position{0.0f};
	quat Rotation{1.0f, 0.0f, 0.0f, 0.0f};
	vec3 Scale{1.0f};
};
void Describe(StructBuilder<PlaceArguments>& type)
{
	type.Name("PlaceArguments");
	type.Field("Model", &PlaceArguments::Model, {.IsRequired = true, .AssetKind = "Model"});
	type.Field("Name", &PlaceArguments::Name, {.Note = "Empty: the model's name"});
	type.Field("Parent", &PlaceArguments::Parent, {.Note = "Null: at the top level"});
	type.Field("Position", &PlaceArguments::Position, {.Unit = "m"});
	type.Field("Rotation", &PlaceArguments::Rotation);
	type.Field("Scale", &PlaceArguments::Scale);
}

// ---------------------------------------------------------------------------------------------------------------------

Json DescribeAsset(const AssetEntry& entry)
{
	Json out = Json::MakeObject(
		{{"Asset", entry.Id.ToText()}, {"Kind", entry.Kind}, {"Name", entry.Name}, {"Path", TextOrNull(entry.Path)}});
	if (entry.Whole && !entry.Path.empty())
		out.Set("PartOf", entry.Whole.ToText());
	if (!entry.Provider.empty())
		out.Set("Provider", entry.Provider);
	if (entry.ReplacedBy)
		out.Set("ReplacedBy", entry.ReplacedBy.ToText());
	if (!entry.Problem.empty())
		out.Set("Problem", entry.Problem);
	return out;
}

Json PartsOf(const AssetDatabase& assets, AssetId file)
{
	Json parts = Json::MakeArray();
	for (const AssetEntry* entry : assets.All())
		if (entry->Whole == file)
			parts.Append(
				Json::MakeObject({{"Asset", entry->Id.ToText()}, {"Kind", entry->Kind}, {"Name", entry->Name}}));
	return parts;
}

Json DescribeBox(const Bounds& box)
{
	if (box.IsEmpty())
		return {};
	return Json::MakeObject({{"Min", ToJson(box.Min)}, {"Max", ToJson(box.Max)}});
}

Result<const AssetEntry*> FindAsset(const AssetDatabase& assets, AssetId id)
{
	if (const AssetEntry* entry = assets.Find(id))
		return entry;
	return Error{std::format("there is no asset {}. Asset.List lists the assets", id.ToText())};
}

Result<const AssetEntry*> FindWholeFile(const AssetDatabase& assets, AssetId id)
{
	const Result<const AssetEntry*> entry = FindAsset(assets, id);
	if (entry && (*entry)->Path.empty())
		return Error{std::format("the {} '{}' is built into the engine", (*entry)->Kind, (*entry)->Name)};
	if (entry && !(*entry)->Provider.empty())
		return Error{std::format("the {} '{}' is outside the project and comes from {}", (*entry)->Kind, (*entry)->Name,
			(*entry)->Provider)};
	if (entry && (*entry)->Whole)
		return Error{std::format("the {} '{}' is part of {}, which is {}", (*entry)->Kind, (*entry)->Name,
			(*entry)->Path, (*entry)->Whole.ToText())};
	return entry;
}

std::string NameExtensions(const AssetDatabase& assets, bool isCreating)
{
	std::vector<std::string> all;
	for (const AssetImporter& importer : assets.Importers())
		if (!isCreating || importer.Content)
			all.insert(all.end(), importer.Extensions.begin(), importer.Extensions.end());
	return JoinWords(all, "or");
}

// ---------------------------------------------------------------------------------------------------------------------

Result<Json> ListAssets(const AssetDatabase& assets, const ListArguments& arguments)
{
	const std::vector<const AssetEntry*> all = assets.All();
	std::set<std::string> kinds;
	for (const AssetImporter& importer : assets.Importers())
		kinds.insert(importer.Kind);
	for (const AssetEntry* entry : all)
		kinds.insert(entry->Kind);
	if (!arguments.Kind.empty() && !kinds.contains(arguments.Kind))
	{
		const std::vector<std::string> known(kinds.begin(), kinds.end());
		return Error{std::format("there is no asset type '{}'. The types are {}", arguments.Kind, JoinWords(known))};
	}
	Json list = Json::MakeArray();
	int count = 0;
	for (const AssetEntry* entry : all)
	{
		if ((!arguments.Kind.empty() && entry->Kind != arguments.Kind) ||
			!MatchesPattern(entry->Name, arguments.Name) || !MatchesPattern(entry->Path, arguments.Path))
			continue;
		if (++count <= arguments.Max)
			list.Append(DescribeAsset(*entry));
	}
	return Json::MakeObject({{"Assets", std::move(list)}, {"Count", count}});
}

// What somebody wants to know who cannot look at it.
Result<Json> ReadFacts(AssetDatabase& assets, const TextureMaker& textures, const AssetEntry& entry)
{
	Json facts = Json::MakeObject();
	if (entry.Kind == Texture::s_AssetKind)
	{
		const Result<std::shared_ptr<const Texture>> texture = assets.Load<Texture>(entry.Id);
		if (!texture)
			return texture.GetError();
		const bool isHdr = (*texture)->IsHdr();
		facts.Set("Width", isHdr ? (*texture)->Light.Width : (*texture)->Picture.Width);
		facts.Set("Height", isHdr ? (*texture)->Light.Height : (*texture)->Picture.Height);
		facts.Set("IsHdr", isHdr);
		Json copies = Json::MakeObject();
		for (TextureUse use : {TextureUse::Color, TextureUse::Data, TextureUse::Normal, TextureUse::Sprite})
		{
			const auto report = textures.Of({entry.ReplacedBy ? entry.ReplacedBy : entry.Id, use});
			const auto& desc = report.Description;
			using State = CompressedTextures::State;
			if (report.Is == State::None && !desc.Size.x)
				continue;
			Json copy = Json::MakeObject({{"State", report.Is == State::Ready    ? "Ready"
													: report.Is == State::Making ? "Making"
													: report.Is == State::Failed ? "Failed"
																				 : "Source"}});
			if (report.Is == State::Ready || report.Is == State::None)
			{
				copy.Set("Width", desc.Size.x);
				copy.Set("Height", desc.Size.y);
				copy.Set("Format", desc.FormatName());
				copy.Set("Bytes", static_cast<int64_t>(desc.Bytes()));
			}
			if (!report.Note.empty())
				copy.Set("Note", report.Note);
			copies.Set(UseName(use), std::move(copy));
		}
		facts.Set("Copies", std::move(copies));
	}
	else if (entry.Kind == Mesh::s_AssetKind)
	{
		const Result<std::shared_ptr<const Mesh>> mesh = assets.Load<Mesh>(entry.Id);
		if (!mesh)
			return mesh.GetError();
		Json materials = Json::MakeArray();
		for (const MeshPart& part : (*mesh)->Parts)
			materials.Append(part.Material ? Json(part.Material.ToText()) : Json());
		facts.Set("Vertices", static_cast<int64_t>((*mesh)->Positions.size()));
		facts.Set("Triangles", static_cast<int64_t>((*mesh)->Indices.size() / 3));
		facts.Set("Box", DescribeBox((*mesh)->Box));
		facts.Set("Materials", std::move(materials));
		facts.Set("Joints", static_cast<int64_t>((*mesh)->SkinJoints.size()));
	}
	else if (entry.Kind == Model::s_AssetKind)
	{
		const Result<std::shared_ptr<const Model>> model = assets.Load<Model>(entry.Id);
		if (!model)
			return model.GetError();
		Bounds box;
		std::vector<mat4> places;
		for (const ModelNode& node : (*model)->Nodes)
		{
			const mat4 parent = node.Parent < 0 ? mat4(1.0f) : places[static_cast<size_t>(node.Parent)];
			places.push_back(parent * ToMatrix(node.Place));
			if (!node.Mesh)
				continue;
			const Result<std::shared_ptr<const Mesh>> mesh = assets.Load<Mesh>(node.Mesh);
			if (!mesh)
				return mesh.GetError();
			box.Add(Transformed((*mesh)->Box, places.back()));
		}
		facts.Set("Entities", static_cast<int64_t>((*model)->Nodes.size() + 1));
		facts.Set("Box", DescribeBox(box));
		facts.Set("Skeleton", ToJson((*model)->Skeleton));
		Json animations = Json::MakeArray();
		for (const ModelAnimation& animation : (*model)->Animations)
			animations.Append(Json::MakeObject({{"Name", animation.Name}, {"Asset", animation.Clip.ToText()}}));
		facts.Set("Animations", std::move(animations));
	}
	else if (entry.Kind == Skeleton::s_AssetKind)
	{
		const Result<std::shared_ptr<const Skeleton>> skeleton = assets.Load<Skeleton>(entry.Id);
		if (!skeleton)
			return skeleton.GetError();
		Json joints = Json::MakeArray();
		for (const SkeletonJoint& joint : (*skeleton)->Joints)
			joints.Append(Json::MakeObject({{"Name", joint.Name},
				{"Parent",
					joint.Parent < 0 ? Json() : Json((*skeleton)->Joints[static_cast<size_t>(joint.Parent)].Name)}}));
		facts.Set("Joints", std::move(joints));
	}
	else if (entry.Kind == Animation::s_AssetKind)
	{
		const Result<std::shared_ptr<const Animation>> clip = assets.Load<Animation>(entry.Id);
		if (!clip)
			return clip.GetError();
		facts.Set("Seconds", (*clip)->Seconds);
		facts.Set("Joints", static_cast<int64_t>((*clip)->Tracks.size()));
		facts.Set("Events", static_cast<int64_t>((*clip)->Events.size()));
	}
	else if (entry.Kind == Sound::s_AssetKind)
	{
		const Result<std::shared_ptr<const Sound>> sound = assets.Load<Sound>(entry.Id);
		if (!sound)
			return sound.GetError();
		facts = DescribeSound(**sound);
	}
	return facts;
}

Result<Json> ReadAssets(AssetDatabase& assets, const TextureMaker& textures, const ReadArguments& arguments)
{
	Json list = Json::MakeArray();
	for (const AssetId id : arguments.Assets)
	{
		const Result<const AssetEntry*> entry = FindAsset(assets, id);
		if (!entry)
			return entry.GetError();
		Json out = DescribeAsset(**entry);
		if (!(*entry)->Whole)
			out.Set("Parts", PartsOf(assets, id));
		std::string problem;
		if (assets.EditableTypeOf(id))
		{
			if (const Result<AnyValue> values = assets.ReadValues(id))
			{
				Json fields = ToJson(values->GetType(), values->Data());
				if ((*entry)->Kind == Animation::s_AssetKind)
					fields.Remove("Joints"); // Thousands of keys, which Animation.Read tells for those who want them.
				out.Set("Values", std::move(fields));
			}
			else
				problem = values.GetError().Describe();
		}
		else if ((*entry)->Kind == Material::s_AssetKind)
		{
			if (const Result<std::shared_ptr<const Material>> material = assets.Load<Material>(id))
				out.Set("Values", ToJson(**material));
			else
				problem = material.GetError().Describe();
		}
		if (const Result<Json> facts = ReadFacts(assets, textures, **entry); !facts)
			problem = facts.GetError().Describe();
		else if (!facts->AsObject().empty())
			out.Set("Facts", *facts);
		if (!problem.empty())
			out.Set("Problem", problem);
		list.Append(std::move(out));
	}
	assets.CloseFiles();
	return Json::MakeObject({{"Assets", std::move(list)}});
}

Result<Json> ListKinds(const AssetDatabase& assets)
{
	Json kinds = Json::MakeArray();
	for (const AssetImporter& importer : assets.Importers())
	{
		Json extensions = Json::MakeArray();
		for (const std::string& extension : importer.Extensions)
			extensions.Append(extension);
		const Type* values = importer.Content ? importer.Content : importer.Settings;
		Json out = Json::MakeObject({{"Kind", importer.Kind}, {"Extensions", std::move(extensions)},
			{"CanBeCreated", importer.Content != nullptr}, {"Values", values ? MakeSchema(*values) : Json()}});
		if (!importer.Owner.empty())
			out.Set("Plugin", importer.Owner);
		kinds.Append(std::move(out));
	}
	return Json::MakeObject({{"Kinds", std::move(kinds)}});
}

// ---------------------------------------------------------------------------------------------------------------------

// Which file goes where, for the asset files and for those they do not work without.
struct Copies
{
	std::map<std::filesystem::path, std::filesystem::path> FromByTo;
	std::vector<std::filesystem::path> Assets; // Where the asset files go.
	std::vector<Error> Problems;               // That don't stop it.

	Result<void> Add(const std::filesystem::path& from, const std::filesystem::path& to)
	{
		const auto [there, isNew] = FromByTo.emplace(to, from);
		if (!isNew && there->second != from)
			return Error{std::format("{} and {} would become the same file. Import them into different folders",
				PathToUtf8(there->second), PathToUtf8(from))};
		return {};
	}
};

Result<void> PlanImport(const Session& session, const std::string& name, const std::string& folder, Copies& copies)
{
	std::error_code code;
	const std::filesystem::path from = std::filesystem::weakly_canonical(PathFromUtf8(name), code);
	if (name.empty() || code || !std::filesystem::is_regular_file(from, code))
		return Error{"there is no such file", name};
	if (FindInside(session.ProjectFolder(), from))
		return Error{"is already in the project. Asset.Refresh finds files that were added there", name};
	const AssetImporter* importer = session.Assets().ImporterFor(from);
	if (!importer)
		return Error{
			std::format("cannot be imported: its name has to end in {}", NameExtensions(session.Assets(), false)),
			name};
	const Result<std::filesystem::path> to =
		session.Assets().PlaceOf(PathToUtf8(PathFromUtf8(folder) / from.filename()));
	if (!to)
		return to.GetError();
	if (const Result<void> good = copies.Add(from, *to); !good)
		return good;
	copies.Assets.push_back(*to);
	if (!importer->ListCompanions)
		return {};
	const Result<std::vector<std::string>> companions = importer->ListCompanions(from);
	if (!companions)
		return companions.GetError();
	for (const std::string& companion : *companions)
	{
		const std::filesystem::path source = (from.parent_path() / PathFromUtf8(companion)).lexically_normal();
		if (!std::filesystem::is_regular_file(source, code))
		{
			copies.Problems.push_back({std::format("needs {}, which was not found", companion), name});
			continue;
		}
		const Result<std::filesystem::path> target =
			FindInside(session.ProjectFolder(), (to->parent_path() / PathFromUtf8(companion)).lexically_normal());
		if (!target)
			return Error{
				std::format(
					"uses {}, which would end up outside the project. Choose a Folder deeper inside the project",
					companion),
				name};
		if (const Result<void> good = copies.Add(source, *target); !good)
			return good;
	}
	return {};
}

Result<Json> Import(Session& session, const ImportArguments& arguments)
{
	if (!session.Project())
		return Error{std::string(NoProjectIsOpen)};
	Copies copies;
	for (const std::string& file : arguments.Files)
		if (const Result<void> good = PlanImport(session, file, arguments.Folder, copies); !good)
			return good.GetError();

	// Nothing is written before it is certain that everything may be.
	if (const Result<void> good = session.SaveGrounds(); !good)
		return good.GetError();
	std::error_code code;
	for (auto copy = copies.FromByTo.begin(); copy != copies.FromByTo.end();)
	{
		const auto& [to, from] = *copy;
		if (!std::filesystem::exists(to, code))
		{
			++copy;
			continue;
		}
		const Result<std::vector<std::byte>> before = ReadFile(to), now = ReadFile(from);
		if (before && now && *before == *now)
		{
			copy = copies.FromByTo.erase(copy);
			continue;
		}
		if (!arguments.Overwrite)
			return Error{"already exists and is a different file. Overwrite: true replaces it", session.NameFile(to)};
		++copy;
	}
	AssetDatabase& assets = session.Assets();
	for (const auto& [to, from] : copies.FromByTo)
	{
		const Result<std::vector<std::byte>> bytes = ReadFile(from);
		const Result<void> good = bytes ? WriteFile(to, *bytes) : bytes.GetError();
		if (!good)
		{
			assets.Refresh(); // Some may be there by now.
			return good.GetError();
		}
	}
	assets.Refresh();
	Json list = Json::MakeArray();
	for (const std::filesystem::path& to : copies.Assets)
		if (const AssetEntry* entry = assets.FindFile(session.NameFile(to)))
		{
			Json out = DescribeAsset(*entry);
			out.Set("Parts", PartsOf(assets, entry->Id));
			list.Append(std::move(out));
		}
	return Json::MakeObject({{"Assets", std::move(list)}, {"Problems", ToAnswer(copies.Problems)}});
}

// What a new file has in it that begins as a copy.
Result<AnyValue> CopyContent(AssetDatabase& assets, const AssetImporter& importer, AssetId original)
{
	const Type& type = *importer.Content;
	if (const AssetEntry* const entry = assets.Find(original); entry && entry->ReplacedBy)
		original = entry->ReplacedBy; // As everybody sees it.
	const Result<std::shared_ptr<const void>> from = assets.Load(original, importer.Kind);
	if (!from)
		return from.GetError();
	if (!importer.MakeContent)
		return AnyValue(type, from->get());
	if (assets.EditableTypeOf(original) == &type) // As it was made, not as it was loaded.
		return assets.ReadValues(original);
	AnyValue content(type);
	importer.MakeContent(from->get(), content.Data());
	return content;
}

Result<Json> Create(Session& session, const CreateArguments& arguments)
{
	AssetDatabase& assets = session.Assets();
	const AssetImporter* importer = assets.ImporterFor(PathFromUtf8(arguments.Path));
	if (!importer || !importer->Content)
		return Error{std::format("'{}' has to end in {}: other types of files cannot be created here", arguments.Path,
			NameExtensions(assets, true))};
	if (importer->Kind == Prefab::s_AssetKind && arguments.Values != Json::MakeObject())
		return Error{
			"a prefab is created without Values. Prefab.Create makes one from an entity, and Scene.Open opens it"};
	const Type& type = *importer->Content;
	AnyValue content(type);
	if (arguments.From)
	{
		Result<AnyValue> copy = CopyContent(assets, *importer, arguments.From);
		if (!copy)
			return copy.GetError();
		content = copy.Take();
	}
	else if (importer->StartContent)
		importer->StartContent(PathToUtf8(PathFromUtf8(arguments.Path).stem()), content.Data());
	if (const Result<void> good = SetFields(type, content.Data(), arguments.Values, importer->Kind); !good)
		return good.GetError();
	if (const Result<void> good = assets.ExpectAllIn(type, content.Data(), importer->Kind); !good)
		return good.GetError();
	const Result<AssetId> made = assets.Create(arguments.Path, content);
	if (!made)
		return made.GetError();
	if (arguments.From)
		if (const Result<void> good = assets.NoteOrigin(*made, {arguments.From}); !good)
			return good.GetError();
	return Json::MakeObject({{"Asset", made->ToText()}});
}

// --- taking the place of others ---

// Of an importer that writes this kind in the editor; null: there is none.
const AssetImporter* MakerOf(const AssetDatabase& assets, std::string_view kind)
{
	const auto found = std::ranges::find_if(
		assets.Importers(), [&](const AssetImporter& importer) { return importer.Content && importer.Kind == kind; });
	return found == assets.Importers().end() ? nullptr : &*found;
}

// "Materials/Stone.material". With a number if there is such a file already.
std::string FreePathFor(const Session& session, std::string folder, const AssetEntry& entry, std::string_view ending)
{
	if (folder.empty())
		folder = entry.Kind == Mesh::s_AssetKind             ? "Models"
				 : entry.Kind == AnimationGraph::s_AssetKind ? "Animations"
				 : entry.Kind == ParticleEffect::s_AssetKind ? "Effects"
															 : entry.Kind + "s";
	return FreePath(session.ProjectFolder(), folder, FileNameFrom(entry.Name, entry.Kind) + std::string(ending));
}

template <class T>
AnyValue ValueOf(const T& value)
{
	return AnyValue(TypeOf<T>(), &value);
}

// `sources`: all whose content is in the copy is added there.
Result<AssetId> CopyModel(
	Session& session, const AssetEntry& entry, const std::string& folder, std::vector<AssetId>& sources)
{
	AssetDatabase& assets = session.Assets();
	Model model;
	if (entry.Kind == Model::s_AssetKind)
	{
		const Result<std::shared_ptr<const Model>> loaded = assets.Load<Model>(entry.Id);
		if (!loaded)
			return loaded.GetError();
		model = **loaded;
	}
	else
	{
		model.Nodes.push_back({.Name = entry.Name, .Mesh = entry.Id});
		const Result<std::shared_ptr<const Mesh>> mesh = assets.Load<Mesh>(entry.Id);
		if (!mesh)
			return mesh.GetError();
		if (const AssetEntry* const whole = assets.Find(entry.Whole);
			whole && whole->Kind == Model::s_AssetKind && !(*mesh)->Skin.empty())
		{
			const Result<std::shared_ptr<const Model>> loaded = assets.Load<Model>(whole->Id);
			if (!loaded)
				return loaded.GetError();
			model.Skeleton = (*loaded)->Skeleton;
		}
	}
	const Result<GltfScene> scene = ToGltfScene(assets, model);
	if (!scene)
		return scene.GetError();
	Result<WrittenGltf> written = WriteGlb(assets, *scene);
	if (!written)
		return written.GetError();
	sources.insert(sources.end(), written->Sources.begin(), written->Sources.end());
	const Result<AssetId> made = assets.Create(FreePathFor(session, folder, entry, ".glb"), written->Bytes);
	if (made)
		if (const Result<void> good =
				assets.WriteValues(*made, ValueOf(ModelSettings{.Materials = std::move(written->Materials)}));
			!good)
			return good.GetError();
	return made;
}

Result<AssetId> CopyTexture(Session& session, const AssetEntry& entry, const std::string& folder)
{
	AssetDatabase& assets = session.Assets();
	const Result<std::shared_ptr<const Texture>> loaded = assets.Load<Texture>(entry.Id);
	if (!loaded)
		return loaded.GetError();
	const Texture& texture = **loaded;
	const Result<AssetId> made = assets.Create(FreePathFor(session, folder, entry, texture.IsHdr() ? ".hdr" : ".png"),
		texture.IsHdr() ? EncodeHdr(texture.Light) : EncodePng(texture.Picture));
	if (made)
		if (const Result<void> good = assets.WriteValues(*made, ValueOf(texture.Settings)); !good)
			return good.GetError();
	return made;
}

// What a .glb that is made of it does not have.
Json LeftOutOf(const Model& model)
{
	const auto any = [&](auto isOne)
	{ return std::ranges::any_of(model.Nodes, [&](const ModelNode& node) { return isOne(node.Extra); }); };
	const auto isCamera = [](const auto& extra) { return std::holds_alternative<Camera>(extra); };
	Json out = Json::MakeArray();
	if (!model.Animations.empty())
		out.Append("animations");
	if (any(isCamera))
		out.Append("cameras");
	if (any([&](const auto& extra) { return !isCamera(extra) && !std::holds_alternative<std::monostate>(extra); }))
		out.Append("lights");
	return out;
}

Result<AssetId> CopyIntoProject(Session& session, const AssetEntry& entry, const std::string& folder)
{
	AssetDatabase& assets = session.Assets();
	if (const Result<void> good = CanMakeEditable(assets, entry); !good)
		return good.GetError();
	const AssetId original = entry.Id; // The entry goes when the new file is listed.
	std::vector<AssetId> sources = {original};
	const auto copy = [&]() -> Result<AssetId>
	{
		if (entry.Kind == Texture::s_AssetKind)
			return CopyTexture(session, entry, folder);
		if (entry.Kind == Model::s_AssetKind || entry.Kind == Mesh::s_AssetKind)
			return CopyModel(session, entry, folder, sources);
		const AssetImporter& maker = *MakerOf(assets, entry.Kind);
		const Result<AnyValue> content = CopyContent(assets, maker, original);
		if (!content)
			return content.GetError();
		return assets.Create(FreePathFor(session, folder, entry, maker.Extensions.front()), *content);
	};
	const Result<AssetId> made = copy();
	if (made)
		if (const Result<void> good = assets.NoteOrigin(*made, sources); !good)
			return good.GetError();
	return made;
}

Error IsMadeFrom(const AssetEntry& by, const AssetEntry& asset)
{
	return Error{
		std::format("'{0}' cannot replace '{1}', because it contains '{1}' or is made from it", by.Name, asset.Name)};
}

// Whether each of the changes would have the effect that it is meant to have. What has none already is no reason to
// refuse others.
Result<void> ExpectNoneCircular(const AssetDatabase& assets, const std::vector<AssetReplacement>& before,
	const std::vector<AssetReplacement>& after, const std::vector<AssetReplacement>& changes)
{
	const std::vector<AssetId> known = assets.FindCircular(before);
	std::vector<AssetId> circular = assets.FindCircular(after);
	std::erase_if(circular, [&](AssetId one) { return std::ranges::find(known, one) != known.end(); });
	const auto isCause = [&](const AssetReplacement& change)
	{ return change.By && std::ranges::find(circular, change.Asset) != circular.end(); };
	auto cause = std::ranges::find_if(changes, isCause);
	if (cause == changes.end() && !circular.empty()) // It may also be a part of what is replaced.
		cause = std::ranges::find_if(changes, [](const AssetReplacement& change) { return bool(change.By); });
	if (cause == changes.end())
		return {};
	return IsMadeFrom(*assets.Find(cause->By), *assets.Find(cause->Asset));
}

// The assets do not know that of a prefab, because only its content says what is in it. Returns in place of what a
// prefab would be inside itself, if it would.
AssetId FindInItself(AssetDatabase& assets, const std::vector<AssetReplacement>& replacements, AssetId prefab)
{
	const auto shownFor = [&](AssetId id)
	{
		for (size_t steps = 0; steps < replacements.size(); steps++)
		{
			const auto next = std::ranges::find(replacements, id, &AssetReplacement::Asset);
			const AssetEntry *const asset = assets.Find(id), *const by = next == replacements.end()
																			 ? nullptr
																			 : assets.Find(next->By);
			if (!asset || !by || WhyNotReplace(*asset, *by))
				break;
			id = by->Id;
		}
		return id;
	};
	const AssetId first = shownFor(prefab);
	std::vector<AssetId> all = {first};
	for (size_t i = 0; i < all.size(); i++)
	{
		// Just now something may still replace it.
		const Result<std::shared_ptr<const void>> content = assets.LoadOriginal(all[i], Prefab::s_AssetKind);
		if (!content)
			continue;
		for (const AssetId part : PrefabsIn(*static_cast<const Prefab*>(content->get())))
		{
			const AssetId shown = shownFor(part);
			if (shown == first)
				return part;
			if (std::ranges::find(all, shown) == all.end())
				all.push_back(shown);
		}
	}
	return {};
}

Result<void> ExpectNoPrefabInItself(
	AssetDatabase& assets, const std::vector<AssetReplacement>& after, const std::vector<AssetReplacement>& changes)
{
	for (const AssetReplacement& change : changes)
	{
		const AssetEntry* const asset = assets.Find(change.Asset);
		if (!asset || asset->Kind != Prefab::s_AssetKind)
			continue;
		const AssetId part = FindInItself(assets, after, change.Asset);
		if (part && change.By)
			return IsMadeFrom(*assets.Find(change.By), *asset);
		if (part && part != change.Asset)
			return Error{std::format("'{0}' cannot be restored while it replaces '{1}', because it contains '{1}'",
				asset->Name, assets.Find(part)->Name)};
		if (part && !FindInItself(assets, {}, change.Asset)) // Else its files are like that, whatever replaces what.
			return Error{std::format(
				"'{}' cannot be restored, because it would contain itself with the other replacements", asset->Name)};
	}
	return {};
}

Result<void> SetReplacements(Session& session, EditContext& edit, const std::vector<AssetReplacement>& changes)
{
	if (!session.Project())
		return Error{std::string(NoProjectIsOpen)};
	if (const Result<void> good = session.SaveGrounds(); !good) // Of terrains that are replaced they would get lost.
		return good;
	AssetDatabase& assets = edit.Assets();
	std::vector<AssetReplacement> all = session.Project()->Replacements;
	for (const AssetReplacement& change : changes)
	{
		std::erase_if(all, [&](const AssetReplacement& one) { return one.Asset == change.Asset; });
		if (!change.By)
			continue;
		const Result<const AssetEntry*> asset = FindAsset(assets, change.Asset), by = FindAsset(assets, change.By);
		if (!asset || !by)
			return !asset ? asset.GetError() : by.GetError();
		if (const std::optional<std::string> reason = WhyNotReplace(**asset, **by))
			return Error{*reason};
		all.push_back(change);
		// Somebody who goes from one to the next must not come back.
		AssetId at = change.By;
		for (size_t steps = 0; steps < all.size() && at; steps++)
		{
			const auto next = std::ranges::find(all, at, &AssetReplacement::Asset);
			at = next == all.end() ? AssetId() : next->By;
			if (at == change.Asset)
				return Error{std::format(
					"'{}' cannot replace '{}', because that already replaces it", (*by)->Name, (*asset)->Name)};
		}
	}
	if (const Result<void> good = ExpectNoneCircular(assets, session.Project()->Replacements, all, changes); !good)
		return good;
	if (const Result<void> good = ExpectNoPrefabInItself(assets, all, changes); !good)
		return good;
	Json list = Json::MakeArray();
	for (const AssetReplacement& one : all)
		list.Append(ToJson(one));
	return edit.SetProject(Json::MakeObject({{"Replacements", std::move(list)}}));
}

Result<Json> Replace(Session& session, EditContext& edit, const ReplaceArguments& arguments)
{
	std::vector<AssetReplacement> changes;
	for (const AssetId asset : arguments.Assets)
		changes.push_back({asset, arguments.By});
	return EmptyOr(SetReplacements(session, edit, changes));
}

Result<Json> MakeEditable(Session& session, EditContext& edit, const MakeEditableArguments& arguments)
{
	if (!session.Project())
		return Error{std::string(NoProjectIsOpen)};
	AssetDatabase& assets = session.Assets();
	// Nothing is written before it is certain that all can be.
	if (const Result<void> good = session.SaveGrounds(); !good)
		return good.GetError();
	for (const AssetId id : arguments.Assets)
	{
		const Result<const AssetEntry*> entry = FindAsset(assets, id);
		if (!entry)
			return entry.GetError();
		if (const Result<void> good = CanMakeEditable(assets, **entry); !good)
			return good.GetError();
	}
	Json list = Json::MakeArray();
	std::vector<AssetReplacement> changes;
	for (const AssetId id : arguments.Assets)
	{
		const AssetEntry entry = *assets.Find(id);
		const AssetEntry* const there = arguments.Replaces ? assets.Find(entry.ReplacedBy) : nullptr;
		const bool isMade = there && there->Provider.empty() && !there->Whole && !there->Path.empty();
		Json leftOut = Json::MakeArray();
		if (entry.Kind == Model::s_AssetKind && !isMade)
			if (const Result<std::shared_ptr<const Model>> model = assets.Load<Model>(id))
				leftOut = LeftOutOf(**model);
		const Result<AssetId> made = isMade ? there->Id : CopyIntoProject(session, entry, arguments.Folder);
		if (!made)
			return made.GetError();
		if (arguments.Replaces && !isMade)
			changes.push_back({id, *made});
		Json out = DescribeAsset(*assets.Find(*made));
		out.Set("Original", id.ToText());
		if (!leftOut.AsArray().empty())
			out.Set("LeftOut", std::move(leftOut));
		list.Append(std::move(out));
	}
	assets.CloseFiles();
	if (!changes.empty())
		if (const Result<void> good = SetReplacements(session, edit, changes); !good)
			return good.GetError();
	return Json::MakeObject({{"Assets", std::move(list)}});
}

Result<Json> Move(Session& session, const MoveArguments& arguments)
{
	const Result<const AssetEntry*> entry = FindWholeFile(session.Assets(), arguments.Asset);
	if (!entry)
		return entry.GetError();
	return EmptyOr(session.Assets().Move(arguments.Asset, arguments.Path));
}

Result<Json> Place(EditContext& edit, const PlaceArguments& arguments)
{
	const Result<std::shared_ptr<const Model>> model = edit.Assets().Load<Model>(arguments.Model);
	if (!model)
		return model.GetError();
	Entity below = Entity::None;
	if (arguments.Parent)
	{
		const Result<Entity> parent = edit.Find(arguments.Parent);
		if (!parent)
			return parent.GetError();
		below = *parent;
	}
	Error problem;
	const std::string name = arguments.Name.empty() ? edit.Assets().Find(arguments.Model)->Name : arguments.Name;
	const Entity whole = PlaceModel(
		**model, name,
		[&](const std::string& called, Entity parent)
		{
			const Result<Entity> made = edit.Create(called, parent == Entity::None ? below : parent);
			if (made)
				return *made;
			problem = made.GetError();
			return *edit.Create("Entity", parent == Entity::None ? below : parent);
		},
		[&](Entity entity, const auto& component) { edit.SetComponent(entity, component); });
	if (!problem.Message.empty())
		return problem;
	edit.SetComponent(whole, Transform{arguments.Position, arguments.Rotation, arguments.Scale});
	edit.Assets().CloseFiles();
	return Json::MakeObject({{"Entity", edit.Scene().IdOf(whole).ToText()}});
}

} // namespace

Result<void> CanMakeEditable(const AssetDatabase& assets, const AssetEntry& entry)
{
	if (entry.Provider.empty() && !entry.Whole && !entry.Path.empty())
		return Error{std::format("{} is a file of the project and can be changed itself", entry.Path)};
	if (MakerOf(assets, entry.Kind) || entry.Kind == Texture::s_AssetKind || entry.Kind == Model::s_AssetKind ||
		entry.Kind == Mesh::s_AssetKind)
		return {};
	return Error{std::format("there is no file that an asset of type {} could be copied into", entry.Kind)};
}

void AddAssetCommands(CommandRegistry& commands, Session& session)
{
	commands.AddQuery<ListArguments>(
		{"Asset.List", "List assets",
			"Returns the project's models, materials, textures and animations, and the engine's built-in shapes (Path "
			"null). A model's file contains its meshes, materials, textures, animations and their skeleton as parts. "
			"Assets are always referred to by their id, which stays the same when the file is moved."},
		[&](const ListArguments& arguments) { return ListAssets(session.Assets(), arguments); });
	commands.AddQuery<ReadArguments>(
		{"Asset.Read", "Read assets",
			"Returns everything about assets: Values, which Asset.Set changes; the parts of a file; and Facts, such as "
			"the size of an image in pixels, the bounding box of a model in meters or the joints of a skeleton. "
			"Texture Width and Height are original pixels. Copies lists requested uses with their state, size, format "
			"and bytes including mips. Set MaxSize to 0 and Compression to Never to restore the original. "
			"Problem is the reason why an asset cannot be read. Animation.Read returns the keys of an animation."},
		[&](const ReadArguments& arguments) { return ReadAssets(session.Assets(), session.Textures(), arguments); });
	commands.AddQuery<NoArguments>({"Asset.Kinds", "Asset types",
									   "Returns the file types that can be assets, which of them Asset.Create makes, "
									   "and the settings of each as a JSON Schema."},
		[&](const NoArguments&) { return ListKinds(session.Assets()); });
	commands.AddAction<ImportArguments>(
		{"Asset.Import", "Import",
			"Copies files into the project, with the files they depend on: glTF 2.0 models (.gltf, .glb), images "
			"(.png, .jpg) and skies (.hdr). Returns them with their parts. Model.Place adds a model to the scene."},
		[&](const ImportArguments& arguments) { return Import(session, arguments); });
	commands.AddAction<NoArguments>({"Asset.Refresh", "Refresh assets",
										"Finds files in the project's folder that other programs have added, changed, "
										"moved or deleted. Problems lists the errors."},
		[&](const NoArguments&) -> Result<Json>
		{ return Json::MakeObject({{"Problems", ToAnswer(session.Assets().Refresh())}}); });
	commands.AddAction<CreateArguments>(
		{"Asset.Create", "New asset",
			"Creates a file such as a material or an animation and returns its id as Asset. MeshRenderer.Materials "
			"assigns a material to a mesh, Animator.Motions gives a character its animations."},
		[&](const CreateArguments& arguments) { return Create(session, arguments); });
	commands.AddEdit<SetArguments>({"Asset.Set", "Change asset",
									   "Changes the settings of a material, or how an image is imported. The file is "
									   "saved at once. Asset.Kinds lists the settings."},
		[](EditContext& edit, const SetArguments& arguments)
		{ return EmptyOr(edit.SetAsset(arguments.Asset, arguments.Values)); });
	commands.AddAction<MoveArguments>(
		{"Asset.Move", "Move or rename asset",
			"Moves a file inside the project or renames it. All references to it stay valid."},
		[&](const MoveArguments& arguments) { return Move(session, arguments); });
	commands.AddEdit<ReplaceArguments>(
		{"Asset.Replace", "Replace asset",
			"Puts an asset in the place of others, wherever scenes, materials, models and scripts use them. This is "
			"how "
			"assets from outside the project are exchanged. A model that replaces another one also replaces its "
			"meshes, by their names, and its skeleton. Project.Save saves it."},
		[&session](EditContext& edit, const ReplaceArguments& arguments) { return Replace(session, edit, arguments); });
	commands.AddEdit<MakeEditableArguments>(
		{"Asset.MakeEditable", "Make editable",
			"Copies assets that cannot be changed into files of the project: a model or a mesh into a .glb for "
			"programs "
			"such as Blender, a texture into a .png, others into files that Asset.Set and the commands for their type "
			"change. The copies replace the originals everywhere. Undoing this brings back the originals, but the "
			"files stay. The animations, cameras and lights of a model are not copied: LeftOut lists which of them "
			"it had."},
		[&session](EditContext& edit, const MakeEditableArguments& arguments)
		{ return MakeEditable(session, edit, arguments); });
	commands.AddEdit<PlaceArguments>(
		{"Model.Place", "Place model",
			"Adds a model to the scene: an entity with the model's name and a child for each of its nodes, with their "
			"meshes, lights and cameras. A model with a skeleton gets an Animator with a motion for each of its "
			"animations. Returns the top entity as Entity."},
		Place);
}

} // namespace Engine::Editor
