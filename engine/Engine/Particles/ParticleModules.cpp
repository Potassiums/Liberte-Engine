#include "Engine/Particles/ParticleModules.h"

#include <array>
#include <cassert>
#include <cmath>

namespace Engine
{

// --- what each takes ---

void Describe(StructBuilder<LifeModule>& type)
{
	type.Name("LifeModule");
	type.Field("Seconds", &LifeModule::Seconds, {.Note = "The lifetime of each particle", .Unit = "s", .Min = 0});
}

void Describe(EnumBuilder<ParticleShape>& type)
{
	type.Name("ParticleShape");
	type.Value("Point", ParticleShape::Point, "All in one point");
	type.Value("Sphere", ParticleShape::Sphere);
	type.Value("Box", ParticleShape::Box);
	type.Value("Cylinder", ParticleShape::Cylinder, "Vertical. With a Height of 0 it is a disc");
	type.Value("Ring", ParticleShape::Ring, "Horizontal, with a tube as thick as Thickness");
}

void Describe(StructBuilder<ShapeModule>& type)
{
	type.Name("ShapeModule");
	type.Field("Shape", &ShapeModule::Shape);
	type.Field("Radius", &ShapeModule::Radius, {.Unit = "m", .Min = 0, .GoesWith = "Shape: Sphere, Cylinder, Ring"});
	type.Field("Thickness", &ShapeModule::Thickness,
		{.Note = "The radius of the ring's tube", .Unit = "m", .Min = 0, .GoesWith = "Shape: Ring"});
	type.Field("Height", &ShapeModule::Height, {.Unit = "m", .Min = 0, .GoesWith = "Shape: Cylinder"});
	type.Field("Size", &ShapeModule::Size, {.Unit = "m", .Min = 0, .GoesWith = "Shape: Box"});
	type.Field("IsHollow", &ShapeModule::IsHollow,
		{.Note = "Only on its surface, not inside", .GoesWith = "Shape: Sphere, Box, Cylinder"});
	type.Field("Offset", &ShapeModule::Offset, {.Note = "Relative to the source", .Unit = "m"});
}

void Describe(StructBuilder<VelocityModule>& type)
{
	type.Name("VelocityModule");
	type.Field("Velocity", &VelocityModule::Velocity, {.Note = "Along the source's axes", .Unit = "m/s"});
}

void Describe(StructBuilder<ConeModule>& type)
{
	type.Name("ConeModule");
	type.Field("Speed", &ConeModule::Speed, {.Unit = "m/s"});
	type.Field("Axis", &ConeModule::Axis, {.Note = "Its center, along the source's axes"});
	type.Field("Angle", &ConeModule::Angle,
		{.Note = "The angle from the axis to its side. 180: all directions", .Unit = "degrees", .Min = 0, .Max = 180});
}

void Describe(StructBuilder<OutwardModule>& type)
{
	type.Name("OutwardModule");
	type.Field("Speed", &OutwardModule::Speed, {.Note = "Negative: inward", .Unit = "m/s"});
}

void Describe(StructBuilder<InheritModule>& type)
{
	type.Name("InheritModule");
	type.Field("Amount", &InheritModule::Amount,
		{.Note = "The share of the source's own velocity: 1 for all of it", .FormerName = "Share"});
}

void Describe(StructBuilder<SizeModule>& type)
{
	type.Name("SizeModule");
	type.Field("Size", &SizeModule::Size,
		{.Note = "At the start: meters; for a mesh its scale. In Update: a factor for the initial size", .Min = 0});
}

void Describe(StructBuilder<ColorModule>& type)
{
	type.Name("ColorModule");
	type.Field("Color", &ColorModule::Color,
		{.Note = "With the opacity last; more than 1 glows. In Update the initial color is multiplied by it"});
}

void Describe(StructBuilder<TurnModule>& type)
{
	type.Name("TurnModule");
	type.Field("Degrees", &TurnModule::Degrees,
		{.Note = "In the plane of the image; for a mesh around a random axis", .Unit = "degrees"});
}

void Describe(StructBuilder<SpinModule>& type)
{
	type.Name("SpinModule");
	type.Field("Speed", &SpinModule::Speed, {.Note = "The rotation speed", .Unit = "degrees/s"});
}

void Describe(StructBuilder<FrameModule>& type)
{
	type.Name("FrameModule");
	type.Field(
		"Frame", &FrameModule::Frame, {.Note = "The frame number in a texture with several frames, from 0", .Min = 0});
}

void Describe(StructBuilder<ForceModule>& type)
{
	type.Name("ForceModule");
	type.Field("Acceleration", &ForceModule::Acceleration,
		{.Note = "Along the world's axes, regardless of the source's rotation", .Unit = "m/s\xC2\xB2"});
}

void Describe(StructBuilder<DragModule>& type)
{
	type.Name("DragModule");
	type.Field("Drag", &DragModule::Drag,
		{.Note = "How quickly it takes on the speed of the air: with 1, a third of the difference is left after a "
				 "second",
			.Min = 0});
	type.Field("Wind", &DragModule::Wind, {.Note = "The velocity of the air, along the world's axes", .Unit = "m/s"});
}

void Describe(StructBuilder<NoiseModule>& type)
{
	type.Name("NoiseModule");
	type.Field("Strength", &NoiseModule::Strength, {.Unit = "m/s\xC2\xB2"});
	type.Field("SwirlSize", &NoiseModule::SwirlSize,
		{.Note = "The size of the swirls", .Unit = "m", .Min = 0.01, .FormerName = "Swirls"});
	type.Field("Speed", &NoiseModule::Speed, {.Note = "How quickly the swirls change", .Min = 0});
}

void Describe(StructBuilder<VortexModule>& type)
{
	type.Name("VortexModule");
	type.Field("Strength", &VortexModule::Strength, {.Note = "Around the axis", .Unit = "m/s\xC2\xB2"});
	type.Field("Pull", &VortexModule::Pull, {.Note = "Toward the axis", .Unit = "m/s\xC2\xB2"});
	type.Field("Axis", &VortexModule::Axis, {.Note = "Along the source's axes"});
	type.Field("Center", &VortexModule::Center, {.Note = "Relative to the source", .Unit = "m"});
}

void Describe(StructBuilder<AttractModule>& type)
{
	type.Name("AttractModule");
	type.Field("Strength", &AttractModule::Strength, {.Note = "Negative values push away", .Unit = "m/s\xC2\xB2"});
	type.Field("Center", &AttractModule::Center, {.Note = "Relative to the source", .Unit = "m"});
	type.Field("Radius", &AttractModule::Radius,
		{.Note = "The maximum distance at which it works, getting weaker toward it. 0: the same strength everywhere",
			.Unit = "m",
			.Min = 0});
	type.Field("KillRadius", &AttractModule::KillRadius,
		{.Note = "Particles that come this close to the center are removed. 0: none",
			.Unit = "m",
			.Min = 0,
			.FormerName = "EndsWithin"});
}

void Describe(StructBuilder<SpeedLimitModule>& type)
{
	type.Name("SpeedLimitModule");
	type.Field("Speed", &SpeedLimitModule::Speed, {.Unit = "m/s", .Min = 0});
}

void Describe(StructBuilder<SizeBySpeedModule>& type)
{
	type.Name("SizeBySpeedModule");
	type.Field("Factor", &SizeBySpeedModule::Factor, {.Note = "The scale at that Speed", .Min = 0});
	type.Field("Speed", &SizeBySpeedModule::Speed, {.Note = "At rest it keeps its size", .Unit = "m/s", .Min = 0.01});
}

void Describe(StructBuilder<FramesModule>& type)
{
	type.Name("FramesModule");
	type.Field("First", &FramesModule::First, {.Note = "Added to the Frame that was set at the start", .Min = 0});
	type.Field("Count", &FramesModule::Count, {.Note = "The number of frames. 0: all after the first", .Min = 0});
	type.Field("OverLife", &FramesModule::OverLife, {.Note = "Follows its lifetime instead of a frame rate"});
	type.Field("Loops", &FramesModule::Loops,
		{.Note = "During its lifetime", .Min = 0, .GoesWith = "OverLife: true", .FormerName = "Rounds"});
	type.Field("FramesPerSecond", &FramesModule::FramesPerSecond, {.Min = 0, .GoesWith = "OverLife: false"});
}

void Describe(EnumBuilder<ParticleObstacle>& type)
{
	type.Name("ParticleObstacle");
	type.Value(
		"Scene", ParticleObstacle::Scene, "All solid surfaces that the camera sees. Objects out of view are ignored");
	type.Value("Ground", ParticleObstacle::Ground, "A horizontal plane at a Height in the world");
}

void Describe(EnumBuilder<ParticleImpact>& type)
{
	type.Name("ParticleImpact");
	type.Value("Bounce", ParticleImpact::Bounce);
	type.Value("Stay", ParticleImpact::Stay, "It stays where it hit until its lifetime ends");
	type.Value("End", ParticleImpact::End, "It is removed");
}

void Describe(StructBuilder<CollideModule>& type)
{
	type.Name("CollideModule");
	type.Field("CollideWith", &CollideModule::CollideWith, {.FormerName = "With"});
	type.Field("Height", &CollideModule::Height, {.Unit = "m", .GoesWith = "CollideWith: Ground"});
	type.Field("Thickness", &CollideModule::Thickness,
		{.Note = "The assumed thickness of visible surfaces. Particles further behind them pass",
			.Unit = "m",
			.Min = 0.01,
			.GoesWith = "CollideWith: Scene"});
	type.Field("OnCollision", &CollideModule::OnCollision, {.FormerName = "Then"});
	type.Field("Bounce", &CollideModule::Bounce,
		{.Note = "How much of its speed is kept", .Min = 0, .GoesWith = "OnCollision: Bounce"});
	type.Field("Friction", &CollideModule::Friction,
		{.Note = "The share of its speed along the surface that is lost with each contact",
			.Min = 0,
			.Max = 1,
			.GoesWith = "OnCollision: Bounce"});
	type.Field("Radius", &CollideModule::Radius,
		{.Note = "The radius of the particle for collisions, relative to its size", .Min = 0});
}

// --- how it is written for the card ---

namespace
{

float FromBool(bool isOn)
{
	return isOn ? 1.0f : 0.0f;
}

vec3 AxisOf(vec3 axis)
{
	const float length = glm::length(axis);
	return length > 1e-6f ? axis / length : vec3(0, 1, 0);
}

PackedParticleInput InRadians(PackedParticleInput input)
{
	input.A *= glm::radians(1.0f);
	input.B *= glm::radians(1.0f);
	return input; // Also of a curve: it is multiplied with A.
}

template <class T>
ParticleModuleInfo Info(ParticleModuleKind kind, const char* name, const char* group, const char* note, bool isForStart,
	bool isForUpdate, void (*pack)(const T& values, PackedParticleModule& out, ParticleInputs& inputs))
{
	return {.Kind = kind,
		.Name = name,
		.Group = group,
		.Note = note,
		.IsForStart = isForStart,
		.IsForUpdate = isForUpdate,
		.Values = &TypeOf<T>(),
		.Pack = [pack](const void* values, PackedParticleModule& out, ParticleInputs& inputs)
		{ pack(*static_cast<const T*>(values), out, inputs); }};
}

std::array<ParticleModuleInfo, static_cast<size_t>(ParticleModuleKind::Count)> MakeInfos()
{
	using K = ParticleModuleKind;
	using Out = PackedParticleModule;
	using In = ParticleInputs;
	return {
		Info<LifeModule>(K::Life, "Life", "Particle", "How long each particle lives", true, false,
			[](const LifeModule& v, Out& out, In& in) { out.Inputs[0] = in.Pack(v.Seconds); }),
		Info<ShapeModule>(K::Shape, "Shape", "Place", "Where particles are spawned: in or on a shape around the source",
			true, false,
			[](const ShapeModule& v, Out& out, In& in)
			{
				const vec3 size = v.Shape == ParticleShape::Box    ? v.Size * 0.5f
								  : v.Shape == ParticleShape::Ring ? vec3(v.Radius, v.Thickness, 0)
																   : vec3(v.Radius, v.Height * 0.5f, 0);
				out.P0 = vec4(size, static_cast<float>(v.Shape));
				out.P1.x = FromBool(v.IsHollow);
				out.Inputs[0] = in.Pack(v.Offset);
			}),
		Info<VelocityModule>(K::Velocity, "Velocity", "Velocity", "The initial velocity of the particles", true, false,
			[](const VelocityModule& v, Out& out, In& in) { out.Inputs[0] = in.Pack(v.Velocity); }),
		Info<ConeModule>(K::Cone, "Velocity in a Cone", "Velocity", "Emits the particles in a cone", true, false,
			[](const ConeModule& v, Out& out, In& in)
			{
				out.P0 = vec4(AxisOf(v.Axis), std::cos(glm::radians(v.Angle)));
				out.Inputs[0] = in.Pack(v.Speed);
			}),
		Info<OutwardModule>(K::Outward, "Velocity Outward", "Velocity",
			"Emits the particles away from the source, each in its own direction. Place it after a Shape", true, false,
			[](const OutwardModule& v, Out& out, In& in) { out.Inputs[0] = in.Pack(v.Speed); }),
		Info<InheritModule>(K::Inherit, "Inherit Velocity", "Velocity",
			"Adds the velocity of a moving source to the particles", true, false,
			[](const InheritModule& v, Out& out, In& in) { out.Inputs[0] = in.Pack(v.Amount); }),
		Info<SizeModule>(K::Size, "Size", "Look", "The size of the particles, or in Update how it changes", true, true,
			[](const SizeModule& v, Out& out, In& in) { out.Inputs[0] = in.Pack(v.Size); }),
		Info<ColorModule>(K::Color, "Color", "Look",
			"The color and opacity of the particles, or in Update how they change", true, true,
			[](const ColorModule& v, Out& out, In& in) { out.Inputs[0] = in.Pack(v.Color); }),
		Info<TurnModule>(K::Turn, "Turn", "Look", "The initial rotation of the particles", true, false,
			[](const TurnModule& v, Out& out, In& in) { out.Inputs[0] = InRadians(in.Pack(v.Degrees)); }),
		Info<SpinModule>(K::Spin, "Spin", "Look", "The rotation speed of the particles, or in Update: rotates them",
			true, true, [](const SpinModule& v, Out& out, In& in) { out.Inputs[0] = InRadians(in.Pack(v.Speed)); }),
		Info<FrameModule>(K::Frame, "Frame", "Look", "The frame of a sheet that the particles show", true, false,
			[](const FrameModule& v, Out& out, In& in) { out.Inputs[0] = in.Pack(v.Frame); }),
		Info<ForceModule>(K::Force, "Force", "Forces", "The same acceleration everywhere: gravity, or rising smoke",
			false, true, [](const ForceModule& v, Out& out, In& in) { out.Inputs[0] = in.Pack(v.Acceleration); }),
		Info<DragModule>(K::Drag, "Drag and Wind", "Forces",
			"Air resistance that slows the particles down, or wind that carries them along", false, true,
			[](const DragModule& v, Out& out, In& in)
			{
				out.Inputs[0] = in.Pack(v.Drag);
				out.Inputs[1] = in.Pack(v.Wind);
			}),
		Info<NoiseModule>(K::Noise, "Turbulence", "Forces", "Turbulence that never bunches the particles up", false,
			true,
			[](const NoiseModule& v, Out& out, In& in)
			{
				out.P0 = vec4(1 / std::max(v.SwirlSize, 0.01f), v.Speed, 0, 0);
				out.Inputs[0] = in.Pack(v.Strength);
			}),
		Info<VortexModule>(K::Vortex, "Vortex", "Forces", "Moves the particles around an axis", false, true,
			[](const VortexModule& v, Out& out, In& in)
			{
				out.P0 = vec4(AxisOf(v.Axis), 0);
				out.P1 = vec4(v.Center, 0);
				out.Inputs[0] = in.Pack(v.Strength);
				out.Inputs[1] = in.Pack(v.Pull);
			}),
		Info<AttractModule>(K::Attract, "Attraction", "Forces", "Pulls the particles toward a point", false, true,
			[](const AttractModule& v, Out& out, In& in)
			{
				out.P0 = vec4(v.Radius, v.KillRadius, 0, 0);
				out.P1 = vec4(v.Center, 0);
				out.Inputs[0] = in.Pack(v.Strength);
			}),
		Info<SpeedLimitModule>(K::SpeedLimit, "Speed Limit", "Velocity", "Limits the speed of the particles", false,
			true, [](const SpeedLimitModule& v, Out& out, In& in) { out.Inputs[0] = in.Pack(v.Speed); }),
		Info<SizeBySpeedModule>(K::SizeBySpeed, "Size by Speed", "Look",
			"Changes the size of the particles with their speed", false, true,
			[](const SizeBySpeedModule& v, Out& out, In& in)
			{
				out.P0.x = 1 / std::max(v.Speed, 0.01f);
				out.Inputs[0] = in.Pack(v.Factor);
			}),
		Info<FramesModule>(K::Frames, "Play Frames", "Look", "Plays the frames of a sheet one after the other", false,
			true,
			[](const FramesModule& v, Out& out, In&)
			{
				out.P0 = vec4(static_cast<float>(v.First), static_cast<float>(v.Count),
					v.OverLife ? v.Loops : v.FramesPerSecond, FromBool(v.OverLife));
			}),
		Info<CollideModule>(K::Collide, "Collision", "Forces",
			"With surfaces that the camera sees, or with the ground. Always executed last, whatever its place in the "
			"list",
			false, true,
			[](const CollideModule& v, Out& out, In& in)
			{
				out.P0 = vec4(static_cast<float>(v.CollideWith),
					v.CollideWith == ParticleObstacle::Ground ? v.Height : v.Thickness,
					static_cast<float>(v.OnCollision), v.Radius);
				out.Inputs[0] = in.Pack(v.Bounce);
				out.Inputs[1] = in.Pack(v.Friction);
			}),
	};
}

// What is as it comes is left out, also inside of values.
Json Differences(const Type& type, const void* values, const void* standard)
{
	Json out = Json::MakeObject();
	for (const Field& field : type.Fields)
	{
		const void* value = static_cast<const std::byte*>(values) + field.Offset;
		const void* usual = static_cast<const std::byte*>(standard) + field.Offset;
		if (!AreEqual(*field.ValueType, value, usual))
			out.Set(field.Name, ToJson(*field.ValueType, value));
	}
	return out;
}

} // namespace

const ParticleModuleInfo& InfoOf(ParticleModuleKind kind)
{
	static const auto infos = MakeInfos();
	assert(kind < ParticleModuleKind::Count && infos[static_cast<size_t>(kind)].Kind == kind);
	return infos[static_cast<size_t>(kind)];
}

Json WithoutStandards(ParticleModuleKind kind, const void* values)
{
	const Type& type = *InfoOf(kind).Values;
	const AnyValue standard(type);
	Json out = Differences(type, values, standard.Data());
	// A value starts from nothing when it is read, not from what the module comes with. So all of it that counts is
	// written, and nothing else.
	for (Json::Member& member : out.AsObject())
	{
		const Field& field = *type.FindField(member.Name);
		if (field.ValueType->Kind != TypeKind::Struct)
			continue;
		const AnyValue plain(*field.ValueType);
		Json inner = Differences(*field.ValueType, static_cast<const std::byte*>(values) + field.Offset, plain.Data());
		std::erase_if(inner.AsObject(),
			[&](const Json::Member& part)
			{
				return !Counts(*field.ValueType, *field.ValueType->FindField(part.Name),
					static_cast<const std::byte*>(values) + field.Offset);
			});
		member.Value = std::move(inner);
	}
	return out;
}

ParticleModule MakeParticleModule(ParticleModuleKind kind, const Json& values)
{
	ParticleModule module{.Kind = kind};
	AnyValue all(*InfoOf(kind).Values);
	[[maybe_unused]] const Result<void> good = SetFields(all.GetType(), all.Data(), values, "Values");
	assert(good);
	module.Values = WithoutStandards(kind, all.Data());
	return module;
}

} // namespace Engine
