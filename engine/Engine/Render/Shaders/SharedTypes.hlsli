#pragma once
// What the program hands to the shaders. Included by both sides, so that they cannot disagree.
#ifdef __cplusplus
#include "Engine/Math/Math.h"

#include <cstdint>

namespace Engine::Shaders
{
using float2 = vec2;
using float3 = vec3;
using float4 = vec4;
using float4x4 = mat4;
using uint = uint32_t;
using uint2 = uvec2;
using uint3 = uvec3;
using uint4 = uvec4;
#endif

static const uint NoTexture = 0xffffffff;
static const uint SamplerCount = 18; // Two filters, and for each three ways to go on along U and three along V.
static const uint MostTextures = 16384;
static const uint MostSuns = 4;
static const uint CascadeCount = 4;
static const uint ClusterColumns = 16;
static const uint ClusterRows = 9;
static const uint ClusterSlices = 24;

static const uint LightIsSun = 0;
static const uint LightIsPoint = 1;
static const uint LightIsSpot = 2;

static const uint MaterialIsCutout = 1;
static const uint MaterialIsTransparent = 2;
static const uint MaterialIsUnlit = 4;
static const uint MaterialUsesSecondUv = 8; // For the occlusion.
static const uint MaterialIsMissing = 16;
static const uint DetailOnSecondUv = 32;
static const uint DetailUsesVertexAlpha = 64;

static const uint SmoothClampedSampler = 8; // Of the samplers: it goes on at the edges with what is there.
static const uint TilesAcross = 16;			// Of a square of a map.
static const uint NoTile = 0xffffffff;
static const uint MissingTile = 0xfffffffe; // The texture has no such frame.
static const uint TileFrame = 0xffffff;
static const uint TileIsFlippedX = 0x1000000;
static const uint TileIsFlippedY = 0x2000000;
static const uint TileIsTurned = 0x4000000;
static const float LeastSolid = 0.1f; // What is less opaque than this is not part of a sprite's shape.

static const uint FrameLastMip = 0xff;
static const uint FrameIsPixelated = 0x100;
static const uint FrameIsPlain = 0x200; // Without a picture: white.
static const uint FrameIsMissing = 0x400;

static const uint SpriteIsTiles = 1;
static const uint SpriteIsTiled = 2;
static const uint SpriteIsSliced = 4;
static const uint SpriteIsLit = 8;
static const uint SpriteAddsLight = 16;
static const uint SpriteOutlineShift = 8; // Above that: as InstanceOutline.

static const uint InstanceOutline = 3; // Of its flags. 0: none. 1: selected. 2: the main one of what is selected.
static const uint InstanceTakesNoDecals = 4;

static const uint ShowOcclusion = 1;
static const uint ShowNormals = 2;

struct FrameConstants
{
	float4x4 ClipFromWorld;
	float4x4 WorldFromClip;
	float4x4 ViewFromWorld;
	float3 CameraPosition;
	uint IsOrthographic;
	float3 CameraForward;
	float Near;
	float2 ScreenSize;
	float2 PixelSize; // 1 / ScreenSize
	float2 ViewScale; // From clip space to directions in view space, or to metres in an orthographic view.
	float Far;        // Of an orthographic view only.
	float SliceScale;
	float SliceOffset; // slice = log2(depth) * SliceScale + SliceOffset
	uint SunCount;
	int ShadowedSun; // -1: none
	float ShadowDistance;
	float3 SkyTurnX; // The rows of the matrix that turns the world to the sky.
	float SkyLight;  // Its intensity.
	float3 SkyTurnZ;
	float SkyLastMip;
	float Occlusion;
	float SunShadowTexel; // 1 / the maps' size.
	float LampShadowTexel;
	uint Show;
	float AirPerMetre; // How much of the reach of the haze's volume a metre is. 0: there is no haze.
	float Seconds;	   // That this view has been drawn for.
	float Clock;	   // Seconds of the game. Shaders made of nodes move by it.
	uint ProbeVolumes; // Boxes in which light bounces.
	uint TracesMirrors; // What smooth surfaces mirror is found by rays, so they leave it out and say how much it is.
	uint HasDecals;		// Some lie on what is solid in this picture.
	uint Unused0;
	uint Unused1;
	float3 FogLight; // Its color with the intensity.
	float FogDensity; // For each metre. 0: there is none.
	float FogStart;
	float FogHeight;
	float FogFalloff;
	float FogMost;
	float FogOnSky;
	uint CloudPixels; // As PixelsWide of a CloudViewPush. 0: no thick clouds are seen in this picture.
	uint2 Unused2;
};

struct CloudViewPush
{
	uint PixelsWide; // How many of the picture one ray stands for, in both directions.
	uint Nearest;	 // The layer that all rays meet first, when none reaches into the other one.
	uint HasAir;	 // There is an atmosphere. Without one there are only clouds that somebody has put somewhere.
	uint Unused0;
};

struct ShaftLight // That is seen in the air.
{
	uint Light;	 // Which one of all.
	float Dust;	 // How much of its light a metre of air scatters.
	float Reach; // Metres along the view, beyond which there is none. Of a sun only.
	uint Unused;
};

struct ShaftPush
{
	uint LightCount;
	float CloudShare; // How clearly the shadows of thick clouds are seen in the haze. 0: there are none.
	uint IsMoon;	  // It is the moon that shines through them.
	uint CloudPixels; // CloudViewPush::PixelsWide. 0: no cloud is in the picture.
};

struct FocusPush
{
	uint2 WholeSize; // Of the picture.
	uint2 Size;		 // Of half of it, in which circles are gathered.
	float SharpFrom; // Metres along the view.
	float SharpTo;
	float FarRadius;  // Of the circle that something endlessly far away becomes, in pixels of the whole picture.
	float MostRadius; // No circle is larger, in front either.
	uint TileSize;
	uint Mip;
};
static const uint FocusMips = 5; // Enough for the largest circles of a picture 4320 pixels high.
static const int FocusReach = 3; // So many groups of pixels the largest circle goes beyond its own.

struct MotionConstants
{
	float4x4 ClipBefore;		 // From the world to the picture, some time before this one.
	float4x4 ClipBeforeFromClip; // Of what has not moved since.
	float2 Size;
	float Share; // Of the way since then: half of what is seen of it.
	float Most;	 // So many pixels of it at most.
	uint2 PixelCount;
	uint TileSize;
	uint Unused;
};
static const float NotMoved = 32768;	 // In place of a way: it is where it was.
static const uint MostMotionPairs = 8; // Of places that a pixel looks at, along each of two ways.

static const uint AirVolumeSize = 32;	  // Pixels across, down and into the distance.
static const float AirVolumeReach = 100; // Kilometres of air.

struct AirMix // What is in the air at sea level, for each kilometre of a ray.
{
	float3 Rayleigh; // Scattered by the air itself.
	float HazeGlow;	 // How far forward haze scatters, 0 to 1.
	float3 Haze;	 // Scattered by haze.
	float Unused0;
	float3 HazeLoss; // Scattered and swallowed by haze.
	float Unused1;
	float3 Ozone; // Swallowed.
	float Unused2;
	float3 Ground; // The colour of the Earth.
	float Unused3;
};

struct SkyMoment // The sky at a time of a day.
{
	AirMix Air;
	float3 ToSun;
	float SunTurn;	   // Where it stands around the vertical, in radians.
	float3 SunLight;   // Above the air.
	float SunRadius;   // Radians.
	float3 ToMoon;
	float MoonRadius;
	float3 MoonLight;
	float Starlight;   // How plainly stars can be seen, 0 to 1.
	float3 NightGlow;  // Of the sky itself, without a moon.
	float Shown;	   // How bright the scene is against noon.
	float3 GroundLight; // What the ground beyond the scene sends back.
	float Clouds;
	float3 CloudLight; // What falls on them, 9 km up.
	float CloudDrift;
	float3 StarsX; // The rows of the matrix that turns the world to the stars.
	float Stars;
	float3 StarsY;
	float MilkyWay;
	float3 StarsZ;
	float SunDisc;	   // How bright the sun itself is drawn.
	float Brightest;   // The sky is drawn no brighter.
	float SkyOnThings; // How much more light falls from it on things than is drawn.
	float Unused0;
	float Unused1;
	float3 MoonLitFrom; // Where the light on the moon's face comes from.
	float Unused2;
};

static const uint CloudLayers = 2; // Low ones, and others in the middle of the sky.
static const float CloudPeriod = 64000; // After so many metres all of it begins again, times how large they are to be.
static const uint3 CloudLightSize = uint3(256, 32, 256); // Of the tables of one layer.
static const uint CloudBins = 2048;
static const uint CloudScattered = 0; // The patterns that heaps stand in.
static const uint CloudRows = 1;
static const uint CloudWaves = 2;
static const uint CloudCells = 3;
static const uint CloudLenses = 4;

struct CloudLayer // In metres.
{
	float Cover;	 // The share of the sky that they hide. 0: there are none.
	float Density;	 // How much light they take away in a metre where they are densest.
	float Bottom;	 // Above the ground,
	float Thickness; // and from there to the highest tops.
	float Drift;	 // How far the wind has carried them,
	float Risen;	 // and how far what they are made of has risen in them meanwhile.
	float Period;	 // After so many metres they begin again.
	float Shear;	 // How far they lean forward with each metre of height.
	float Detail;	 // How far their bumps stand out,
	float Bumps;	 // and how many of the noise's periods fit into theirs. A whole number.
	float Anvil;	 // How far the tops of storms spread, from 0 to 1.
	float Lift;		 // How round they are below. 0: they stand on a flat bottom.
	uint Pattern;
	uint Cells; // How many heaps stand beside each other in a period.
	uint Unused0;
	uint Unused1;
};

struct CloudSky // The thick clouds of an atmosphere. Their light is as bright as that of SkyMoment.
{
	float3 ToLight; // To what shines on them, the sun or the moon. Along the wind, as TurnToWind makes it.
	float Unused0;
	float3 Light; // Above the air.
	float Unused1;
	float3 FromSky; // The light around them, as bright as it is on average in all directions.
	float Unused2;
	float3 FromGround;
	float Unused3;
	float2 Along; // Where the wind blows to.
	float2 Unused4;
	CloudLayer Layers[CloudLayers]; // From the lowest up.
};

struct CloudPush
{
	uint Layer;
};

struct CloudLayerShadow
{
	float Drift;
	float Period;
	float Bottom;
	float Top; // No higher than that: there are no clouds.
};

struct CloudShadow // Of thick clouds, on all that lies below them.
{
	float2 Along;
	int Sun; // The one of all suns that shines on them. -1: there are none.
	uint PlacedCount; // How many somebody has put somewhere. The rest is about those.
	CloudLayerShadow Layers[CloudLayers];
	float3 CellsX; // Squares on a plane that the light falls on straight: which ones a place lies in, along one side
	float CellsFromX;
	float3 CellsY; // and along the other.
	float CellsFromY;
	float PlacedTop; // Of the highest one, in the world.
	float3 Unused0;
};

static const uint MostPlacedClouds = 128; // One bit in a uint4 for each.
static const uint PlacedTilesAcross = 32; // Which ones are seen in a part of a picture,
static const uint PlacedTilesDown = 18;
static const uint PlacedCellsAcross = 64; // and which ones cast their shadow into a part of the plane of a CloudShadow.
static const uint PlacedSlotsAcross = 4;  // Their tables lie in textures, 4 x 4 of them in each layer.
static const uint PlacedShapeTexels = 64; // On each side of a table: of their shape,
static const uint PlacedLightTexels = 32; // and of how much light gets into them.
static const uint CloudIsCumulus = 0;
static const uint CloudIsRound = 1;
static const uint CloudIsFlat = 2;
static const uint CloudIsStorm = 3;
static const uint CloudIsLens = 4;

struct PlacedCloud
{
	float4 BoxRow0; // Leads from the world into its box, which reaches from -1 to 1 on each axis.
	float4 BoxRow1;
	float4 BoxRow2;
	float3 Half; // How large that is, from its middle, in units,
	float Unit;	 // which are so many metres. Its bumps are measured in them.
	float3 Color;
	float Density; // How much light it takes away in a unit where it is densest.
	float3 Noise;  // Where its bumps begin in the noise.
	float Detail;  // How far they stand out.
	float3 Slot;   // Where its tables begin in their textures, from 0 to 1,
	float SlotDeep; // and how deep they are. Across they are 1 / PlacedSlotsAcross.
	uint Type;
	uint Seed;
	uint2 Unused0;
};

struct PlacedCloudPush
{
	uint4 Others; // Those that can stand between this one and the light.
	uint Cloud;
	uint3 Unused0;
};

struct JointMatrix // Leads from a mesh as it was bound to its joints to where the joint takes it.
{
	float4 Row0;
	float4 Row1;
	float4 Row2;
};

struct SkinPush
{
	uint VertexCount;
	uint JointCount;
	uint FirstJoint;  // Of the first character. Those of the next follow. Without joints: the first of the ShapeVertices.
	uint FirstVertex; // Where to write them.
};

struct ShapeVertex // Of a mesh whose vertices somebody has set.
{
	float3 Position;
	float Unused;
	float4 Normal;  // All 0: that of the mesh.
	float4 Tangent; // The same.
};

struct Instance
{
	float4 WorldRow0;
	float4 WorldRow1;
	float4 WorldRow2;
	uint Material;
	uint Flags;
	uint FirstValue; // Of its shader made of nodes, in the buffer of their values.
	uint Tint;		 // Its colour is multiplied with it. 0: none. TintOf in Scene.hlsli reads it.
					 // Lines have no colours: there it is how far apart they are, in metres, as the bits of a float.
};

struct MaterialData
{
	float4 Color;
	float3 Emission;
	float CutoutLevel;
	float Metalness;
	float Roughness;
	float NormalStrength;
	float OcclusionStrength;
	float4 UvTurn; // Two rows.
	float2 UvOffset;
	uint Flags;
	uint ColorTexture; // Its place in the table, and in the upper eight bits its sampler's.
	uint MetalRoughTexture;
	uint NormalTexture;
	uint OcclusionTexture;
	uint EmissionTexture;
	uint Detail; // One of those below: how a second layer is put over the color.
	uint DetailTexture;
	uint DetailMask;
	float DetailStrength;
	float2 DetailTiling;
	uint2 Unused;
};

struct DecalData
{
	float4 BoxRow0; // From the world into its box, which reaches from -0.5 to 0.5.
	float4 BoxRow1;
	float4 BoxRow2;
	float3 Size; // Of the box, in metres before its thing was placed.
	float Opacity;
	float FacingScale; // How much of it is seen where a surface leans away from it by an angle: its cosine times this,
	float FacingOffset; // and this added.
	uint Instance;		// Where it is, and its material.
	uint Unused;
};

static const uint DetailIsNone = 0; // As MaterialDetail.
static const uint DetailIsMixed = 1;
static const uint DetailIsMultiplied = 2;
static const uint DetailIsMultipliedTwice = 3;
static const uint DetailIsAdded = 4;
static const uint DetailIsSubtracted = 5;
static const uint DetailIsSoftLight = 6;

struct FrameData // A part of a picture. In pixels, two numbers of 16 bits in each: X or left, and above it Y or top.
{
	uint At;
	uint Size;
	uint2 Border; // Left and top, right and bottom.
	uint Texture;
	uint PictureSize;
	uint Flags;
	uint UploadedSize;
};

struct SpriteData // A sprite, or a square of the tiles of a map.
{
	float3 Corner; // Of the picture or the whole map: the lower left one.
	uint Frame;	   // In the buffer of frames. Of tiles: the first one of their texture.
	float3 Right;  // Along its lower side; of tiles along that of one cell.
	uint Flags;
	float3 Up;
	uint FirstTile; // In the buffer of tiles.
	uint2 Color;	// Four numbers of 16 bits.
	uint2 Extent;	// Two floats: how many pixels it is long and high. Of tiles two integers: its first cell.
};

static const uint ItemHasPicture = 1; // Otherwise it is a plain area.
static const uint ItemIsTiled = 2;
static const uint ItemIsSliced = 4;
static const uint ItemIsLetter = 8;
static const uint ItemIsSmooth = 16; // A letter that is not drawn pixel for pixel.
static const uint ItemIsShadow = 32;
static const uint ItemIsInnerShadow = 64; // Of its own edge, into it.
static const uint ItemGradientShift = 8; // As PictureGradient.
static const uint ItemPartShift = 12;	 // As PicturePart.

struct InterfaceItem // Of the interface of a game: a rectangle with round corners, its shadow, or a letter.
{
	float2 At;	 // Where its upper left corner is in the picture,
	float2 X;	 // how far one of its units goes to the right there,
	float2 Y;	 // and one down.
	float2 Size; // In its units. Those of a letter are its pixels.
	uint2 Color; // Four numbers of 16 bits: the screen's and not those of light, as all here. Above 1 for a picture.
	uint2 SecondColor;
	uint2 BorderColor;
	uint Flags;
	uint Frame;	   // In the buffer of frames. Of a letter: where its pixels begin in that of letters.
	float2 Extent; // Of its frame, in the frame's pixels, if it is tiled or sliced. Of a shadow: how far it was moved.
	float Radius;
	float Border;	 // Of a shadow: how much farther it reaches than what throws it.
	float BorderOut; // So much of the border lies around it.
	float Softness;	 // Of a shadow.
	float Part;
	int Clip; // In the buffer of clips. -1: none.
};

struct InterfaceClip // What is outside of it is not seen.
{
	float2 At; // As in InterfaceItem.
	float2 X;
	float2 Y;
	float2 Size;
	float Radius;
	int Next; // What is outside of that is not seen either. -1: that is all.
	uint2 Unused;
};

struct InterfacePush
{
	float2 PixelSize;
	uint IsTargetSrgb;
	uint Dither;
};

struct LightData
{
	float3 Position;
	float InverseRangeSquared;
	float3 Color; // With the intensity.
	uint Kind;
	float3 Direction; // Along which it shines.
	float ShadowSoftness;
	float ConeScale;
	float ConeOffset;
	int FirstShadow; // -1: none. A point light has six.
	uint RayShadow;	 // Which of the shadows that were traced is its own, from 1. 0: none.
};

struct ShadowView
{
	float4x4 ShadowFromWorld; // To texture coordinates and depth.
	float TexelSize;          // In the world; of a lamp, a metre away from it.
	float Unused0;
	float Unused1;
	float Unused2;
};

struct ClusterRange
{
	uint First;
	uint Count;
};

struct ShadowPush
{
	float4x4 ClipFromWorld;
	float3 Eye; // The camera's, and as FrameConstants.Clock: for shaders made of nodes.
	float Clock;
};

struct NodePicturePush
{
	float2 Corner; // Of its square in the target, in pixels.
	float Size;
	float Clock; // As FrameConstants.Clock.
	uint FirstValue;
	uint Material;
	uint Unused0;
	uint Unused1;
};

struct OcclusionPush
{
	float Radius;
	uint Mip;
	uint Unused0;
	uint Unused1;
};

struct SkyPush
{
	float3 Color; // Of a sky without a picture.
	uint HasPicture;
	uint Size;
	uint SourceSize;
	float Roughness;
	uint IsDiffuse;
	uint Samples;
	uint Unused0;
	uint Unused1;
	uint Unused2;
};

struct BloomPush
{
	float2 SourcePixel; // 1 / size
	uint2 TargetSize;
	uint IsFirst;
	float Spread;
	uint Unused0;
	uint Unused1;
};

struct ExposurePush
{
	float Compensation; // As factors, not in EV.
	float Darkest;
	float Brightest;
	float Adaptation; // How much of the way to the new value is gone, 0 to 1.
	uint IsAutomatic;
	uint2 Size;
	uint Unused;
};

struct FinishPush
{
	float2 PixelSize;
	float Bloom;
	uint Tone;
	uint IsTargetSrgb;
	uint Dither;
	float Contrast; // These four as in PostProcessing.
	float Shadows;
	float Highlights;
	float Saturation;
	uint2 Unused;
};

struct OverlayPush // Colours in the screen's numbers.
{
	float4 Outline;
	float4 MainOutline;
	float4 GridColor;
	float3 AxisX;
	float GridStep; // Metres. 0: no grid.
	float3 AxisZ;
	float OutlineWidth; // Pixels. 0: nothing is outlined.
	uint IsTargetSrgb;
	float OutlineTurn; // How far OutlineRun has gone around, 0 to 1.
	float GlowWidth;   // Pixels beyond the line. 0: it does not glow.
	float Glow;        // How strongly, 0 to 1.
	float3 OutlineRun; // Goes around the main line.
	uint CloudPixels;  // CloudViewPush::PixelsWide. 0: there are no thick clouds in the picture.
	float2 OutlineMiddle; // Around this pixel.
	float Unused1;
	float Unused2;
};

struct OverlayLine
{
	float4 Color;
	float3 From;
	float Width; // Pixels.
	float3 To;
	float Behind; // The share of it that is seen where something hides it.
};

struct OverlayFace
{
	float4 Color;
	float4 Corners[4]; // The last number of the first one: the share that is seen where something hides it.
};

// What the exposure pass keeps from one picture to the next.
struct ExposureState
{
	float Used;    // What this picture's light was multiplied with while it was drawn.
	float Current; // What it should have been.
};

#ifdef __cplusplus
} // namespace Engine::Shaders
#endif
