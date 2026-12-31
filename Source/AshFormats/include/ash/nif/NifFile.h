// NIF 4.0.0.2 reader (meshes, animation .kf). Spec: spec/nif.md.
// No exceptions, no UE dependency. All blocks are parsed; files with an unknown block type fail
// (the format has no block sizes, so unknown blocks cannot be skipped).
#pragma once

#include "ash/Export.h"

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace ash::nif {

using Vec2 = std::array<float, 2>;
using Vec3 = std::array<float, 3>;
using Vec4 = std::array<float, 4>;   // also RGBA colours and quaternions (w, x, y, z)
using Mat3 = std::array<float, 9>;   // row-major as stored
constexpr int32_t kNullRef = -1;

enum class BlockType : uint16_t {
#define ASH_NIF_BLOCK(name) name,
#include "ash/nif/NifBlockTypes.inc"
#undef ASH_NIF_BLOCK
    Count
};
ASH_API const char* blockTypeName(BlockType t);

// ---- Base classes -----------------------------------------------------------------------------

struct NiObject {
    BlockType type{};
    uint32_t index = 0;
    uint64_t fileOffset = 0;  // offset of the type string
    virtual ~NiObject() = default;
};

struct NiObjectNET : NiObject {
    std::string name;
    int32_t extraData = kNullRef;
    int32_t controller = kNullRef;
};

struct BoundingVolume {
    uint32_t kind = 0;  // 0 sphere, 1 box, 2 capsule, 4 union, 5 half-space (spec §4)
    Vec3 center{};
    float radius = 0;
    Mat3 axes{};
    Vec3 extents{};
    std::vector<BoundingVolume> children;
};

struct NiAVObject : NiObjectNET {
    uint16_t flags = 0;
    Vec3 translation{};
    Mat3 rotation{1, 0, 0, 0, 1, 0, 0, 0, 1};
    float scale = 1;
    Vec3 velocity{};
    std::vector<int32_t> properties;
    bool hasBoundingVolume = false;
    BoundingVolume boundingVolume;
};

// NiNode and its layout-identical subclasses (RootCollisionNode, NiBSAnimationNode, ...).
struct NiNode : NiAVObject {
    std::vector<int32_t> children;
    std::vector<int32_t> effects;
};

// NiSwitchNode and NiLODNode: only one of the branches is there at a time. `children` holds that one, so that whoever walks the scene
// needs to know nothing of it; NifFile::turn puts another in its place.
struct NiSwitchNode : NiNode {
    std::vector<int32_t> branches;
    uint32_t index = 0;
};
// Whether a block of this type is an NiNode.
inline bool isNodeType(BlockType t) {
    switch (t) {
        case BlockType::NiNode: case BlockType::RootCollisionNode: case BlockType::NiBSAnimationNode:
        case BlockType::NiBSParticleNode: case BlockType::NiBillboardNode: case BlockType::AvoidNode:
        case BlockType::NiSwitchNode: case BlockType::NiLODNode: case BlockType::NiCollisionSwitch: case BlockType::NiSortAdjustNode:
            return true;
        default: return false;
    }
}

struct NiPointLight : NiAVObject {
    std::vector<int32_t> affectedNodes;
    float dimmer = 0;
    Vec3 ambient{}, diffuse{}, specular{};
    Vec3 attenuation{};
};

struct NiCamera : NiAVObject {
    std::array<float, 6> frustum{};  // left, right, top, bottom, near, far
    std::array<float, 4> viewport{};
    float lodAdjust = 0;
    int32_t scene = kNullRef;
    std::vector<uint32_t> unknown;
};

struct NiTextureEffect : NiAVObject {
    std::vector<int32_t> affectedNodes;  // NiDynamicEffect
    Mat3 modelProjection{};
    Vec3 modelTranslation{};
    uint32_t filter = 0, clamp = 0, effectType = 0, coordGen = 0;
    int32_t sourceTexture = kNullRef;
    uint8_t clippingPlane = 0;
    Vec4 plane{};
    int16_t ps2L = 0, ps2K = 0;
    uint16_t unknown = 0;
};

// NiTriShape, NiRotatingParticles, NiAutoNormalParticles.
struct NiGeometry : NiAVObject {
    int32_t data = kNullRef;
    int32_t skin = kNullRef;
};

// ---- Geometry data ----------------------------------------------------------------------------

struct NiGeometryData : NiObject {
    uint16_t numVertices = 0;
    std::vector<Vec3> vertices;
    std::vector<Vec3> normals;
    Vec3 center{};
    float radius = 0;
    std::vector<Vec4> colors;
    std::vector<std::vector<Vec2>> uvSets;
};

struct NiTriShapeData : NiGeometryData {
    uint16_t numTriangles = 0;
    std::vector<std::array<uint16_t, 3>> triangles;
    std::vector<std::vector<uint16_t>> matchGroups;
};

struct NiParticlesData : NiGeometryData {
    uint16_t numParticles = 0;
    float particleRadius = 0;
    uint16_t numActive = 0;
    std::vector<float> sizes;
    std::vector<Vec4> rotations;  // NiRotatingParticlesData only
};

// ---- Skinning ---------------------------------------------------------------------------------

struct NiSkinInstance : NiObject {
    int32_t data = kNullRef;
    int32_t skeletonRoot = kNullRef;
    std::vector<int32_t> bones;
};

struct SkinWeight {
    uint16_t vertex = 0;
    float weight = 0;
};
struct SkinBone {
    Mat3 rotation{};
    Vec3 translation{};
    float scale = 1;
    Vec3 boundsCenter{};
    float boundsRadius = 0;
    std::vector<SkinWeight> weights;
};
struct NiSkinData : NiObject {
    Mat3 rotation{};
    Vec3 translation{};
    float scale = 1;
    int32_t partition = kNullRef;
    std::vector<SkinBone> bones;
};

// ---- Properties -------------------------------------------------------------------------------

struct NiProperty : NiObjectNET {
    uint16_t flags = 0;
};

struct NiMaterialProperty : NiProperty {
    Vec3 ambient{}, diffuse{}, specular{}, emissive{};
    float glossiness = 0, alpha = 1;
};

struct NiStencilProperty : NiProperty {
    uint8_t enabled = 0;
    std::array<uint32_t, 6> test{};
    uint32_t draw = 0;  // 3: both sides
};

struct NiAlphaProperty : NiProperty {
    uint8_t threshold = 0;
};

struct NiVertexColorProperty : NiProperty {
    uint32_t vertexMode = 0, lightingMode = 0;
};

struct TexDesc {
    bool present = false;
    int32_t source = kNullRef;
    uint32_t clamp = 0, filter = 0, uvSet = 0;
    int16_t ps2L = 0, ps2K = 0;
    uint16_t unknown = 0;
};
struct NiTexturingProperty : NiProperty {
    uint32_t applyMode = 0;
    uint32_t textureCount = 0;
    // Slots: 0 base, 1 dark, 2 detail, 3 gloss, 4 glow, 5 bump, 6+ decal (spec §5).
    std::vector<TexDesc> textures;
    float bumpLumaScale = 0, bumpLumaOffset = 0;
    Vec4 bumpMatrix{};
};

struct NiSourceTexture : NiObjectNET {
    bool external = true;
    std::string fileName;
    uint8_t unknownByte = 0;
    int32_t pixelData = kNullRef;
    uint32_t pixelLayout = 0, useMipmaps = 0, alphaFormat = 0;
    uint8_t isStatic = 1;
};

struct NiPixelData : NiObject {
    uint32_t pixelFormat = 0;
    std::array<uint32_t, 4> colorMasks{};
    uint32_t bitsPerPixel = 0;
    std::array<uint8_t, 8> unknown8{};
    int32_t palette = kNullRef;
    struct Mip { uint32_t width = 0, height = 0, offset = 0; };
    std::vector<Mip> mipmaps;
    uint32_t bytesPerPixel = 0;
    std::vector<uint8_t> pixels;
};

// ---- Extra data -------------------------------------------------------------------------------

struct NiExtraData : NiObject {
    int32_t next = kNullRef;
    uint32_t bytesRemaining = 0;
};
struct NiStringExtraData : NiExtraData {
    std::string value;
};
struct TextKey {
    float time = 0;
    std::string text;
};
struct NiTextKeyExtraData : NiExtraData {
    std::vector<TextKey> keys;
};
struct NiVertWeightsExtraData : NiExtraData {
    std::vector<float> weights;
};

// ---- Keys & controllers -----------------------------------------------------------------------

// Interpolation: 1 linear, 2 quadratic (with tangents), 3 TBC, 4 XYZ rotation (spec §6).
template <typename T>
struct Key {
    float time = 0;
    T value{};
    T forward{}, backward{};     // quadratic
    Vec3 tbc{};                  // tension, bias, continuity
};
template <typename T>
struct KeyGroup {
    uint32_t interpolation = 0;
    std::vector<Key<T>> keys;
};

struct NiTimeController : NiObject {
    int32_t next = kNullRef;
    uint16_t flags = 0;
    float frequency = 1, phase = 0, startTime = 0, stopTime = 0;
    int32_t target = kNullRef;
};
// NiKeyframeController, NiVisController, NiAlphaController, NiMaterialColorController,
// NiGeomMorpherController, NiUVController: a single data reference (plus small extras).
struct NiSingleDataController : NiTimeController {
    int32_t data = kNullRef;
    uint16_t unknownShort = 0;  // NiUVController
    uint8_t unknownByte = 0;    // NiGeomMorpherController
};
struct NiFlipController : NiTimeController {
    uint32_t slot = 0;
    float start = 0, each = 0;  // seconds one picture stays
    std::vector<int32_t> sources;
};
struct NiPathController : NiTimeController {
    int32_t bankDir = 0;
    float maxBankAngle = 0, smoothing = 0;
    int16_t followAxis = 0;
    int32_t pathData = kNullRef, percentData = kNullRef;
};

struct Particle {
    Vec3 velocity{}, rotationAxis{};
    float age = 0, lifeSpan = 0, lastUpdate = 0;
    uint16_t spawnGeneration = 0, code = 0;
};
// NiParticleSystemController and NiBSPArrayController.
struct NiParticleSystemController : NiTimeController {
    float speed = 0, speedRandom = 0, verticalDir = 0, verticalAngle = 0, horizontalDir = 0, horizontalAngle = 0;
    Vec3 normal{};
    Vec4 color{};
    float size = 0, emitStart = 0, emitStop = 0;
    uint8_t unknownByte = 0;
    float emitRate = 0, lifetime = 0, lifetimeRandom = 0;
    uint16_t emitFlags = 0;
    Vec3 startRandom{};
    int32_t emitter = kNullRef;
    uint16_t unknownShort2 = 0;
    float unknownFloat = 0;
    uint32_t unknownInt1 = 0, unknownInt2 = 0;
    uint16_t unknownShort3 = 0;
    uint16_t numValid = 0;
    std::vector<Particle> particles;
    int32_t unknownRef = kNullRef;
    int32_t modifier = kNullRef;
    int32_t unknownRef2 = kNullRef;
    uint8_t trailer = 0;
};

struct NiKeyframeData : NiObject {
    uint32_t rotationType = 0;
    std::vector<Key<Vec4>> rotations;      // quaternion keys (types 1-3)
    std::array<KeyGroup<float>, 3> xyzRotations;  // type 4
    KeyGroup<Vec3> translations;
    KeyGroup<float> scales;
};
struct NiFloatData : NiObject { KeyGroup<float> keys; };
struct NiPosData : NiObject { KeyGroup<Vec3> keys; };
struct NiColorData : NiObject { KeyGroup<Vec4> keys; };
struct NiVisData : NiObject {
    struct VisKey { float time = 0; uint8_t visible = 0; };
    std::vector<VisKey> keys;
};
struct NiUVData : NiObject { std::array<KeyGroup<float>, 4> groups; };
struct NiMorphData : NiObject {
    uint32_t numVertices = 0;
    uint8_t relativeTargets = 0;
    struct Morph { KeyGroup<float> keys; std::vector<Vec3> vertices; };
    std::vector<Morph> morphs;
};

// ---- Particle modifiers -----------------------------------------------------------------------

struct NiParticleModifier : NiObject {
    int32_t next = kNullRef;
    int32_t controller = kNullRef;
};
struct NiParticleGrowFade : NiParticleModifier { float grow = 0, fade = 0; };
struct NiGravity : NiParticleModifier {
    float decay = 0, force = 0;
    uint32_t fieldType = 0;
    Vec3 position{}, direction{};
};
struct NiParticleColorModifier : NiParticleModifier { int32_t colorData = kNullRef; };
struct NiParticleRotation : NiParticleModifier {
    uint8_t randomAxis = 0;
    Vec3 axis{};
    float speed = 0;
};
struct NiPlanarCollider : NiParticleModifier {
    // bounce, width, height, position[3], xAxis[3], yAxis[3], normal[3], distance (spec §7)
    std::vector<float> values;
};

// ---- File -------------------------------------------------------------------------------------

struct NifError {
    std::string message;
    uint64_t offset = 0;
    int32_t block = -1;
};

class ASH_API NifFile {
public:
    // Move-only (owns unique_ptrs); explicit so exported (dllexport) classes compile.
    NifFile() = default;
    NifFile(const NifFile&) = delete;
    NifFile& operator=(const NifFile&) = delete;
    NifFile(NifFile&&) = default;
    NifFile& operator=(NifFile&&) = default;

    bool parse(const uint8_t* data, size_t size, NifError& err);
    // Turns every switch of this name (in any case) to its given branch, or to its first if it has fewer; false when there is none.
    bool turn(const std::string& switchName, uint32_t branch);

    const std::string& headerLine() const { return headerLine_; }
    uint32_t version() const { return version_; }
    const std::vector<std::unique_ptr<NiObject>>& blocks() const { return blocks_; }
    const std::vector<int32_t>& roots() const { return roots_; }

    const NiObject* block(int32_t ref) const {
        return ref >= 0 && size_t(ref) < blocks_.size() ? blocks_[size_t(ref)].get() : nullptr;
    }
    template <typename T>
    const T* get(int32_t ref) const { return static_cast<const T*>(block(ref)); }

private:
    std::string headerLine_;
    uint32_t version_ = 0;
    std::vector<std::unique_ptr<NiObject>> blocks_;
    std::vector<int32_t> roots_;
};

}  // namespace ash::nif
