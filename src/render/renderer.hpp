#pragma once

#include "gl_api.hpp"
#include "../core/math.hpp"
#include "../core/platform.hpp"
#include <string>
#include <unordered_map>
#include <vector>

namespace vx {

struct Material {
    Vec4 baseColor{0.8f, 0.8f, 0.8f, 1.0f};
    float metallic = 0.0f;
    float roughness = 0.5f;
    float clearcoat = 0.0f;
    Vec3 emissive{0.0f, 0.0f, 0.0f};
    uint32_t flags = 0; // bit0=doubleSided, bit1=alphaCutout
    GLuint textureId = 0;
    GLuint normalRoughTexId = 0;
};

struct Submesh {
    GLuint vao = 0;
    GLuint vbo = 0;
    GLuint ibo = 0;
    GLsizei indexCount = 0;
    Material material;
};

struct Mesh {
    std::vector<Submesh> submeshes;
    AABB bounds;
};

struct DrawCall {
    const Mesh* mesh = nullptr;
    Mat4 model = Mat4::identity();
    Vec4 tint{1.0f, 1.0f, 1.0f, 1.0f};
    float emissiveScale = 1.0f;
    bool useTintOverride = false; // overrides non-emissive primary paint submesh 0
    bool castShadow = true;
};

struct Particle {
    Vec3 pos;
    Vec3 vel;
    Vec4 color; // rgb + alpha (HDR allowed)
    float size = 1.0f;
    float grow = 0.0f;
    float life = 0.0f;
    float maxLife = 1.0f;
    bool additive = true;
};

struct DynamicLight {
    Vec3 pos;
    Vec3 color; // HDR intensity
    float radius = 10.0f;
};

struct SceneEnvironment {
    float timeSec = 0.0f;
    float sunsetMix = 0.35f; // 0 = bright coastal afternoon, 1 = golden coastal sunset
    float nitroAmount = 0.0f; // 0..1
    float speedNorm = 0.0f;   // 0..1
    float crashFade = 0.0f;   // 0..1
    Vec3 sunDir{0.48f, 0.56f, -0.68f};
    Vec3 sunColor{1.0f, 0.90f, 0.74f};
    Vec3 skyTop{0.18f, 0.44f, 0.85f};
    Vec3 skyHorizon{0.85f, 0.68f, 0.58f};
    Vec3 playerPos{0.0f, 0.0f, 0.0f};
    std::vector<DynamicLight> pointLights;
};

struct FontGlyph {
    float u0, v0, u1, v1;
    float advance;
    float w, h;
    float yOffset;
};

class Renderer {
public:
    Renderer() = default;
    ~Renderer();

    bool init(IPlatform* platform, int width, int height);
    void shutdown();
    void resize(int width, int height);
    void setQuality(int qualityLevel); // 0..3

    const Mesh* getMesh(const std::string& name);
    GLuint getTexture(const std::string& name);

    void beginFrame(const Mat4& view, const Mat4& proj, const Vec3& camPos, const SceneEnvironment& env);
    void submitMesh(const DrawCall& dc);
    void submitRoadChunk(float zCenter, float length, bool withGuardrail);
    void submitOcean(float playerZ);
    void submitParticles(const std::vector<Particle>& particles, const Vec3& camRight, const Vec3& camUp);
    void endWorldAndPostProcess();

    // 2D HUD / UI overlay drawing (screen pixels: 0..width top-left origin)
    void beginHud();
    void drawRect(float x, float y, float w, float h, const Vec4& color, float radius = 0.0f);
    void drawRingArc(float cx, float cy, float radius, float thickness, float startDeg, float endDeg, const Vec4& color);
    void drawIcon(int iconIdx, float x, float y, float w, float h, const Vec4& tint = {1, 1, 1, 1});
    void drawText(const std::string& text, float x, float y, float fontSizePx, const Vec4& color, int align = 0, bool shadow = true); // align: 0=left, 1=center, 2=right
    float measureTextWidth(const std::string& text, float fontSizePx) const;
    void endHud();

    int width() const { return viewW_; }
    int height() const { return viewH_; }

private:
    bool compilePrograms();
    void createProceduralWorldGeoms();
    void rebuildFramebuffers();
    void destroyFramebuffers();
    GLuint loadTextureAsset(const std::string& name);
    bool loadMeshAsset(const std::string& name, Mesh& outMesh);
    bool loadFontMetrics();
    void flushHudBatch();

    IPlatform* platform_ = nullptr;
    int viewW_ = 1280;
    int viewH_ = 720;
    int fboW_ = 1280;
    int fboH_ = 720;
    int quality_ = 2; // High

    // Shaders
    GLuint progShadow_ = 0;
    GLuint progPbr_ = 0;
    GLuint progSky_ = 0;
    GLuint progOcean_ = 0;
    GLuint progParticle_ = 0;
    GLuint progBloomExtract_ = 0;
    GLuint progBloomBlur_ = 0;
    GLuint progComposite_ = 0;
    GLuint progHud_ = 0;

    // Framebuffers
    GLuint fboShadow_ = 0;
    GLuint texShadow_ = 0;
    int shadowRes_ = 1536;

    GLuint fboHdr_ = 0;
    GLuint texHdrColor_ = 0;
    GLuint texHdrDepth_ = 0;

    GLuint fboBloom_[2]{};
    GLuint texBloom_[2]{};

    // Fullscreen & Shared VAOs
    GLuint quadVao_ = 0, quadVbo_ = 0;
    GLuint particleVao_ = 0, particleVbo_ = 0;
    GLuint hudVao_ = 0, hudVbo_ = 0;

    Mesh roadMesh_;
    Mesh curbLeftMesh_;
    Mesh curbRightMesh_;
    Mesh beachMesh_;
    Mesh oceanMesh_;

    GLuint texWhite_ = 0;
    GLuint texFlatNormal_ = 0;
    std::unordered_map<std::string, GLuint> textures_;
    std::unordered_map<std::string, Mesh> meshes_;
    std::vector<FontGlyph> glyphs_;

    // Per-frame state
    Mat4 view_{}, proj_{}, viewProj_{}, invViewProj_{}, lightSpace_{};
    Vec3 camPos_{};
    SceneEnvironment env_{};
    std::vector<DrawCall> drawCalls_;
    std::vector<float> roadChunkZs_;
    float oceanZ_ = 0.0f;
    bool hasOcean_ = false;

    // Batched HUD quads: x, y, u, v, r, g, b, a, mode (0=solid, 1=font, 2=icon, 3=rounded)
    struct HudVert {
        float x, y, u, v;
        float r, g, b, a;
        float mode;
        float param0, param1, param2; // rect local coords / radius
    };
    std::vector<HudVert> hudVerts_;
    GLuint activeHudTex_ = 0;
    GLsizei particleCountVerts_ = 0;
};

} // namespace vx
