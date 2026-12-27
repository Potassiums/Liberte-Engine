#include "Engine/Particles/ParticleEffect.h"

#include "Engine/Assets/ContentFile.h"
#include "Engine/Core/Text.h"
#include "Engine/Particles/EmitterStarters.h"
#include "Engine/Particles/ParticleModules.h"

#include <algorithm>
#include <format>

namespace Engine
{

// --- values ---

void Describe(EnumBuilder<ParticleValueKind>& type)
{
	type.Name("ParticleValueKind");
	type.Value("Constant", ParticleValueKind::Constant);
	type.Value("Random", ParticleValueKind::Random, "Each particle gets a value between Value and Max, and keeps it");
	type.Value("Curve", ParticleValueKind::Curve,
		"Follows the Keys: in Update over the particle's lifetime, at the start and for a Rate over the emitter's "
		"Duration");
	type.Value("Parameter", ParticleValueKind::Parameter, "The value of a parameter of the effect");
}

void Describe(StructBuilder<ParticleNumberKey>& type)
{
	type.Name("ParticleNumberKey").Note("As in [0.5, 2]").Row();
	type.Field("At", &ParticleNumberKey::At, {.Note = "0: the start; 1: the end", .Min = 0, .Max = 1});
	type.Field("Value", &ParticleNumberKey::Value);
}

void Describe(StructBuilder<ParticleVectorKey>& type)
{
	type.Name("ParticleVectorKey").Note("As in [0.5, [0, 2, 0]]").Row();
	type.Field("At", &ParticleVectorKey::At, {.Note = "0: the start; 1: the end", .Min = 0, .Max = 1});
	type.Field("Value", &ParticleVectorKey::Value);
}

void Describe(StructBuilder<ParticleColorKey>& type)
{
	type.Name("ParticleColorKey").Note("As in [0.5, [1, 0.5, 0, 1]]").Row();
	type.Field("At", &ParticleColorKey::At, {.Note = "0: the start; 1: the end", .Min = 0, .Max = 1});
	type.Field("Value", &ParticleColorKey::Value, {.Min = 0, .IsColor = true});
}

template <class T>
static void DescribeValue(StructBuilder<T>& type, const char* name, const FieldOptions& look)
{
	const auto with = [&](std::string_view note, std::string_view goesWith, std::string_view formerName = {})
	{
		FieldOptions options = look;
		options.Note = note;
		options.GoesWith = goesWith;
		options.FormerName = formerName;
		return options;
	};
	type.Name(name);
	type.Field("Kind", &T::Kind);
	type.Field("Value", &T::Value, with("The value, or the minimum", "Kind: Constant, Random"));
	type.Field("Max", &T::Max, with("", "Kind: Random", "Most"));
	type.Field("Keys", &T::Keys,
		{.Note = "The values between two keys are interpolated linearly. Without any keys it is 1, or a vector 0",
			.GoesWith = "Kind: Curve"});
	type.Field("Parameter", &T::Parameter,
		{.Note = "The name of one of the effect's Parameters with the same type. None: it is 1, or a vector 0",
			.GoesWith = "Kind: Parameter"});
	type.Check(
		[](const T& value) -> Result<void>
		{
			if (value.Keys.size() > 64)
				return Error{std::format("there can be at most 64 Keys, not {}", value.Keys.size())};
			if (!std::ranges::is_sorted(value.Keys, {}, [](const auto& key) { return key.At; }))
				return Error{"the Keys have to be in the order of their At"};
			return {};
		});
}

void Describe(StructBuilder<ParticleNumber>& type)
{
	DescribeValue(type, "ParticleNumber", {});
}

void Describe(StructBuilder<ParticleVector>& type)
{
	DescribeValue(type, "ParticleVector", {});
}

void Describe(StructBuilder<ParticleColor>& type)
{
	DescribeValue(type, "ParticleColor", {.Min = 0, .IsColor = true});
}

void Describe(EnumBuilder<ParticleParameterKind>& type)
{
	type.Name("ParticleParameterKind");
	type.Value("Number", ParticleParameterKind::Number);
	type.Value("Vector", ParticleParameterKind::Vector);
	type.Value("Color", ParticleParameterKind::Color);
}

void Describe(StructBuilder<ParticleParameter>& type)
{
	type.Name("ParticleParameter");
	type.Field("Name", &ParticleParameter::Name, {.IsRequired = true});
	type.Field("Kind", &ParticleParameter::Kind);
	type.Field("Number", &ParticleParameter::Number, {.Note = "The default value", .GoesWith = "Kind: Number"});
	type.Field("Vector", &ParticleParameter::Vector, {.Note = "The default value", .GoesWith = "Kind: Vector"});
	type.Field("Color", &ParticleParameter::Color,
		{.Note = "The default value", .Min = 0, .IsColor = true, .GoesWith = "Kind: Color"});
}

// --- modules ---

void Describe(EnumBuilder<ParticleModuleKind>& type)
{
	type.Name("ParticleModuleKind");
	for (size_t i = 0; i < static_cast<size_t>(ParticleModuleKind::Count); i++)
	{
		using K = ParticleModuleKind;
		constexpr const char* names[] = {"Life", "Shape", "Velocity", "Cone", "Outward", "Inherit", "Size", "Color",
			"Turn", "Spin", "Frame", "Force", "Drag", "Noise", "Vortex", "Attract", "SpeedLimit", "SizeBySpeed",
			"Frames", "Collide"};
		static_assert(std::size(names) == static_cast<size_t>(K::Count));
		type.Value(names[i], static_cast<K>(i), InfoOf(static_cast<K>(i)).Note);
	}
}

void Describe(StructBuilder<ParticleModule>& type)
{
	type.Name("ParticleModule");
	type.Field("Kind", &ParticleModule::Kind, {.IsRequired = true});
	type.Field("IsOn", &ParticleModule::IsOn);
	type.Field("Values", &ParticleModule::Values,
		{.Note = "An object with the values that differ from the module's defaults, as in {\"Seconds\": {\"Value\": "
				 "2}}. Particles.Modules lists the values of each type"});
	type.Check(
		[](const ParticleModule& module) -> Result<void>
		{
			AnyValue values(*InfoOf(module.Kind).Values);
			return FromJson(values.GetType(), values.Data(), module.Values, "Values");
		});
}

// --- what they look like ---

void Describe(EnumBuilder<ParticleDrawKind>& type)
{
	type.Name("ParticleDrawKind");
	type.Value("Sprite", ParticleDrawKind::Sprite, "A flat image that faces the camera");
	type.Value("Mesh", ParticleDrawKind::Mesh, "A mesh with a material");
}

void Describe(EnumBuilder<ParticleBlend>& type)
{
	type.Name("ParticleBlend");
	type.Value("Mixed", ParticleBlend::Mixed, "Covers what is behind it, depending on its opacity: smoke, dust");
	type.Value("Added", ParticleBlend::Added, "Only adds light: fire, sparks");
}

void Describe(EnumBuilder<ParticleFacing>& type)
{
	type.Name("ParticleFacing");
	type.Value("Camera", ParticleFacing::Camera);
	type.Value("Velocity", ParticleFacing::Velocity,
		"Aligned with its direction of flight, and rotated toward the camera around it");
	type.Value("Ground", ParticleFacing::Ground, "Horizontal: shock waves, puddles");
}

void Describe(StructBuilder<ParticleLook>& type)
{
	type.Name("ParticleLook");
	type.Field("Kind", &ParticleLook::Kind);
	type.Field("Texture", &ParticleLook::Texture,
		{.Note = "None: a soft round dot", .AssetKind = "Texture", .GoesWith = "Kind: Sprite"});
	type.Field("Blend", &ParticleLook::Blend, {.GoesWith = "Kind: Sprite"});
	type.Field("IsLit", &ParticleLook::IsLit,
		{.Note = "Whether the lights of the scene affect it, as if it were round. If not, it keeps its own color",
			.GoesWith = "Kind: Sprite"});
	type.Field("Facing", &ParticleLook::Facing, {.GoesWith = "Kind: Sprite"});
	type.Field("Proportions", &ParticleLook::Proportions,
		{.Note = "Its width and its height, relative to its size", .Min = 0, .GoesWith = "Kind: Sprite"});
	type.Field("Stretch", &ParticleLook::Stretch,
		{.Note = "Stretches it by the distance that it flies in this time",
			.Unit = "s",
			.Min = 0,
			.GoesWith = "Kind: Sprite; Facing: Velocity"});
	type.Field("SoftDistance", &ParticleLook::SoftDistance,
		{.Note = "The distance over which it fades out in front of solid surfaces, so that no hard edge is visible. 0: "
				 "no fading",
			.Unit = "m",
			.Min = 0,
			.GoesWith = "Kind: Sprite"});
	type.Field("IsSorted", &ParticleLook::IsSorted,
		{.Note = "Sorts them from far to near. Not needed for particles that only add light",
			.GoesWith = "Kind: Sprite; Blend: Mixed"});
	type.Field("BlendsFrames", &ParticleLook::BlendsFrames,
		{.Note = "Blends between two frames of a sheet", .GoesWith = "Kind: Sprite"});
	type.Field("Mesh", &ParticleLook::Mesh, {.AssetKind = "Mesh", .GoesWith = "Kind: Mesh"});
	type.Field("Material", &ParticleLook::Material,
		{.Note = "None: the materials of the mesh", .AssetKind = "Material", .GoesWith = "Kind: Mesh"});
	type.Field("CastsShadows", &ParticleLook::CastsShadows, {.GoesWith = "Kind: Mesh"});
	type.Field("AlignToVelocity", &ParticleLook::AlignToVelocity,
		{.Note = "Its -Z points in the direction of flight", .GoesWith = "Kind: Mesh", .FormerName = "LooksAhead"});
}

// --- the whole ---

void Describe(StructBuilder<ParticleBurst>& type)
{
	type.Name("ParticleBurst");
	type.Field("At", &ParticleBurst::At,
		{.Note = "The time after the start of the emitter's Duration. Ignored if it is longer than the Duration",
			.Unit = "s",
			.Min = 0});
	type.Field("Count", &ParticleBurst::Count, {.Min = 0, .Max = ParticleEmitter::s_MostParticles});
	type.Field("Times", &ParticleBurst::Times, {.Min = 1, .Max = 1000});
	type.Field("Every", &ParticleBurst::Every, {.Note = "The time between two bursts", .Unit = "s", .Min = 0});
}

void Describe(StructBuilder<ParticleEmitter>& type)
{
	type.Name("ParticleEmitter");
	type.Field("Name", &ParticleEmitter::Name, {.IsRequired = true});
	type.Field("IsOn", &ParticleEmitter::IsOn);
	type.Field("LocalSpace", &ParticleEmitter::LocalSpace,
		{.Note = "The particles move with the source. Otherwise they stay behind as a trail",
			.FormerName = "MovesAlong"});
	type.Field(
		"Delay", &ParticleEmitter::Delay, {.Note = "The delay before the first Duration", .Unit = "s", .Min = 0});
	type.Field("Duration", &ParticleEmitter::Duration,
		{.Note = "How long it spawns particles", .Unit = "s", .Min = 0.02, .Max = 3600});
	type.Field("Loops", &ParticleEmitter::Loops, {.Note = "Starts again whenever its Duration is over"});
	type.Field("Rate", &ParticleEmitter::Rate, {.Note = "Particles per second"});
	type.Field("RatePerMeter", &ParticleEmitter::RatePerMeter,
		{.Note = "Extra particles for each meter that the source moves, for trails",
			.Min = 0,
			.FormerName = "RatePerMetre"});
	type.Field("Bursts", &ParticleEmitter::Bursts, {.Note = "Many particles at once"});
	type.Field("MaxParticles", &ParticleEmitter::MaxParticles,
		{.Note = "The maximum number of particles at the same time; when there are more, the oldest are removed. 0: as "
				 "many as needed",
			.Min = 0,
			.Max = ParticleEmitter::s_MostParticles,
			.FormerName = "MostParticles"});
	type.Field("Start", &ParticleEmitter::Start,
		{.Note = "Modules that are applied to a particle when it is spawned, from first to last"});
	type.Field("Update", &ParticleEmitter::Update, {.Note = "Modules that are applied to it in every step"});
	type.Field("Look", &ParticleEmitter::Look);
}

void Describe(StructBuilder<ParticleEffect>& type)
{
	type.Name("ParticleEffect");
	type.Field("Emitters", &ParticleEffect::Emitters);
	type.Field("Parameters", &ParticleEffect::Parameters,
		{.Note = "Values that a ParticleSource and scripts can change. Values of the Kind Parameter use them"});
	type.Field("ShownAt", &ParticleEffect::ShownAt,
		{.Note = "The time in the effect that is shown while no game is running", .Unit = "s", .Min = 0, .Max = 60});
	type.Field("Reach", &ParticleEffect::Reach,
		{.Note = "The maximum distance of the particles from the source. If this whole area is out of view, they are "
				 "not drawn. 0: they are always drawn",
			.Unit = "m",
			.Min = 0});
	type.Check([](const ParticleEffect& effect) { return CheckParticleEffect(effect); });
}

const ParticleParameter* ParticleEffect::FindParameter(std::string_view name) const
{
	const auto found = std::ranges::find_if(
		Parameters, [&](const ParticleParameter& parameter) { return IsSameName(parameter.Name, name); });
	return found == Parameters.end() ? nullptr : &*found;
}

std::string ParticleEffect::FreeEmitterName(const std::string& wish) const
{
	std::string name = wish;
	for (int i = 2; std::ranges::find(Emitters, name, &ParticleEmitter::Name) != Emitters.end(); i++)
		name = std::format("{} {}", wish, i);
	return name;
}

namespace
{

// What a value says about the parameter it is taken from.
struct TakenFrom
{
	ParticleValueKind Kind;     // Only a Parameter is taken from one,
	std::string& Name;          // but the others remember it.
	ParticleParameterKind Fits; // What it has to be.
};

// Empty: it is no value of that sort.
std::optional<TakenFrom> TakenFromOf(const Type& type, void* value)
{
	if (&type == &TypeOf<ParticleNumber>())
	{
		auto& number = *static_cast<ParticleNumber*>(value);
		return TakenFrom{number.Kind, number.Parameter, ParticleParameterKind::Number};
	}
	if (&type == &TypeOf<ParticleVector>())
	{
		auto& vector = *static_cast<ParticleVector*>(value);
		return TakenFrom{vector.Kind, vector.Parameter, ParticleParameterKind::Vector};
	}
	if (&type == &TypeOf<ParticleColor>())
	{
		auto& color = *static_cast<ParticleColor*>(value);
		return TakenFrom{color.Kind, color.Parameter, ParticleParameterKind::Color};
	}
	return std::nullopt;
}

// Of an emitter or of the values of a module.
template <class Visit>
void EachTakenFrom(const Type& type, void* values, const Visit& visit)
{
	for (const Field& field : type.Fields)
		if (const std::optional<TakenFrom> from =
				TakenFromOf(*field.ValueType, static_cast<std::byte*>(values) + field.Offset))
			visit(field, *from);
}

} // namespace

std::vector<std::string> ParticleEffect::ParametersFor(const Type& value) const
{
	std::vector<std::string> names;
	AnyValue any(value);
	if (const std::optional<TakenFrom> from = TakenFromOf(value, any.Data()))
		for (const ParticleParameter& parameter : Parameters)
			if (parameter.Kind == from->Fits)
				names.push_back(parameter.Name);
	return names;
}

void ParticleEffect::RenameParameter(size_t index, const std::string& name)
{
	const std::string old = std::exchange(Parameters[index].Name, name);
	const auto follow = [&](const Type& type, void* values)
	{
		bool isChanged = false;
		EachTakenFrom(type, values,
			[&](const Field&, const TakenFrom& from)
			{
				if (!IsSameName(from.Name, old))
					return;
				from.Name = name;
				isChanged = true;
			});
		return isChanged;
	};
	for (ParticleEmitter& emitter : Emitters)
	{
		follow(TypeOf<ParticleEmitter>(), &emitter);
		for (std::vector<ParticleModule>* const list : {&emitter.Start, &emitter.Update})
			for (ParticleModule& module : *list)
			{
				AnyValue values(*InfoOf(module.Kind).Values);
				if (FromJson(values.GetType(), values.Data(), module.Values, "Values") &&
					follow(values.GetType(), values.Data()))
					module.Values = WithoutStandards(module.Kind, values.Data());
			}
	}
}

namespace
{

// The names of kinds as the files have them.
std::string NameOf(ParticleModuleKind kind)
{
	return TypeOf<ParticleModuleKind>().Values[static_cast<size_t>(kind)].Name;
}

Result<void> CheckModules(const std::vector<ParticleModule>& modules, bool isStart, const std::string& where)
{
	const char* list = isStart ? "Start" : "Update";
	if (modules.size() > ParticleEmitter::s_MostModules)
		return Error{std::format(
			"{}.{} can have at most {} modules, not {}", where, list, ParticleEmitter::s_MostModules, modules.size())};
	for (size_t i = 0; i < modules.size(); i++)
	{
		const ParticleModuleInfo& info = InfoOf(modules[i].Kind);
		if (isStart ? info.IsForStart : info.IsForUpdate)
			continue;
		std::vector<std::string> valid;
		for (size_t kind = 0; kind < static_cast<size_t>(ParticleModuleKind::Count); kind++)
			if (const ParticleModuleInfo& other = InfoOf(static_cast<ParticleModuleKind>(kind));
				isStart ? other.IsForStart : other.IsForUpdate)
				valid.push_back(NameOf(other.Kind));
		return Error{std::format("{}.{}[{}] cannot be {}: that belongs in {}. Valid here are {}", where, list, i,
			NameOf(modules[i].Kind), isStart ? "Update" : "Start", JoinWords(valid, "or"))};
	}
	return {};
}

// Also of what is switched off or does not count as it is set: else nobody could switch it on again.
Result<void> CheckTakenFrom(const ParticleEffect& effect, const Type& type, void* values, const std::string& where)
{
	Result<void> good;
	EachTakenFrom(type, values,
		[&](const Field& field, const TakenFrom& from)
		{
			if (!good || from.Kind != ParticleValueKind::Parameter || from.Name.empty())
				return;
			const ParticleParameter* const parameter = effect.FindParameter(from.Name);
			if (parameter && parameter->Kind == from.Fits)
				return;
			const auto word = [](ParticleParameterKind kind)
			{ return TypeOf<ParticleParameterKind>().Values[static_cast<size_t>(kind)].Name; };
			const std::vector<std::string> valid = effect.ParametersFor(*field.ValueType);
			good = Error{std::format("{}.{} uses the parameter '{}', {}{} {}", where, field.Name, from.Name,
				parameter ? std::format("which is a {} and not a {}.", word(parameter->Kind), word(from.Fits))
						  : "which the effect does not have.",
				parameter ? "" : Suggest(from.Name, valid),
				valid.empty() ? std::format("None of its Parameters is a {}", word(from.Fits))
							  : "It can use " + JoinWords(valid, "or"))};
		});
	return good;
}

Result<void> CheckTakenFrom(const ParticleEffect& effect, const ParticleEmitter& emitter, const std::string& where)
{
	// Only to look at.
	if (const Result<void> good =
			CheckTakenFrom(effect, TypeOf<ParticleEmitter>(), const_cast<ParticleEmitter*>(&emitter), where);
		!good)
		return good;
	for (const bool isStart : {true, false})
	{
		const std::vector<ParticleModule>& modules = isStart ? emitter.Start : emitter.Update;
		for (size_t i = 0; i < modules.size(); i++)
		{
			const std::string path = std::format("{}.{}[{}].Values", where, isStart ? "Start" : "Update", i);
			AnyValue values(*InfoOf(modules[i].Kind).Values);
			if (const Result<void> good = FromJson(values.GetType(), values.Data(), modules[i].Values, path); !good)
				return good;
			if (const Result<void> good = CheckTakenFrom(effect, values.GetType(), values.Data(), path); !good)
				return good;
		}
	}
	return {};
}

} // namespace

Result<void> CheckParticleEffect(const ParticleEffect& effect)
{
	if (effect.Emitters.size() > ParticleEffect::s_MostEmitters)
		return Error{std::format(
			"there can be at most {} Emitters, not {}", ParticleEffect::s_MostEmitters, effect.Emitters.size())};
	for (size_t i = 0; i < effect.Parameters.size(); i++)
	{
		const std::string& name = effect.Parameters[i].Name;
		if (name.empty())
			return Error{std::format("Parameters[{}] needs a Name", i)};
		if (effect.FindParameter(name) != &effect.Parameters[i])
			return Error{std::format("two Parameters have the name \"{}\"", name)};
	}
	for (size_t i = 0; i < effect.Emitters.size(); i++)
	{
		const ParticleEmitter& emitter = effect.Emitters[i];
		const std::string where = std::format("Emitters[{}]", i);
		if (emitter.Name.empty())
			return Error{where + " needs a Name"};
		for (size_t other = 0; other < i; other++)
			if (effect.Emitters[other].Name == emitter.Name)
				return Error{std::format("two Emitters have the name \"{}\"", emitter.Name)};
		for (const bool isStart : {true, false})
			if (const Result<void> good = CheckModules(isStart ? emitter.Start : emitter.Update, isStart, where); !good)
				return good;
		if (const Result<void> good = CheckTakenFrom(effect, emitter, where); !good)
			return good;
	}
	return {};
}

namespace
{

Result<void> LoadEffect(const std::filesystem::path& path, void* content, const FileSource* files = nullptr)
{
	const Result<void> good =
		LoadContentFile(path, ParticleEffect::s_AssetKind, TypeOf<ParticleEffect>(), content, files);
	if (good) // The values of modules stay as they are written, and those of older files have other names.
		for (ParticleEmitter& emitter : static_cast<ParticleEffect*>(content)->Emitters)
			for (std::vector<ParticleModule>* const list : {&emitter.Start, &emitter.Update})
				for (ParticleModule& module : *list)
					module.Values = WithNewNames(*InfoOf(module.Kind).Values, module.Values);
	return good;
}

class ParticleEffectFile : public AssetFile
{
public:
	explicit ParticleEffectFile(const AssetSource& source)
		: m_Path(source.Path),
		  m_Files(source.Files)
	{
	}
	Result<std::shared_ptr<const void>> Read(const AssetPart*) override
	{
		const auto effect = std::make_shared<ParticleEffect>();
		if (const Result<void> good = LoadEffect(m_Path, effect.get(), m_Files); !good)
			return good.GetError();
		return std::shared_ptr<const void>(effect);
	}

private:
	std::filesystem::path m_Path;
	const FileSource* m_Files;
};

} // namespace

AssetImporter MakeParticleEffectImporter()
{
	return {.Kind = ParticleEffect::s_AssetKind,
		.Extensions = {".particles"},
		.Open = [](const AssetSource& source) -> Result<std::unique_ptr<AssetFile>>
		{ return std::unique_ptr<AssetFile>(std::make_unique<ParticleEffectFile>(source)); },
		.Content = &TypeOf<ParticleEffect>(),
		.ReadContent = [](const std::filesystem::path& path, void* content) { return LoadEffect(path, content); },
		.WriteContent = [](const std::filesystem::path& path, const void* content)
		{ return SaveContentFile(path, ParticleEffect::s_AssetKind, TypeOf<ParticleEffect>(), content); },
		.StartContent = [](std::string_view, void* content)
		{ static_cast<ParticleEffect*>(content)->Emitters = {MakeEmitter(EmitterStart::Fountain)}; }};
}

} // namespace Engine
