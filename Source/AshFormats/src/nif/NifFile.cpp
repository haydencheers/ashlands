// NIF 4.0.0.2 block parsers. Every layout here is recorded in spec/nif.md and validated by the
// framing test (each block must end exactly where the next block's type string begins, and the
// footer must end exactly at EOF) across every .nif/.kf in the three master archives.
#include "ash/nif/NifFile.h"

#include <cstring>
#include <string_view>

namespace ash::nif {

const char* blockTypeName(BlockType t) {
    static const char* names[] = {
#define ASH_NIF_BLOCK(name) #name,
#include "ash/nif/NifBlockTypes.inc"
#undef ASH_NIF_BLOCK
    };
    return size_t(t) < size_t(BlockType::Count) ? names[size_t(t)] : "?";
}

namespace {

class Reader {
public:
    Reader(const uint8_t* d, size_t n) : d_(d), n_(n) {}
    bool ok() const { return ok_; }
    size_t pos() const { return p_; }
    size_t size() const { return n_; }
    void fail(std::string msg) {
        if (ok_) {
            ok_ = false;
            failMsg_ = std::move(msg);
            failPos_ = p_;
        }
    }
    const std::string& failMessage() const { return failMsg_; }
    size_t failPos() const { return failPos_; }

    template <typename T>
    T get() {
        T v{};
        if (!ok_ || p_ + sizeof(T) > n_) {
            fail("read past end of file");
            return v;
        }
        std::memcpy(&v, d_ + p_, sizeof(T));
        p_ += sizeof(T);
        return v;
    }
    uint8_t u8() { return get<uint8_t>(); }
    uint16_t u16() { return get<uint16_t>(); }
    int16_t i16() { return get<int16_t>(); }
    uint32_t u32() { return get<uint32_t>(); }
    int32_t i32() { return get<int32_t>(); }
    float f32() { return get<float>(); }
    // Booleans are 4 bytes and true when any byte is non-zero (spec §2: values are often garbage,
    // e.g. 00 a4 bb 00 means true).
    bool boolean() { return u32() != 0; }
    Vec2 vec2() { return {f32(), f32()}; }
    Vec3 vec3() { return {f32(), f32(), f32()}; }
    Vec4 vec4() { return {f32(), f32(), f32(), f32()}; }
    Mat3 mat3() {
        Mat3 m;
        for (float& f : m) f = f32();
        return m;
    }
    std::string string() {
        uint32_t len = u32();
        if (!ok_) return {};
        if (len > n_ - p_) {
            fail("string length " + std::to_string(len) + " exceeds file");
            return {};
        }
        std::string s(reinterpret_cast<const char*>(d_ + p_), len);
        p_ += len;
        return s;
    }
    // Guards element counts before allocating.
    bool count(uint64_t n, size_t elemSize) {
        if (!ok_) return false;
        if (n * elemSize > n_ - p_) {
            fail("element count " + std::to_string(n) + " exceeds file");
            return false;
        }
        return true;
    }
    std::vector<int32_t> refList() {
        uint32_t n = u32();
        std::vector<int32_t> v;
        if (!count(n, 4)) return v;
        v.resize(n);
        for (auto& r : v) r = i32();
        return v;
    }
    // True if a plausible block type string starts at the current position (used for validation).
    bool atTypeString() const {
        if (p_ + 4 > n_) return false;
        uint32_t len;
        std::memcpy(&len, d_ + p_, 4);
        if (len < 2 || len > 64 || p_ + 4 + len > n_) return false;
        for (uint32_t i = 0; i < len; ++i) {
            char c = char(d_[p_ + 4 + i]);
            bool alnum = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
            if (!alnum) return false;
        }
        return true;
    }

private:
    const uint8_t* d_;
    size_t n_;
    size_t p_ = 0;
    bool ok_ = true;
    std::string failMsg_;
    size_t failPos_ = 0;
};

// ---- Shared layouts ---------------------------------------------------------------------------

void readNET(Reader& r, NiObjectNET& o) {
    o.name = r.string();
    o.extraData = r.i32();
    o.controller = r.i32();
}

void readBoundingVolume(Reader& r, BoundingVolume& bv, int depth) {
    bv.kind = r.u32();
    switch (bv.kind) {
        case 0:  // sphere
            bv.center = r.vec3();
            bv.radius = r.f32();
            break;
        case 1:  // box
            bv.center = r.vec3();
            bv.axes = r.mat3();
            bv.extents = r.vec3();
            break;
        case 2:  // capsule
            bv.center = r.vec3();
            bv.extents = r.vec3();  // origin
            bv.radius = r.f32();
            bv.axes[0] = r.f32();
            break;
        case 4: {  // union
            uint32_t n = r.u32();
            if (depth > 8 || !r.count(n, 4)) {
                r.fail("bad bounding volume union");
                return;
            }
            bv.children.resize(n);
            for (auto& c : bv.children) readBoundingVolume(r, c, depth + 1);
            break;
        }
        case 5:  // half-space
            bv.extents = r.vec3();  // normal
            bv.radius = r.f32();    // d
            break;
        default:
            r.fail("unknown bounding volume type " + std::to_string(bv.kind));
    }
}

void readAV(Reader& r, NiAVObject& o) {
    readNET(r, o);
    o.flags = r.u16();
    o.translation = r.vec3();
    o.rotation = r.mat3();
    o.scale = r.f32();
    o.velocity = r.vec3();
    o.properties = r.refList();
    o.hasBoundingVolume = r.boolean();
    if (o.hasBoundingVolume) readBoundingVolume(r, o.boundingVolume, 0);
}

void readNode(Reader& r, NiNode& o) {
    readAV(r, o);
    o.children = r.refList();
    o.effects = r.refList();
}

void readGeometryData(Reader& r, NiGeometryData& o) {
    o.numVertices = r.u16();
    const size_t n = o.numVertices;
    if (r.boolean()) {
        if (!r.count(n, 12)) return;
        o.vertices.resize(n);
        for (auto& v : o.vertices) v = r.vec3();
    }
    if (r.boolean()) {
        if (!r.count(n, 12)) return;
        o.normals.resize(n);
        for (auto& v : o.normals) v = r.vec3();
    }
    o.center = r.vec3();
    o.radius = r.f32();
    if (r.boolean()) {
        if (!r.count(n, 16)) return;
        o.colors.resize(n);
        for (auto& c : o.colors) c = r.vec4();
    }
    uint16_t numUV = r.u16();
    bool hasUV = r.boolean();
    if (hasUV) {
        if (!r.count(uint64_t(numUV) * n, 8)) return;
        o.uvSets.resize(numUV);
        for (auto& set : o.uvSets) {
            set.resize(n);
            for (auto& uv : set) uv = r.vec2();
        }
    }
}

template <typename T>
T readValue(Reader& r);
template <>
float readValue<float>(Reader& r) { return r.f32(); }
template <>
Vec3 readValue<Vec3>(Reader& r) { return r.vec3(); }
template <>
Vec4 readValue<Vec4>(Reader& r) { return r.vec4(); }

template <typename T>
void readKeys(Reader& r, KeyGroup<T>& g, uint32_t numKeys) {
    if (!r.count(numKeys, 4 + sizeof(T))) return;
    g.keys.resize(numKeys);
    for (auto& k : g.keys) {
        k.time = r.f32();
        k.value = readValue<T>(r);
        if (g.interpolation == 2) {
            k.forward = readValue<T>(r);
            k.backward = readValue<T>(r);
        } else if (g.interpolation == 3) {
            k.tbc = r.vec3();
        } else if (g.interpolation != 1) {
            r.fail("unknown key interpolation " + std::to_string(g.interpolation));
            return;
        }
    }
}

// KeyGroup: u32 count; if count > 0: u32 interpolation; keys (spec §6).
template <typename T>
void readKeyGroup(Reader& r, KeyGroup<T>& g) {
    uint32_t n = r.u32();
    if (n == 0) return;
    g.interpolation = r.u32();
    readKeys(r, g, n);
}

void readController(Reader& r, NiTimeController& c) {
    c.next = r.i32();
    c.flags = r.u16();
    c.frequency = r.f32();
    c.phase = r.f32();
    c.startTime = r.f32();
    c.stopTime = r.f32();
    c.target = r.i32();
}

void readTexDesc(Reader& r, TexDesc& t) {
    t.present = r.boolean();
    if (!t.present) return;
    t.source = r.i32();
    t.clamp = r.u32();
    t.filter = r.u32();
    t.uvSet = r.u32();
    t.ps2L = r.i16();
    t.ps2K = r.i16();
    t.unknown = r.u16();
}

void readModifier(Reader& r, NiParticleModifier& m) {
    m.next = r.i32();
    m.controller = r.i32();
}

// ---- Block dispatch ---------------------------------------------------------------------------

bool typeFromName(std::string_view s, BlockType& out) {
    for (size_t i = 0; i < size_t(BlockType::Count); ++i)
        if (s == blockTypeName(BlockType(i))) {
            out = BlockType(i);
            return true;
        }
    return false;
}

std::unique_ptr<NiObject> readBlock(Reader& r, BlockType t) {
    using B = BlockType;
    switch (t) {
        case B::NiNode:
        case B::RootCollisionNode:
        case B::NiBSAnimationNode:
        case B::NiBSParticleNode:
        case B::NiBillboardNode:
        case B::AvoidNode:
        case B::NiCollisionSwitch: {
            auto o = std::make_unique<NiNode>();
            readNode(r, *o);
            return o;
        }
        case B::NiSwitchNode:
        case B::NiLODNode: {
            auto o = std::make_unique<NiSwitchNode>();
            readNode(r, *o);
            o->index = r.u32();
            if (t == B::NiLODNode) {
                r.vec3();  // the middle the distance is measured from
                const uint32_t n = r.u32();
                if (!r.count(n, 8)) return o;
                for (uint32_t i = 0; i < n; ++i) { r.f32(); r.f32(); }  // near and far; the nearest is the finest, and ours at any distance
                o->index = 0;
            }
            o->branches = o->children;
            o->children.clear();
            if (o->index < o->branches.size()) o->children.push_back(o->branches[o->index]);
            return o;
        }
        case B::NiSortAdjustNode: {
            auto o = std::make_unique<NiNode>();
            readNode(r, *o);
            r.u32();  // how to sort
            r.i32();  // by what
            return o;
        }
        case B::NiAlphaAccumulator: return std::make_unique<NiObject>();  // nothing in it
        case B::NiPointLight: {
            auto o = std::make_unique<NiPointLight>();
            readAV(r, *o);
            o->affectedNodes = r.refList();
            o->dimmer = r.f32();
            o->ambient = r.vec3();
            o->diffuse = r.vec3();
            o->specular = r.vec3();
            o->attenuation = r.vec3();
            return o;
        }
        case B::NiStencilProperty: {
            auto o = std::make_unique<NiStencilProperty>();
            readNET(r, *o);
            o->flags = r.u16();
            o->enabled = r.u8();
            for (uint32_t& v : o->test) v = r.u32();  // function, reference, mask, and what to do on failing, on failing by depth, on passing
            o->draw = r.u32();
            return o;
        }
        case B::NiFlipController: {
            auto o = std::make_unique<NiFlipController>();
            readController(r, *o);
            o->slot = r.u32();
            o->start = r.f32();
            o->each = r.f32();
            o->sources = r.refList();
            return o;
        }
        case B::NiCamera: {
            auto o = std::make_unique<NiCamera>();
            readAV(r, *o);
            for (float& f : o->frustum) f = r.f32();
            for (float& f : o->viewport) f = r.f32();
            o->lodAdjust = r.f32();
            o->scene = r.i32();
            o->unknown.push_back(r.u32());
            return o;
        }
        case B::NiTextureEffect: {
            auto o = std::make_unique<NiTextureEffect>();
            readAV(r, *o);
            o->affectedNodes = r.refList();  // NiDynamicEffect (spec §4)
            o->modelProjection = r.mat3();
            o->modelTranslation = r.vec3();
            o->filter = r.u32();
            o->clamp = r.u32();
            o->effectType = r.u32();
            o->coordGen = r.u32();
            o->sourceTexture = r.i32();
            o->clippingPlane = r.u8();
            o->plane = r.vec4();
            o->ps2L = r.i16();
            o->ps2K = r.i16();
            o->unknown = r.u16();
            return o;
        }
        case B::NiTriShape:
        case B::NiRotatingParticles:
        case B::NiAutoNormalParticles: {
            auto o = std::make_unique<NiGeometry>();
            readAV(r, *o);
            o->data = r.i32();
            o->skin = r.i32();
            return o;
        }
        case B::NiTriShapeData: {
            auto o = std::make_unique<NiTriShapeData>();
            readGeometryData(r, *o);
            o->numTriangles = r.u16();
            uint32_t numPoints = r.u32();
            if (numPoints != uint32_t(o->numTriangles) * 3 && numPoints != 0) r.fail("triangle point count mismatch");
            if (numPoints && r.count(o->numTriangles, 6)) {
                o->triangles.resize(o->numTriangles);
                for (auto& tri : o->triangles) tri = {r.u16(), r.u16(), r.u16()};
            }
            uint16_t groups = r.u16();
            if (r.count(groups, 2)) {
                o->matchGroups.resize(groups);
                for (auto& g : o->matchGroups) {
                    uint16_t n = r.u16();
                    if (!r.count(n, 2)) break;
                    g.resize(n);
                    for (auto& v : g) v = r.u16();
                }
            }
            return o;
        }
        case B::NiRotatingParticlesData:
        case B::NiAutoNormalParticlesData: {
            auto o = std::make_unique<NiParticlesData>();
            readGeometryData(r, *o);
            o->numParticles = r.u16();
            o->particleRadius = r.f32();
            o->numActive = r.u16();
            if (r.boolean() && r.count(o->numVertices, 4)) {
                o->sizes.resize(o->numVertices);
                for (float& s : o->sizes) s = r.f32();
            }
            if (t == B::NiRotatingParticlesData && r.boolean() && r.count(o->numVertices, 16)) {
                o->rotations.resize(o->numVertices);
                for (auto& q : o->rotations) q = r.vec4();
            }
            return o;
        }
        case B::NiSkinInstance: {
            auto o = std::make_unique<NiSkinInstance>();
            o->data = r.i32();
            o->skeletonRoot = r.i32();
            o->bones = r.refList();
            return o;
        }
        case B::NiSkinData: {
            auto o = std::make_unique<NiSkinData>();
            o->rotation = r.mat3();
            o->translation = r.vec3();
            o->scale = r.f32();
            uint32_t numBones = r.u32();
            o->partition = r.i32();
            if (!r.count(numBones, 4)) return o;
            o->bones.resize(numBones);
            for (auto& b : o->bones) {
                b.rotation = r.mat3();
                b.translation = r.vec3();
                b.scale = r.f32();
                b.boundsCenter = r.vec3();
                b.boundsRadius = r.f32();
                uint16_t n = r.u16();
                if (!r.count(n, 6)) break;
                b.weights.resize(n);
                for (auto& w : b.weights) {
                    w.vertex = r.u16();
                    w.weight = r.f32();
                }
            }
            return o;
        }
        case B::NiTexturingProperty: {
            auto o = std::make_unique<NiTexturingProperty>();
            readNET(r, *o);
            o->flags = r.u16();
            o->applyMode = r.u32();
            o->textureCount = r.u32();
            if (o->textureCount > 64) {
                r.fail("implausible texture count");
                return o;
            }
            o->textures.resize(o->textureCount);
            for (uint32_t i = 0; i < o->textureCount && r.ok(); ++i) {
                readTexDesc(r, o->textures[i]);
                if (i == 5 && o->textures[i].present) {  // bump map extras
                    o->bumpLumaScale = r.f32();
                    o->bumpLumaOffset = r.f32();
                    o->bumpMatrix = r.vec4();
                }
            }
            return o;
        }
        case B::NiSourceTexture: {
            auto o = std::make_unique<NiSourceTexture>();
            readNET(r, *o);
            o->external = r.u8() != 0;
            if (o->external) {
                o->fileName = r.string();
            } else {
                o->unknownByte = r.u8();
                o->pixelData = r.i32();
            }
            o->pixelLayout = r.u32();
            o->useMipmaps = r.u32();
            o->alphaFormat = r.u32();
            o->isStatic = r.u8();
            return o;
        }
        case B::NiPixelData: {
            auto o = std::make_unique<NiPixelData>();
            o->pixelFormat = r.u32();
            for (auto& m : o->colorMasks) m = r.u32();
            o->bitsPerPixel = r.u32();
            for (auto& b : o->unknown8) b = r.u8();
            o->palette = r.i32();
            uint32_t mips = r.u32();
            o->bytesPerPixel = r.u32();
            if (!r.count(mips, 12)) return o;
            o->mipmaps.resize(mips);
            for (auto& m : o->mipmaps) {
                m.width = r.u32();
                m.height = r.u32();
                m.offset = r.u32();
            }
            uint32_t bytes = r.u32();
            if (r.count(bytes, 1)) {
                o->pixels.resize(bytes);
                for (auto& b : o->pixels) b = r.u8();
            }
            return o;
        }
        case B::NiMaterialProperty: {
            auto o = std::make_unique<NiMaterialProperty>();
            readNET(r, *o);
            o->flags = r.u16();
            o->ambient = r.vec3();
            o->diffuse = r.vec3();
            o->specular = r.vec3();
            o->emissive = r.vec3();
            o->glossiness = r.f32();
            o->alpha = r.f32();
            return o;
        }
        case B::NiAlphaProperty: {
            auto o = std::make_unique<NiAlphaProperty>();
            readNET(r, *o);
            o->flags = r.u16();
            o->threshold = r.u8();
            return o;
        }
        case B::NiVertexColorProperty: {
            auto o = std::make_unique<NiVertexColorProperty>();
            readNET(r, *o);
            o->flags = r.u16();
            o->vertexMode = r.u32();
            o->lightingMode = r.u32();
            return o;
        }
        case B::NiZBufferProperty:
        case B::NiWireframeProperty:
        case B::NiShadeProperty:
        case B::NiDitherProperty:
        case B::NiSpecularProperty: {
            auto o = std::make_unique<NiProperty>();
            readNET(r, *o);
            o->flags = r.u16();
            return o;
        }
        case B::NiStringExtraData: {
            auto o = std::make_unique<NiStringExtraData>();
            o->next = r.i32();
            o->bytesRemaining = r.u32();
            o->value = r.string();
            return o;
        }
        case B::NiTextKeyExtraData: {
            auto o = std::make_unique<NiTextKeyExtraData>();
            o->next = r.i32();
            o->bytesRemaining = r.u32();
            uint32_t n = r.u32();
            if (!r.count(n, 8)) return o;
            o->keys.resize(n);
            for (auto& k : o->keys) {
                k.time = r.f32();
                k.text = r.string();
            }
            return o;
        }
        case B::NiVertWeightsExtraData: {
            auto o = std::make_unique<NiVertWeightsExtraData>();
            o->next = r.i32();
            o->bytesRemaining = r.u32();
            uint16_t n = r.u16();
            if (!r.count(n, 4)) return o;
            o->weights.resize(n);
            for (float& f : o->weights) f = r.f32();
            return o;
        }
        case B::NiKeyframeController:
        case B::NiVisController:
        case B::NiAlphaController:
        case B::NiMaterialColorController: {
            auto o = std::make_unique<NiSingleDataController>();
            readController(r, *o);
            o->data = r.i32();
            return o;
        }
        case B::NiUVController: {
            auto o = std::make_unique<NiSingleDataController>();
            readController(r, *o);
            o->unknownShort = r.u16();
            o->data = r.i32();
            return o;
        }
        case B::NiGeomMorpherController: {
            auto o = std::make_unique<NiSingleDataController>();
            readController(r, *o);
            o->data = r.i32();
            o->unknownByte = r.u8();
            return o;
        }
        case B::NiPathController: {
            auto o = std::make_unique<NiPathController>();
            readController(r, *o);
            o->bankDir = r.i32();
            o->maxBankAngle = r.f32();
            o->smoothing = r.f32();
            o->followAxis = r.i16();
            o->pathData = r.i32();
            o->percentData = r.i32();
            return o;
        }
        case B::NiParticleSystemController:
        case B::NiBSPArrayController: {
            auto o = std::make_unique<NiParticleSystemController>();
            readController(r, *o);
            o->speed = r.f32();
            o->speedRandom = r.f32();
            o->verticalDir = r.f32();
            o->verticalAngle = r.f32();
            o->horizontalDir = r.f32();
            o->horizontalAngle = r.f32();
            o->normal = r.vec3();
            o->color = r.vec4();
            o->size = r.f32();
            o->emitStart = r.f32();
            o->emitStop = r.f32();
            o->unknownByte = r.u8();
            o->emitRate = r.f32();
            o->lifetime = r.f32();
            o->lifetimeRandom = r.f32();
            o->emitFlags = r.u16();
            o->startRandom = r.vec3();
            o->emitter = r.i32();
            o->unknownShort2 = r.u16();
            o->unknownFloat = r.f32();
            o->unknownInt1 = r.u32();
            o->unknownInt2 = r.u32();
            o->unknownShort3 = r.u16();
            uint16_t numParticles = r.u16();
            o->numValid = r.u16();
            if (!r.count(numParticles, 40)) return o;
            o->particles.resize(numParticles);
            for (auto& p : o->particles) {
                p.velocity = r.vec3();
                p.rotationAxis = r.vec3();
                p.age = r.f32();
                p.lifeSpan = r.f32();
                p.lastUpdate = r.f32();
                p.spawnGeneration = r.u16();
                p.code = r.u16();
            }
            o->unknownRef = r.i32();
            o->modifier = r.i32();
            o->unknownRef2 = r.i32();
            o->trailer = r.u8();
            return o;
        }
        case B::NiKeyframeData: {
            auto o = std::make_unique<NiKeyframeData>();
            uint32_t numRot = r.u32();
            if (numRot > 0) {
                o->rotationType = r.u32();
                if (o->rotationType == 4) {
                    r.f32();  // the order of the axes, always 0
                    for (auto& g : o->xyzRotations) readKeyGroup(r, g);
                } else if (r.count(numRot, 20)) {
                    o->rotations.resize(numRot);
                    for (auto& k : o->rotations) {
                        k.time = r.f32();
                        k.value = r.vec4();
                        if (o->rotationType == 3) k.tbc = r.vec3();
                        else if (o->rotationType != 1 && o->rotationType != 2) {
                            r.fail("unknown rotation key type " + std::to_string(o->rotationType));
                            break;
                        }
                    }
                }
            }
            readKeyGroup(r, o->translations);
            readKeyGroup(r, o->scales);
            return o;
        }
        case B::NiFloatData: {
            auto o = std::make_unique<NiFloatData>();
            readKeyGroup(r, o->keys);
            return o;
        }
        case B::NiPosData: {
            auto o = std::make_unique<NiPosData>();
            readKeyGroup(r, o->keys);
            return o;
        }
        case B::NiColorData: {
            auto o = std::make_unique<NiColorData>();
            readKeyGroup(r, o->keys);
            return o;
        }
        case B::NiVisData: {
            auto o = std::make_unique<NiVisData>();
            uint32_t n = r.u32();
            if (!r.count(n, 5)) return o;
            o->keys.resize(n);
            for (auto& k : o->keys) {
                k.time = r.f32();
                k.visible = r.u8();
            }
            return o;
        }
        case B::NiUVData: {
            auto o = std::make_unique<NiUVData>();
            for (auto& g : o->groups) readKeyGroup(r, g);
            return o;
        }
        case B::NiMorphData: {
            auto o = std::make_unique<NiMorphData>();
            uint32_t numMorphs = r.u32();
            o->numVertices = r.u32();
            o->relativeTargets = r.u8();
            if (!r.count(numMorphs, 8)) return o;
            o->morphs.resize(numMorphs);
            for (auto& m : o->morphs) {
                uint32_t numKeys = r.u32();
                m.keys.interpolation = r.u32();
                readKeys(r, m.keys, numKeys);
                if (!r.count(o->numVertices, 12)) break;
                m.vertices.resize(o->numVertices);
                for (auto& v : m.vertices) v = r.vec3();
            }
            return o;
        }
        case B::NiSequenceStreamHelper: {
            auto o = std::make_unique<NiObjectNET>();
            readNET(r, *o);
            return o;
        }
        case B::NiParticleGrowFade: {
            auto o = std::make_unique<NiParticleGrowFade>();
            readModifier(r, *o);
            o->grow = r.f32();
            o->fade = r.f32();
            return o;
        }
        case B::NiGravity: {
            auto o = std::make_unique<NiGravity>();
            readModifier(r, *o);
            o->decay = r.f32();
            o->force = r.f32();
            o->fieldType = r.u32();
            o->position = r.vec3();
            o->direction = r.vec3();
            return o;
        }
        case B::NiParticleColorModifier: {
            auto o = std::make_unique<NiParticleColorModifier>();
            readModifier(r, *o);
            o->colorData = r.i32();
            return o;
        }
        case B::NiParticleRotation: {
            auto o = std::make_unique<NiParticleRotation>();
            readModifier(r, *o);
            o->randomAxis = r.u8();
            o->axis = r.vec3();
            o->speed = r.f32();
            return o;
        }
        case B::NiPlanarCollider: {
            auto o = std::make_unique<NiPlanarCollider>();
            readModifier(r, *o);
            // bounce, width, height, position, x axis, y axis, normal, distance = 16 floats (spec §7)
            for (int i = 0; i < 16; ++i) o->values.push_back(r.f32());
            return o;
        }
        default:
            r.fail("no parser for block type");
            return nullptr;
    }
}

}  // namespace

bool NifFile::parse(const uint8_t* data, size_t size, NifError& err) {
    blocks_.clear();
    roots_.clear();
    const uint8_t* nl = static_cast<const uint8_t*>(std::memchr(data, '\n', size < 128 ? size : 128));
    if (!nl) {
        err = {"missing header line", 0, -1};
        return false;
    }
    headerLine_.assign(reinterpret_cast<const char*>(data), size_t(nl - data));
    Reader r(data, size);
    for (size_t i = 0; i <= size_t(nl - data); ++i) r.u8();
    version_ = r.u32();
    if (version_ != 0x04000002) {
        err = {"unsupported NIF version", 0, -1};
        return false;
    }
    uint32_t numBlocks = r.u32();
    if (!r.count(numBlocks, 8)) {
        err = {"implausible block count", r.pos(), -1};
        return false;
    }
    blocks_.reserve(numBlocks);
    for (uint32_t i = 0; i < numBlocks; ++i) {
        size_t start = r.pos();
        std::string typeName = r.string();
        BlockType type;
        if (!r.ok() || !typeFromName(typeName, type)) {
            err = {"unknown block type '" + typeName + "'", start, int32_t(i)};
            return false;
        }
        auto block = readBlock(r, type);
        if (!r.ok() || !block) {
            err = {std::string(blockTypeName(type)) + ": " + r.failMessage(), r.failPos(), int32_t(i)};
            return false;
        }
        // Framing check (spec §1): the next block's type string must start exactly here.
        if (i + 1 < numBlocks && !r.atTypeString()) {
            err = {std::string(blockTypeName(type)) + ": layout mismatch, no type string follows", r.pos(), int32_t(i)};
            return false;
        }
        block->type = type;
        block->index = i;
        block->fileOffset = start;
        blocks_.push_back(std::move(block));
    }
    roots_ = r.refList();
    if (!r.ok() || r.pos() != size) {
        err = {"footer does not end at EOF", r.pos(), -1};
        return false;
    }
    // Reference range check.
    for (int32_t root : roots_)
        if (root < 0 || uint32_t(root) >= numBlocks) {
            err = {"root reference out of range", r.pos(), -1};
            return false;
        }
    return true;
}

bool NifFile::turn(const std::string& switchName, uint32_t branch) {
    const auto same = [&](const std::string& a) {
        if (a.size() != switchName.size()) return false;
        for (size_t i = 0; i < a.size(); ++i)
            if ((a[i] | 32) != (switchName[i] | 32)) return false;
        return true;
    };
    bool any = false;
    for (const auto& b : blocks_) {
        if (b->type != BlockType::NiSwitchNode) continue;
        auto& s = static_cast<NiSwitchNode&>(*b);
        if (s.branches.empty() || !same(s.name)) continue;
        any = true;
        s.index = branch < s.branches.size() ? branch : 0;
        s.children.assign(1, s.branches[s.index]);
    }
    return any;
}

}  // namespace ash::nif
