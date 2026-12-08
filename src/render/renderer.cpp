#include "renderer.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace vx {

namespace {

GLuint compileShader(GLenum type, const char* body, IPlatform* plat) {
    const char* hdr = (type == GL_VERTEX_SHADER) ? gl::vsHeader() : gl::fsHeader();
    const char* srcs[2] = {hdr, body};
    GLuint s = glCreateShader(type);
    glShaderSource(s, 2, srcs, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048]{};
        glGetShaderInfoLog(s, sizeof(log), nullptr, log);
        if (plat) plat->logError(log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

GLuint linkProgram(const char* vsBody, const char* fsBody, IPlatform* plat) {
    GLuint vs = compileShader(GL_VERTEX_SHADER, vsBody, plat);
    GLuint fs = compileShader(GL_FRAGMENT_SHADER, fsBody, plat);
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return 0;
    }
    GLuint p = glCreateProgram();
    glAttachShader(p, vs);
    glAttachShader(p, fs);
    glLinkProgram(p);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048]{};
        glGetProgramInfoLog(p, sizeof(log), nullptr, log);
        if (plat) plat->logError(log);
        glDeleteProgram(p);
        p = 0;
    }
    glDeleteShader(vs);
    glDeleteShader(fs);
    return p;
}

// ---------------------------------------------------------------------------
// Unified GLSL Shaders (OpenGL ES 3.2 & Desktop OpenGL 3.3 Core)
// ---------------------------------------------------------------------------

const char* kShadowVS = R"GLSL(
layout(location = 0) in vec3 aPos;
uniform mat4 uLightMVP;
void main() {
    gl_Position = uLightMVP * vec4(aPos, 1.0);
}
)GLSL";

const char* kShadowFS = R"GLSL(
out vec4 FragColor;
void main() {
    FragColor = vec4(1.0);
}
)GLSL";

const char* kQuadVS = R"GLSL(
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec2 aUv;
out vec2 vUv;
void main() {
    vUv = aUv;
    gl_Position = vec4(aPos, 0.0, 1.0);
}
)GLSL";

const char* kSkyFS = R"GLSL(
in vec2 vUv;
out vec4 FragColor;
uniform mat4 uInvViewProj;
uniform vec3 uCamPos;
uniform vec3 uSunDir;
uniform vec3 uSunColor;
uniform vec3 uSkyTop;
uniform vec3 uSkyHorizon;
uniform float uSunsetMix;
uniform float uTime;

float hash2(vec2 p) {
    return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453);
}
float noise2(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = hash2(i);
    float b = hash2(i + vec2(1.0, 0.0));
    float c = hash2(i + vec2(0.0, 1.0));
    float d = hash2(i + vec2(1.0, 1.0));
    return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}
float fbm(vec2 p) {
    float v = 0.0;
    float a = 0.5;
    for (int i = 0; i < 4; ++i) {
        v += a * noise2(p);
        p *= 2.04;
        a *= 0.5;
    }
    return v;
}

void main() {
    vec4 ndc = vec4(vUv * 2.0 - 1.0, 1.0, 1.0);
    vec4 world = uInvViewProj * ndc;
    vec3 dir = normalize(world.xyz / world.w - uCamPos);
    float elev = clamp(dir.y, -0.1, 1.0);

    vec3 zenith = uSkyTop;
    vec3 midSky = mix(vec3(0.18, 0.52, 0.92), vec3(0.68, 0.28, 0.48), uSunsetMix);
    vec3 hor = uSkyHorizon;

    vec3 col = mix(hor, midSky, smoothstep(0.0, 0.24, elev));
    col = mix(col, zenith, smoothstep(0.18, 0.78, elev));

    // Solar glow & disk
    float sunDot = max(dot(dir, normalize(uSunDir)), 0.0);
    col += uSunColor * pow(sunDot, 10.0) * mix(0.22, 0.48, uSunsetMix);
    col += uSunColor * pow(sunDot, 120.0) * 1.25;
    col += uSunColor * smoothstep(0.9985, 0.9994, sunDot) * 3.8;

    // Soft coastal clouds
    if (dir.y > 0.02) {
        vec2 cloudUv = dir.xz / (dir.y + 0.14) * 1.4 + vec2(uTime * 0.008, -uTime * 0.015);
        float c = fbm(cloudUv);
        float cloudMask = smoothstep(0.48, 0.78, c) * smoothstep(0.02, 0.18, dir.y);
        vec3 cloudLit = mix(vec3(1.0, 0.98, 0.96), vec3(1.05, 0.65, 0.42), uSunsetMix);
        cloudLit += uSunColor * pow(sunDot, 6.0) * 0.45;
        col = mix(col, cloudLit, cloudMask * 0.68);
    }

    FragColor = vec4(col, 1.0);
}
)GLSL";

const char* kPbrVS = R"GLSL(
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNorm;
layout(location = 2) in vec2 aUv;
layout(location = 3) in float aAo;

uniform mat4 uModel;
uniform mat4 uViewProj;
uniform mat4 uLightSpace;
uniform vec2 uUvScale;
uniform vec2 uUvOffset;

out vec3 vWorldPos;
out vec3 vWorldNorm;
out vec2 vUv;
out float vAo;
out vec4 vLightPos;

void main() {
    vec4 wp = uModel * vec4(aPos, 1.0);
    vWorldPos = wp.xyz;
    vWorldNorm = normalize(mat3(uModel) * aNorm);
    vUv = aUv * uUvScale + uUvOffset;
    vAo = aAo;
    vLightPos = uLightSpace * wp;
    gl_Position = uViewProj * wp;
}
)GLSL";

const char* kPbrFS = R"GLSL(
in vec3 vWorldPos;
in vec3 vWorldNorm;
in vec2 vUv;
in float vAo;
in vec4 vLightPos;

out vec4 FragColor;

uniform sampler2D uAlbedoTex;
uniform sampler2D uNormRoughTex;
uniform sampler2D uShadowTex;

uniform vec4 uBaseColor;
uniform vec3 uEmissive;
uniform float uMetallic;
uniform float uRoughness;
uniform float uClearcoat;
uniform int uUseAlbedoTex;
uniform int uUseNormTex;
uniform int uAlphaCutout;
uniform int uShadowsEnabled;

uniform vec3 uCamPos;
uniform vec3 uSunDir;
uniform vec3 uSunColor;
uniform vec3 uSkyTop;
uniform vec3 uSkyHorizon;
uniform float uSunsetMix;

uniform int uNumLights;
uniform vec4 uLightPosRad[6];
uniform vec3 uLightCol[6];

vec3 envReflect(vec3 R, float rough) {
    float t = clamp(R.y * 0.5 + 0.5, 0.0, 1.0);
    vec3 sky = mix(vec3(0.24, 0.26, 0.30), mix(uSkyHorizon, uSkyTop, smoothstep(0.45, 0.95, t)), smoothstep(0.42, 0.54, t));
    float sunHit = pow(max(dot(R, normalize(uSunDir)), 0.0), mix(180.0, 14.0, rough));
    return sky + uSunColor * sunHit * (1.2 - 0.8 * rough);
}

float calcShadow(vec4 lp, vec3 N, vec3 L) {
    if (uShadowsEnabled == 0) return 1.0;
    vec3 proj = lp.xyz / lp.w * 0.5 + 0.5;
    if (proj.z > 1.0 || proj.x < 0.0 || proj.x > 1.0 || proj.y < 0.0 || proj.y > 1.0) return 1.0;
    float bias = max(0.0018 * (1.0 - dot(N, L)), 0.0005);
    float shadow = 0.0;
    vec2 texel = vec2(1.0 / 1536.0);
    for (int x = -1; x <= 1; ++x) {
        for (int y = -1; y <= 1; ++y) {
            float d = texture(uShadowTex, proj.xy + vec2(x, y) * texel).r;
            shadow += (proj.z - bias > d) ? 0.30 : 1.0;
        }
    }
    return shadow / 9.0;
}

void main() {
    vec4 texSample = (uUseAlbedoTex != 0) ? texture(uAlbedoTex, vUv) : vec4(1.0);
    if (uAlphaCutout != 0 && texSample.a < 0.38) discard;

    vec3 albedo = uBaseColor.rgb * pow(texSample.rgb, vec3(2.2));
    vec3 N = normalize(vWorldNorm);
    float rough = clamp(uRoughness, 0.04, 0.98);

    if (uUseNormTex != 0) {
        vec4 nr = texture(uNormRoughTex, vUv);
        vec3 nMap = nr.xyz * 2.0 - 1.0;
        // Road horizontal tangent perturbation
        N = normalize(N + vec3(nMap.x * 0.45, 0.0, nMap.y * 0.45));
        rough = clamp(nr.a, 0.08, 0.95);
    }

    vec3 V = normalize(uCamPos - vWorldPos);
    vec3 L = normalize(uSunDir);
    vec3 H = normalize(L + V);

    float NdotL = max(dot(N, L), 0.0);
    float NdotV = max(dot(N, V), 0.001);
    float NdotH = max(dot(N, H), 0.0);
    float VdotH = max(dot(V, H), 0.0);

    vec3 F0 = mix(vec3(0.04), albedo, uMetallic);
    vec3 F = F0 + (1.0 - F0) * pow(1.0 - VdotH, 5.0);

    float a2 = rough * rough;
    float denom = NdotH * NdotH * (a2 - 1.0) + 1.0;
    float D = a2 / (3.14159 * denom * denom + 1e-4);
    float spec = clamp(D * 0.25, 0.0, 12.0);

    vec3 kD = (vec3(1.0) - F) * (1.0 - uMetallic);
    float shadow = calcShadow(vLightPos, N, L);

    vec3 direct = (kD * albedo / 3.14159 + F * spec) * uSunColor * NdotL * (2.6 * shadow);

    // Clearcoat layer for automotive lacquer & glass
    if (uClearcoat > 0.05) {
        float ccD = 0.0036 / pow(NdotH * NdotH * (0.0036 - 1.0) + 1.0, 2.0);
        float ccF = 0.04 + 0.96 * pow(1.0 - VdotH, 5.0);
        direct += vec3(ccD * ccF * 0.25 * uClearcoat) * uSunColor * NdotL * (1.5 * shadow);
    }

    // Dynamic point lights (nitro underglow, headlights, police sirens, explosions)
    for (int i = 0; i < 6; ++i) {
        if (i >= uNumLights) break;
        vec3 lp = uLightPosRad[i].xyz;
        float rad = uLightPosRad[i].w;
        vec3 lvec = lp - vWorldPos;
        float d = length(lvec);
        if (d < rad) {
            vec3 ld = lvec / max(d, 0.001);
            float atten = pow(1.0 - d / rad, 2.0);
            float nl = max(dot(N, ld), 0.0);
            vec3 lh = normalize(ld + V);
            float nh = max(dot(N, lh), 0.0);
            float pSpec = pow(nh, mix(64.0, 8.0, rough)) * (1.2 - rough * 0.8);
            direct += (albedo * 0.35 * nl + vec3(pSpec)) * uLightCol[i] * atten;
        }
    }

    // Hemisphere sky ambient + environment reflection probe
    vec3 hemi = mix(vec3(0.24, 0.22, 0.24), mix(uSkyHorizon, uSkyTop, 0.55), N.y * 0.5 + 0.5);
    vec3 R = reflect(-V, N);
    vec3 refl = envReflect(R, rough);
    float fres = pow(1.0 - NdotV, 4.0);
    vec3 envSpec = refl * mix(F0, vec3(1.0), fres) * (1.0 - rough * 0.72 + uClearcoat * 0.45);
    vec3 ambient = (kD * albedo * hemi * 0.88 + envSpec * 0.82) * vAo;

    vec3 color = ambient + direct + uEmissive;

    // Distance atmospheric coastal fog (kept crisp so sky, ocean & skyline stay vivid)
    float dist = length(vWorldPos - uCamPos);
    float fogT = 1.0 - exp(-pow(dist * 0.00145, 1.55));
    vec3 fogCol = mix(uSkyHorizon, uSkyTop * 0.92, 0.25) * 0.88;
    color = mix(color, fogCol, clamp(fogT, 0.0, 0.92));

    FragColor = vec4(color, uBaseColor.a);
}
)GLSL";

const char* kOceanVS = R"GLSL(
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNorm;
layout(location = 2) in vec2 aUv;
uniform mat4 uModel;
uniform mat4 uViewProj;
uniform float uTime;
out vec3 vWorldPos;
out vec2 vUv;
void main() {
    vec4 wp = uModel * vec4(aPos, 1.0);
    wp.y += sin(wp.z * 0.18 + uTime * 2.4) * 0.12 + cos(wp.x * 0.22 - uTime * 1.9) * 0.09;
    vWorldPos = wp.xyz;
    vUv = wp.xz * 0.032;
    gl_Position = uViewProj * wp;
}
)GLSL";

const char* kOceanFS = R"GLSL(
in vec3 vWorldPos;
in vec2 vUv;
out vec4 FragColor;

uniform sampler2D uWaterNorm;
uniform vec3 uCamPos;
uniform vec3 uSunDir;
uniform vec3 uSunColor;
uniform vec3 uSkyTop;
uniform vec3 uSkyHorizon;
uniform float uSunsetMix;
uniform float uTime;

void main() {
    vec2 uv1 = vUv + vec2(uTime * 0.025, uTime * 0.038);
    vec2 uv2 = vUv * 1.7 + vec2(-uTime * 0.031, uTime * 0.022);
    vec3 n1 = texture(uWaterNorm, uv1).xyz * 2.0 - 1.0;
    vec3 n2 = texture(uWaterNorm, uv2).xyz * 2.0 - 1.0;
    vec3 N = normalize(vec3((n1.x + n2.x) * 0.35, 1.0, (n1.y + n2.y) * 0.35));

    vec3 V = normalize(uCamPos - vWorldPos);
    vec3 L = normalize(uSunDir);
    vec3 R = reflect(-V, N);

    float fresnel = 0.03 + 0.97 * pow(1.0 - max(dot(N, V), 0.0), 5.0);
    vec3 skyRefl = mix(uSkyHorizon, uSkyTop, clamp(R.y * 1.4, 0.0, 1.0));

    // Turquoise tropical coastal ocean water (vivid linear reflectance)
    vec3 shallowCol = mix(vec3(0.015, 0.38, 0.52), vec3(0.03, 0.24, 0.38), uSunsetMix);
    vec3 deepCol = mix(vec3(0.008, 0.16, 0.38), vec3(0.015, 0.10, 0.24), uSunsetMix);
    float shoreT = smoothstep(22.0, 62.0, vWorldPos.x);
    vec3 waterCol = mix(shallowCol, deepCol, shoreT);

    // Sun glitter track across the water
    float spec = pow(max(dot(R, L), 0.0), 140.0) * 3.8 + pow(max(dot(R, L), 0.0), 22.0) * 0.45;
    vec3 col = mix(waterCol, skyRefl, clamp(fresnel * 0.72, 0.10, 0.78)) + uSunColor * spec;

    // White shoreline surf foam near beach edge (x ~ 20..28)
    float foamZone = 1.0 - smoothstep(20.5, 28.5, vWorldPos.x);
    float foamWave = sin(vWorldPos.x * 1.4 - uTime * 3.0 + sin(vWorldPos.z * 0.25) * 2.0);
    float foam = foamZone * smoothstep(0.15, 0.85, foamWave + 0.55);
    col = mix(col, vec3(0.82, 0.90, 0.94), clamp(foam, 0.0, 0.82));

    float dist = length(vWorldPos - uCamPos);
    float fogT = 1.0 - exp(-pow(dist * 0.00125, 1.55));
    vec3 fogCol = mix(uSkyHorizon, uSkyTop * 0.92, 0.28) * 0.78;
    col = mix(col, fogCol, clamp(fogT, 0.0, 0.88));

    FragColor = vec4(col, 1.0);
}
)GLSL";

const char* kParticleVS = R"GLSL(
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec2 aUv;
layout(location = 2) in vec4 aColor;
uniform mat4 uViewProj;
out vec2 vUv;
out vec4 vColor;
void main() {
    vUv = aUv;
    vColor = aColor;
    gl_Position = uViewProj * vec4(aPos, 1.0);
}
)GLSL";

const char* kParticleFS = R"GLSL(
in vec2 vUv;
in vec4 vColor;
out vec4 FragColor;
void main() {
    vec2 p = vUv * 2.0 - 1.0;
    float r2 = dot(p, p);
    if (r2 > 1.0) discard;
    float falloff = pow(1.0 - r2, 1.8);
    FragColor = vec4(vColor.rgb * falloff, vColor.a * falloff);
}
)GLSL";

const char* kBloomExtractFS = R"GLSL(
in vec2 vUv;
out vec4 FragColor;
uniform sampler2D uSceneTex;
void main() {
    vec3 c = texture(uSceneTex, vUv).rgb;
    float lum = dot(c, vec3(0.2126, 0.7152, 0.0722));
    vec3 outC = max(c - vec3(0.98), vec3(0.0)) * smoothstep(0.85, 1.5, lum);
    FragColor = vec4(outC, 1.0);
}
)GLSL";

const char* kBloomBlurFS = R"GLSL(
in vec2 vUv;
out vec4 FragColor;
uniform sampler2D uTex;
uniform vec2 uDir;
void main() {
    vec3 sum = texture(uTex, vUv).rgb * 0.227027;
    vec2 off1 = uDir * 1.384615;
    vec2 off2 = uDir * 3.230769;
    sum += texture(uTex, vUv + off1).rgb * 0.316216;
    sum += texture(uTex, vUv - off1).rgb * 0.316216;
    sum += texture(uTex, vUv + off2).rgb * 0.070270;
    sum += texture(uTex, vUv - off2).rgb * 0.070270;
    FragColor = vec4(sum, 1.0);
}
)GLSL";

const char* kCompositeFS = R"GLSL(
in vec2 vUv;
out vec4 FragColor;
uniform sampler2D uSceneTex;
uniform sampler2D uBloomTex;
uniform float uBloomStrength;
uniform float uNitroAmount;
uniform float uCrashFade;

vec3 acesFilm(vec3 x) {
    float a = 2.51;
    float b = 0.03;
    float c = 2.43;
    float d = 0.59;
    float e = 0.14;
    return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
}

void main() {
    vec2 uv = vUv;
    vec2 dv = uv - vec2(0.5);
    float dist = length(dv);

    // Subtle Nitro radial chromatic/speed zoom near screen edges
    vec3 hdr;
    if (uNitroAmount > 0.02) {
        float shift = uNitroAmount * 0.008 * smoothstep(0.2, 0.7, dist);
        hdr.r = texture(uSceneTex, uv - dv * shift).r;
        hdr.g = texture(uSceneTex, uv).g;
        hdr.b = texture(uSceneTex, uv + dv * shift).b;
    } else {
        hdr = texture(uSceneTex, uv).rgb;
    }

    vec3 bloom = texture(uBloomTex, uv).rgb * uBloomStrength;
    vec3 col = acesFilm(hdr + bloom);

    // Subtle cinematic vignette + crash crimson pulse
    float vig = 1.0 - smoothstep(0.45, 0.95, dist) * 0.22;
    col *= vig;
    col = mix(col, vec3(0.45, 0.06, 0.05), clamp(uCrashFade * 0.45, 0.0, 0.45));

    col = pow(col, vec3(1.0 / 2.2));
    FragColor = vec4(col, 1.0);
}
)GLSL";

const char* kHudVS = R"GLSL(
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec2 aUv;
layout(location = 2) in vec4 aColor;
layout(location = 3) in float aMode;
layout(location = 4) in vec3 aParam;
uniform vec2 uScreenSize;
out vec2 vUv;
out vec4 vColor;
out float vMode;
out vec3 vParam;
void main() {
    vec2 ndc = (aPos / uScreenSize) * 2.0 - 1.0;
    ndc.y = -ndc.y;
    vUv = aUv;
    vColor = aColor;
    vMode = aMode;
    vParam = aParam;
    gl_Position = vec4(ndc, 0.0, 1.0);
}
)GLSL";

const char* kHudFS = R"GLSL(
in vec2 vUv;
in vec4 vColor;
in float vMode;
in vec3 vParam;
out vec4 FragColor;
uniform sampler2D uTex;

float sdRoundBox(vec2 p, vec2 b, float r) {
    vec2 q = abs(p) - b + r;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

void main() {
    if (vMode > 2.5) {
        // Rounded rect with anti-aliased edge
        vec2 halfSize = vParam.xy * 0.5;
        vec2 p = (vUv - 0.5) * vParam.xy;
        float d = sdRoundBox(p, halfSize, vParam.z);
        float a = 1.0 - smoothstep(-1.0, 1.0, d);
        FragColor = vec4(vColor.rgb, vColor.a * a);
    } else if (vMode > 0.5) {
        vec4 s = texture(uTex, vUv);
        FragColor = vec4(s.rgb * vColor.rgb, s.a * vColor.a);
    } else {
        FragColor = vColor;
    }
}
)GLSL";

} // namespace

Renderer::~Renderer() {
    shutdown();
}

bool Renderer::init(IPlatform* platform, int width, int height) {
    platform_ = platform;
    viewW_ = std::max(1, width);
    viewH_ = std::max(1, height);

    if (!gl::initFunctions()) {
        if (platform_) platform_->logError("Failed to initialize OpenGL functions");
        return false;
    }

    if (!compilePrograms()) return false;
    createProceduralWorldGeoms();
    loadFontMetrics();

    // 1x1 white & flat-normal fallback textures
    uint8_t white[4] = {255, 255, 255, 255};
    glGenTextures(1, &texWhite_);
    glBindTexture(GL_TEXTURE_2D, texWhite_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, white);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

    uint8_t flatN[4] = {128, 128, 255, 200};
    glGenTextures(1, &texFlatNormal_);
    glBindTexture(GL_TEXTURE_2D, texFlatNormal_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, flatN);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

    // Preload UI textures
    getTexture("font_atlas");
    getTexture("ui_icons");
    getTexture("asphalt_albedo");
    getTexture("asphalt_norm_rough");
    getTexture("sand_beach");
    getTexture("water_normal");

    rebuildFramebuffers();
    return true;
}

void Renderer::shutdown() {
    destroyFramebuffers();
    for (auto& kv : meshes_) {
        for (auto& sm : kv.second.submeshes) {
            if (sm.vao) glDeleteVertexArrays(1, &sm.vao);
            if (sm.vbo) glDeleteBuffers(1, &sm.vbo);
            if (sm.ibo) glDeleteBuffers(1, &sm.ibo);
        }
    }
    meshes_.clear();
    for (auto* m : {&roadMesh_, &curbLeftMesh_, &curbRightMesh_, &beachMesh_, &oceanMesh_}) {
        for (auto& sm : m->submeshes) {
            if (sm.vao) glDeleteVertexArrays(1, &sm.vao);
            if (sm.vbo) glDeleteBuffers(1, &sm.vbo);
            if (sm.ibo) glDeleteBuffers(1, &sm.ibo);
        }
        m->submeshes.clear();
    }
    for (auto& kv : textures_) {
        if (kv.second) glDeleteTextures(1, &kv.second);
    }
    textures_.clear();
    if (texWhite_) { glDeleteTextures(1, &texWhite_); texWhite_ = 0; }
    if (texFlatNormal_) { glDeleteTextures(1, &texFlatNormal_); texFlatNormal_ = 0; }
    if (quadVao_) { glDeleteVertexArrays(1, &quadVao_); quadVao_ = 0; }
    if (quadVbo_) { glDeleteBuffers(1, &quadVbo_); quadVbo_ = 0; }
    if (particleVao_) { glDeleteVertexArrays(1, &particleVao_); particleVao_ = 0; }
    if (particleVbo_) { glDeleteBuffers(1, &particleVbo_); particleVbo_ = 0; }
    if (hudVao_) { glDeleteVertexArrays(1, &hudVao_); hudVao_ = 0; }
    if (hudVbo_) { glDeleteBuffers(1, &hudVbo_); hudVbo_ = 0; }

    for (GLuint* p : {&progShadow_, &progPbr_, &progSky_, &progOcean_, &progParticle_, &progBloomExtract_, &progBloomBlur_, &progComposite_, &progHud_}) {
        if (*p) { glDeleteProgram(*p); *p = 0; }
    }
}

void Renderer::resize(int width, int height) {
    width = std::max(1, width);
    height = std::max(1, height);
    if (width == viewW_ && height == viewH_) return;
    viewW_ = width;
    viewH_ = height;
    rebuildFramebuffers();
}

void Renderer::setQuality(int qualityLevel) {
    int q = clamp(qualityLevel, 0, 3);
    if (q == quality_) return;
    quality_ = q;
    rebuildFramebuffers();
}

bool Renderer::compilePrograms() {
    progShadow_ = linkProgram(kShadowVS, kShadowFS, platform_);
    progPbr_ = linkProgram(kPbrVS, kPbrFS, platform_);
    progSky_ = linkProgram(kQuadVS, kSkyFS, platform_);
    progOcean_ = linkProgram(kOceanVS, kOceanFS, platform_);
    progParticle_ = linkProgram(kParticleVS, kParticleFS, platform_);
    progBloomExtract_ = linkProgram(kQuadVS, kBloomExtractFS, platform_);
    progBloomBlur_ = linkProgram(kQuadVS, kBloomBlurFS, platform_);
    progComposite_ = linkProgram(kQuadVS, kCompositeFS, platform_);
    progHud_ = linkProgram(kHudVS, kHudFS, platform_);
    return progShadow_ && progPbr_ && progSky_ && progOcean_ && progParticle_ && progBloomExtract_ && progBloomBlur_ && progComposite_ && progHud_;
}

void Renderer::destroyFramebuffers() {
    if (fboShadow_) { glDeleteFramebuffers(1, &fboShadow_); fboShadow_ = 0; }
    if (texShadow_) { glDeleteTextures(1, &texShadow_); texShadow_ = 0; }
    if (fboHdr_) { glDeleteFramebuffers(1, &fboHdr_); fboHdr_ = 0; }
    if (texHdrColor_) { glDeleteTextures(1, &texHdrColor_); texHdrColor_ = 0; }
    if (texHdrDepth_) { glDeleteTextures(1, &texHdrDepth_); texHdrDepth_ = 0; }
    for (int i = 0; i < 2; ++i) {
        if (fboBloom_[i]) { glDeleteFramebuffers(1, &fboBloom_[i]); fboBloom_[i] = 0; }
        if (texBloom_[i]) { glDeleteTextures(1, &texBloom_[i]); texBloom_[i] = 0; }
    }
}

void Renderer::rebuildFramebuffers() {
    destroyFramebuffers();

    static constexpr float kScales[4] = {0.72f, 0.85f, 1.0f, 1.0f};
    static constexpr int kShadows[4] = {0, 1024, 1536, 2048};
    float sc = kScales[quality_];
    fboW_ = std::max(320, static_cast<int>(viewW_ * sc));
    fboH_ = std::max(240, static_cast<int>(viewH_ * sc));
    shadowRes_ = kShadows[quality_];

    // 1) Shadow FBO
    if (shadowRes_ > 0) {
        glGenFramebuffers(1, &fboShadow_);
        glGenTextures(1, &texShadow_);
        glBindTexture(GL_TEXTURE_2D, texShadow_);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, shadowRes_, shadowRes_, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindFramebuffer(GL_FRAMEBUFFER, fboShadow_);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, texShadow_, 0);
        GLenum none = GL_NONE;
        glDrawBuffers(1, &none);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            if (platform_) platform_->logError("Shadow FBO incomplete; disabling shadows");
            glDeleteFramebuffers(1, &fboShadow_); fboShadow_ = 0;
            glDeleteTextures(1, &texShadow_); texShadow_ = 0;
            shadowRes_ = 0;
        }
    }

    // 2) HDR FBO (use RGBA16F only if color_buffer_float/half_float supported, else RGBA8)
    bool useFloatFbo = true;
#if defined(__ANDROID__)
    const char* exts = reinterpret_cast<const char*>(glGetString(GL_EXTENSIONS));
    useFloatFbo = exts && (std::strstr(exts, "EXT_color_buffer_float") != nullptr ||
                           std::strstr(exts, "EXT_color_buffer_half_float") != nullptr);
#endif

    glGenFramebuffers(1, &fboHdr_);
    glGenTextures(1, &texHdrColor_);
    glBindTexture(GL_TEXTURE_2D, texHdrColor_);
    if (useFloatFbo) {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, fboW_, fboH_, 0, GL_RGBA, GL_HALF_FLOAT, nullptr);
    } else {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, fboW_, fboH_, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    }
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glGenTextures(1, &texHdrDepth_);
    glBindTexture(GL_TEXTURE_2D, texHdrDepth_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, fboW_, fboH_, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glBindFramebuffer(GL_FRAMEBUFFER, fboHdr_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texHdrColor_, 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, texHdrDepth_, 0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        glBindTexture(GL_TEXTURE_2D, texHdrColor_);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, fboW_, fboH_, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texHdrColor_, 0);
        if (platform_) platform_->logInfo("HDR FBO fell back to RGBA8");
    }

    // 3) Half-res Bloom FBO pair
    int bw = std::max(160, fboW_ / 2);
    int bh = std::max(120, fboH_ / 2);
    for (int i = 0; i < 2; ++i) {
        glGenFramebuffers(1, &fboBloom_[i]);
        glGenTextures(1, &texBloom_[i]);
        glBindTexture(GL_TEXTURE_2D, texBloom_[i]);
        if (useFloatFbo) {
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, bw, bh, 0, GL_RGBA, GL_HALF_FLOAT, nullptr);
        } else {
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, bw, bh, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        }
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindFramebuffer(GL_FRAMEBUFFER, fboBloom_[i]);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texBloom_[i], 0);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            glBindTexture(GL_TEXTURE_2D, texBloom_[i]);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, bw, bh, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texBloom_[i], 0);
        }
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

namespace {
Submesh buildQuadGridSubmesh(float x0, float x1, float z0, float z1, float y, int segX, int segZ, float u0, float u1, float v0, float v1, const Material& mat) {
    std::vector<float> verts;
    std::vector<uint32_t> inds;
    verts.reserve((segX + 1) * (segZ + 1) * 9);
    for (int iz = 0; iz <= segZ; ++iz) {
        float tz = static_cast<float>(iz) / segZ;
        float z = lerp(z0, z1, tz);
        float v = lerp(v0, v1, tz);
        for (int ix = 0; ix <= segX; ++ix) {
            float tx = static_cast<float>(ix) / segX;
            float x = lerp(x0, x1, tx);
            float u = lerp(u0, u1, tx);
            verts.insert(verts.end(), {x, y, z, 0.0f, 1.0f, 0.0f, u, v, 1.0f});
        }
    }
    for (int iz = 0; iz < segZ; ++iz) {
        for (int ix = 0; ix < segX; ++ix) {
            uint32_t a = iz * (segX + 1) + ix;
            uint32_t b = a + 1;
            uint32_t c = a + (segX + 1) + 1;
            uint32_t d = a + (segX + 1);
            inds.insert(inds.end(), {a, d, c, a, c, b});
        }
    }
    Submesh sm;
    sm.material = mat;
    sm.indexCount = static_cast<GLsizei>(inds.size());
    glGenVertexArrays(1, &sm.vao);
    glGenBuffers(1, &sm.vbo);
    glGenBuffers(1, &sm.ibo);
    glBindVertexArray(sm.vao);
    glBindBuffer(GL_ARRAY_BUFFER, sm.vbo);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(verts.size() * sizeof(float)), verts.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, sm.ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(inds.size() * sizeof(uint32_t)), inds.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 9 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 9 * sizeof(float), (void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 9 * sizeof(float), (void*)(6 * sizeof(float)));
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE, 9 * sizeof(float), (void*)(8 * sizeof(float)));
    glBindVertexArray(0);
    return sm;
}

Submesh buildBoxSubmesh(float cx, float cy, float cz, float sx, float sy, float sz, const Material& mat) {
    float hx = sx * 0.5f, hy = sy * 0.5f, hz = sz * 0.5f;
    struct Face { float nx, ny, nz; float p[4][3]; };
    Face faces[6] = {
        {0, 1, 0,  {{-hx, hy, hz}, {hx, hy, hz}, {hx, hy, -hz}, {-hx, hy, -hz}}},
        {0, -1, 0, {{-hx, -hy, -hz}, {hx, -hy, -hz}, {hx, -hy, hz}, {-hx, -hy, hz}}},
        {1, 0, 0,  {{hx, -hy, hz}, {hx, -hy, -hz}, {hx, hy, -hz}, {hx, hy, hz}}},
        {-1, 0, 0, {{-hx, -hy, -hz}, {-hx, -hy, hz}, {-hx, hy, hz}, {-hx, hy, -hz}}},
        {0, 0, 1,  {{-hx, -hy, hz}, {hx, -hy, hz}, {hx, hy, hz}, {-hx, hy, hz}}},
        {0, 0, -1, {{hx, -hy, -hz}, {-hx, -hy, -hz}, {-hx, hy, -hz}, {hx, hy, -hz}}},
    };
    float uvs[4][2] = {{0, 1}, {1, 1}, {1, 0}, {0, 0}};
    std::vector<float> verts;
    std::vector<uint32_t> inds;
    for (int f = 0; f < 6; ++f) {
        uint32_t base = static_cast<uint32_t>(verts.size() / 9);
        for (int k = 0; k < 4; ++k) {
            verts.insert(verts.end(), {
                cx + faces[f].p[k][0], cy + faces[f].p[k][1], cz + faces[f].p[k][2],
                faces[f].nx, faces[f].ny, faces[f].nz,
                uvs[k][0], uvs[k][1], 0.9f
            });
        }
        inds.insert(inds.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
    }
    Submesh sm;
    sm.material = mat;
    sm.indexCount = static_cast<GLsizei>(inds.size());
    glGenVertexArrays(1, &sm.vao);
    glGenBuffers(1, &sm.vbo);
    glGenBuffers(1, &sm.ibo);
    glBindVertexArray(sm.vao);
    glBindBuffer(GL_ARRAY_BUFFER, sm.vbo);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(verts.size() * sizeof(float)), verts.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, sm.ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(inds.size() * sizeof(uint32_t)), inds.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 9 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 9 * sizeof(float), (void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 9 * sizeof(float), (void*)(6 * sizeof(float)));
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE, 9 * sizeof(float), (void*)(8 * sizeof(float)));
    glBindVertexArray(0);
    return sm;
}
} // namespace

void Renderer::createProceduralWorldGeoms() {
    // Fullscreen quad
    float qv[] = {
        -1.0f, -1.0f, 0.0f, 0.0f,
         1.0f, -1.0f, 1.0f, 0.0f,
         1.0f,  1.0f, 1.0f, 1.0f,
        -1.0f, -1.0f, 0.0f, 0.0f,
         1.0f,  1.0f, 1.0f, 1.0f,
        -1.0f,  1.0f, 0.0f, 1.0f,
    };
    glGenVertexArrays(1, &quadVao_);
    glGenBuffers(1, &quadVbo_);
    glBindVertexArray(quadVao_);
    glBindBuffer(GL_ARRAY_BUFFER, quadVbo_);
    glBufferData(GL_ARRAY_BUFFER, sizeof(qv), qv, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)(2 * sizeof(float)));

    // Particle streaming VBO
    glGenVertexArrays(1, &particleVao_);
    glGenBuffers(1, &particleVbo_);
    glBindVertexArray(particleVao_);
    glBindBuffer(GL_ARRAY_BUFFER, particleVbo_);
    glBufferData(GL_ARRAY_BUFFER, 2048 * 6 * 9 * sizeof(float), nullptr, GL_STREAM_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 9 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 9 * sizeof(float), (void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, 9 * sizeof(float), (void*)(5 * sizeof(float)));

    // HUD streaming VBO
    glGenVertexArrays(1, &hudVao_);
    glGenBuffers(1, &hudVbo_);
    glBindVertexArray(hudVao_);
    glBindBuffer(GL_ARRAY_BUFFER, hudVbo_);
    glBufferData(GL_ARRAY_BUFFER, 4096 * sizeof(HudVert), nullptr, GL_STREAM_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(HudVert), (void*)offsetof(HudVert, x));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(HudVert), (void*)offsetof(HudVert, u));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(HudVert), (void*)offsetof(HudVert, r));
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE, sizeof(HudVert), (void*)offsetof(HudVert, mode));
    glEnableVertexAttribArray(4);
    glVertexAttribPointer(4, 3, GL_FLOAT, GL_FALSE, sizeof(HudVert), (void*)offsetof(HudVert, param0));
    glBindVertexArray(0);

    // 30m modular highway asphalt chunk (-7.2m .. +7.2m wide, 4 lanes of 3.5m)
    Material roadMat;
    roadMat.baseColor = {1.0f, 1.0f, 1.0f, 1.0f};
    roadMat.roughness = 0.65f;
    roadMat.textureId = getTexture("asphalt_albedo");
    roadMat.normalRoughTexId = getTexture("asphalt_norm_rough");
    roadMesh_.submeshes.push_back(buildQuadGridSubmesh(-7.3f, 7.3f, -15.0f, 15.0f, 0.0f, 4, 8, 0.0f, 1.0f, 0.0f, 2.0f, roadMat));

    // Left sidewalk + curb + coastal urban ground plane extending under city & mountains
    Material walkMat;
    walkMat.baseColor = {0.26f, 0.25f, 0.24f, 1.0f};
    walkMat.roughness = 0.85f;
    curbLeftMesh_.submeshes.push_back(buildBoxSubmesh(-11.2f, 0.14f, 0.0f, 7.8f, 0.28f, 30.0f, walkMat));
    Material urbanGroundMat;
    urbanGroundMat.baseColor = {0.14f, 0.17f, 0.13f, 1.0f};
    urbanGroundMat.roughness = 0.92f;
    curbLeftMesh_.submeshes.push_back(buildQuadGridSubmesh(-260.0f, -15.0f, -15.0f, 15.0f, 0.02f, 2, 2, 0.0f, 1.0f, 0.0f, 1.0f, urbanGroundMat));

    // Right coastal promenade curb (x = +7.3..+11.2) + golden sandy beach (+11.0..+22.5)
    Material curbMat;
    curbMat.baseColor = {0.42f, 0.30f, 0.25f, 1.0f};
    curbMat.roughness = 0.72f;
    curbRightMesh_.submeshes.push_back(buildBoxSubmesh(7.55f, 0.14f, 0.0f, 0.55f, 0.28f, 30.0f, curbMat));
    curbRightMesh_.submeshes.push_back(buildBoxSubmesh(9.4f, 0.10f, 0.0f, 3.6f, 0.20f, 30.0f, walkMat));

    Material sandMat;
    sandMat.baseColor = {0.58f, 0.52f, 0.44f, 1.0f};
    sandMat.roughness = 0.88f;
    sandMat.textureId = getTexture("sand_beach");
    beachMesh_.submeshes.push_back(buildQuadGridSubmesh(11.0f, 22.5f, -15.0f, 15.0f, -0.25f, 4, 4, 0.0f, 1.4f, 0.0f, 2.0f, sandMat));

    // Coastal ocean grid stretching out from beach edge to far horizon
    Material oceanMat;
    oceanMat.textureId = getTexture("water_normal");
    oceanMesh_.submeshes.push_back(buildQuadGridSubmesh(19.5f, 650.0f, -520.0f, 120.0f, -0.58f, 36, 48, 0.0f, 1.0f, 0.0f, 1.0f, oceanMat));
}

GLuint Renderer::loadTextureAsset(const std::string& name) {
    if (!platform_) return texWhite_;
    std::vector<uint8_t> raw;
    if (!platform_->readAssetBytes("textures/" + name + ".vxtex", raw)) {
        return texWhite_;
    }
    if (raw.size() < 24 || std::memcmp(raw.data(), "VXTX", 4) != 0) return texWhite_;
    uint32_t ver = 0, w = 0, h = 0, flags = 0, compSize = 0;
    std::memcpy(&ver, raw.data() + 4, 4);
    std::memcpy(&w, raw.data() + 8, 4);
    std::memcpy(&h, raw.data() + 12, 4);
    std::memcpy(&flags, raw.data() + 16, 4);
    std::memcpy(&compSize, raw.data() + 20, 4);
    if (ver != 1 || raw.size() < 24 + compSize || w == 0 || h == 0) return texWhite_;

    std::vector<uint8_t> pixels(static_cast<size_t>(w) * h * 4);
    const uint8_t* src = raw.data() + 24;
    const uint8_t* srcEnd = src + compSize;
    size_t dstIdx = 0;
    const size_t totalBytes = pixels.size();

    while (src < srcEnd && dstIdx < totalBytes) {
        uint8_t ctrl = *src++;
        if (ctrl < 128) {
            int count = static_cast<int>(ctrl) + 1;
            if (src + 4 > srcEnd) break;
            for (int k = 0; k < count && dstIdx + 4 <= totalBytes; ++k) {
                std::memcpy(&pixels[dstIdx], src, 4);
                dstIdx += 4;
            }
            src += 4;
        } else {
            int count = static_cast<int>(ctrl) - 127;
            size_t bytes = static_cast<size_t>(count) * 4;
            if (src + bytes > srcEnd) bytes = static_cast<size_t>(srcEnd - src);
            if (dstIdx + bytes > totalBytes) bytes = totalBytes - dstIdx;
            std::memcpy(&pixels[dstIdx], src, bytes);
            src += bytes;
            dstIdx += bytes;
        }
    }

    GLuint tid = 0;
    glGenTextures(1, &tid);
    glBindTexture(GL_TEXTURE_2D, tid);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, static_cast<GLsizei>(w), static_cast<GLsizei>(h), 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    bool repeat = (flags & 2u) != 0;
    bool mipmap = (flags & 4u) != 0;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE);
    if (mipmap) {
        glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    } else {
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    }
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    return tid;
}

GLuint Renderer::getTexture(const std::string& name) {
    if (name.empty()) return texWhite_;
    auto it = textures_.find(name);
    if (it != textures_.end()) return it->second;
    GLuint id = loadTextureAsset(name);
    textures_[name] = id;
    return id;
}

bool Renderer::loadMeshAsset(const std::string& name, Mesh& outMesh) {
    if (!platform_) return false;
    std::vector<uint8_t> raw;
    if (!platform_->readAssetBytes("meshes/" + name + ".vxmesh", raw)) return false;
    if (raw.size() < 36 || std::memcmp(raw.data(), "VXMS", 4) != 0) return false;

    size_t pos = 4;
    auto readBytes = [&](void* dst, size_t n) -> bool {
        if (pos + n > raw.size()) return false;
        std::memcpy(dst, raw.data() + pos, n);
        pos += n;
        return true;
    };

    uint32_t ver = 0, numSubs = 0;
    if (!readBytes(&ver, 4) || !readBytes(&numSubs, 4) || ver != 1) return false;
    if (!readBytes(&outMesh.bounds.min, 12) || !readBytes(&outMesh.bounds.max, 12)) return false;

    outMesh.submeshes.reserve(numSubs);
    for (uint32_t s = 0; s < numSubs; ++s) {
        Submesh sm;
        uint32_t texNameLen = 0, numVerts = 0, numIndices = 0;
        if (!readBytes(&sm.material.baseColor, 16)) return false;
        if (!readBytes(&sm.material.metallic, 4)) return false;
        if (!readBytes(&sm.material.roughness, 4)) return false;
        if (!readBytes(&sm.material.clearcoat, 4)) return false;
        if (!readBytes(&sm.material.emissive, 12)) return false;
        if (!readBytes(&sm.material.flags, 4)) return false;
        if (!readBytes(&texNameLen, 4)) return false;
        if (!readBytes(&numVerts, 4)) return false;
        if (!readBytes(&numIndices, 4)) return false;

        std::string texName(texNameLen, '\0');
        if (texNameLen > 0 && !readBytes(texName.data(), texNameLen)) return false;
        sm.material.textureId = getTexture(texName);

        std::vector<float> verts(static_cast<size_t>(numVerts) * 9);
        std::vector<uint32_t> inds(numIndices);
        if (numVerts > 0 && !readBytes(verts.data(), verts.size() * 4)) return false;
        if (numIndices > 0 && !readBytes(inds.data(), inds.size() * 4)) return false;

        sm.indexCount = static_cast<GLsizei>(numIndices);
        glGenVertexArrays(1, &sm.vao);
        glGenBuffers(1, &sm.vbo);
        glGenBuffers(1, &sm.ibo);
        glBindVertexArray(sm.vao);
        glBindBuffer(GL_ARRAY_BUFFER, sm.vbo);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(verts.size() * 4), verts.data(), GL_STATIC_DRAW);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, sm.ibo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(inds.size() * 4), inds.data(), GL_STATIC_DRAW);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 9 * sizeof(float), (void*)0);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 9 * sizeof(float), (void*)(3 * sizeof(float)));
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 9 * sizeof(float), (void*)(6 * sizeof(float)));
        glEnableVertexAttribArray(3);
        glVertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE, 9 * sizeof(float), (void*)(8 * sizeof(float)));
        glBindVertexArray(0);
        outMesh.submeshes.push_back(sm);
    }
    return true;
}

const Mesh* Renderer::getMesh(const std::string& name) {
    auto it = meshes_.find(name);
    if (it != meshes_.end()) return &it->second;
    Mesh m;
    if (!loadMeshAsset(name, m)) return nullptr;
    auto ins = meshes_.emplace(name, std::move(m));
    return &ins.first->second;
}

bool Renderer::loadFontMetrics() {
    if (!platform_) return false;
    std::vector<uint8_t> raw;
    if (!platform_->readAssetBytes("textures/font_metrics.bin", raw)) return false;
    if (raw.size() < 8) return false;
    uint32_t ver = 0, count = 0;
    std::memcpy(&ver, raw.data(), 4);
    std::memcpy(&count, raw.data() + 4, 4);
    if (ver != 1 || raw.size() < 8 + count * 32) return false;
    glyphs_.resize(count);
    std::memcpy(glyphs_.data(), raw.data() + 8, count * sizeof(FontGlyph));
    return true;
}

void Renderer::beginFrame(const Mat4& view, const Mat4& proj, const Vec3& camPos, const SceneEnvironment& env) {
    view_ = view;
    proj_ = proj;
    viewProj_ = proj * view;
    camPos_ = camPos;
    env_ = env;

    // Invert viewProj for Sky Dome ray direction
    const float* m = viewProj_.m;
    // Standard 4x4 matrix inversion
    float inv[16]{};
    inv[0] = m[5]*m[10]*m[15] - m[5]*m[11]*m[14] - m[9]*m[6]*m[15] + m[9]*m[7]*m[14] + m[13]*m[6]*m[11] - m[13]*m[7]*m[10];
    inv[4] = -m[4]*m[10]*m[15] + m[4]*m[11]*m[14] + m[8]*m[6]*m[15] - m[8]*m[7]*m[14] - m[12]*m[6]*m[11] + m[12]*m[7]*m[10];
    inv[8] = m[4]*m[9]*m[15] - m[4]*m[11]*m[13] - m[8]*m[5]*m[15] + m[8]*m[7]*m[13] + m[12]*m[5]*m[11] - m[12]*m[7]*m[9];
    inv[12] = -m[4]*m[9]*m[14] + m[4]*m[10]*m[13] + m[8]*m[5]*m[14] - m[8]*m[6]*m[13] - m[12]*m[5]*m[10] + m[12]*m[6]*m[9];
    inv[1] = -m[1]*m[10]*m[15] + m[1]*m[11]*m[14] + m[9]*m[2]*m[15] - m[9]*m[3]*m[14] - m[13]*m[2]*m[11] + m[13]*m[3]*m[10];
    inv[5] = m[0]*m[10]*m[15] - m[0]*m[11]*m[14] - m[8]*m[2]*m[15] + m[8]*m[3]*m[14] + m[12]*m[2]*m[11] - m[12]*m[3]*m[10];
    inv[9] = -m[0]*m[9]*m[15] + m[0]*m[11]*m[13] + m[8]*m[1]*m[15] - m[8]*m[3]*m[13] - m[12]*m[1]*m[11] + m[12]*m[3]*m[9];
    inv[13] = m[0]*m[9]*m[14] - m[0]*m[10]*m[13] - m[8]*m[1]*m[14] + m[8]*m[2]*m[13] + m[12]*m[1]*m[10] - m[12]*m[2]*m[9];
    inv[2] = m[1]*m[6]*m[15] - m[1]*m[7]*m[14] - m[5]*m[2]*m[15] + m[5]*m[3]*m[14] + m[13]*m[2]*m[7] - m[13]*m[3]*m[6];
    inv[6] = -m[0]*m[6]*m[15] + m[0]*m[7]*m[14] + m[4]*m[2]*m[15] - m[4]*m[3]*m[14] - m[12]*m[2]*m[7] + m[12]*m[3]*m[6];
    inv[10] = m[0]*m[5]*m[15] - m[0]*m[7]*m[13] - m[4]*m[1]*m[15] + m[4]*m[3]*m[13] + m[12]*m[1]*m[7] - m[12]*m[3]*m[5];
    inv[14] = -m[0]*m[5]*m[14] + m[0]*m[6]*m[13] + m[4]*m[1]*m[14] - m[4]*m[2]*m[13] - m[12]*m[1]*m[6] + m[12]*m[2]*m[5];
    inv[3] = -m[1]*m[6]*m[11] + m[1]*m[7]*m[10] + m[5]*m[2]*m[11] - m[5]*m[3]*m[10] - m[9]*m[2]*m[7] + m[9]*m[3]*m[6];
    inv[7] = m[0]*m[6]*m[11] - m[0]*m[7]*m[10] - m[4]*m[2]*m[11] + m[4]*m[3]*m[10] + m[8]*m[2]*m[7] - m[8]*m[3]*m[6];
    inv[11] = -m[0]*m[5]*m[11] + m[0]*m[7]*m[9] + m[4]*m[1]*m[11] - m[4]*m[3]*m[9] - m[8]*m[1]*m[7] + m[8]*m[3]*m[5];
    inv[15] = m[0]*m[5]*m[10] - m[0]*m[6]*m[9] - m[4]*m[1]*m[10] + m[4]*m[2]*m[9] + m[8]*m[1]*m[6] - m[8]*m[2]*m[5];
    float det = m[0]*inv[0] + m[1]*inv[4] + m[2]*inv[8] + m[3]*inv[12];
    if (std::abs(det) > 1e-8f) {
        float invDet = 1.0f / det;
        for (int i = 0; i < 16; ++i) invViewProj_.m[i] = inv[i] * invDet;
    }

    drawCalls_.clear();
    roadChunkZs_.clear();
    hasOcean_ = false;
    particleCountVerts_ = 0;
}

void Renderer::submitMesh(const DrawCall& dc) {
    if (dc.mesh) drawCalls_.push_back(dc);
}

void Renderer::submitRoadChunk(float zCenter, float /*length*/, bool /*withGuardrail*/) {
    roadChunkZs_.push_back(zCenter);
}

void Renderer::submitOcean(float playerZ) {
    oceanZ_ = playerZ;
    hasOcean_ = true;
}

void Renderer::submitParticles(const std::vector<Particle>& particles, const Vec3& camRight, const Vec3& camUp) {
    if (particles.empty()) return;
    // Rendered during endWorldAndPostProcess after opaque + ocean!
    // Store vertex buffer directly now while camera basis is fresh
    int count = std::min<int>(static_cast<int>(particles.size()), 2048);
    std::vector<float> verts;
    verts.reserve(static_cast<size_t>(count) * 6 * 9);
    for (int i = 0; i < count; ++i) {
        const Particle& p = particles[i];
        float lifeT = clamp(p.life / std::max(0.001f, p.maxLife), 0.0f, 1.0f);
        float sz = p.size + p.grow * (1.0f - lifeT);
        Vec3 r = camRight * (sz * 0.5f);
        Vec3 u = camUp * (sz * 0.5f);
        Vec3 p0 = p.pos - r - u;
        Vec3 p1 = p.pos + r - u;
        Vec3 p2 = p.pos + r + u;
        Vec3 p3 = p.pos - r + u;
        float alpha = p.color.w * lifeT;
        float cr = p.color.x, cg = p.color.y, cb = p.color.z;
        auto pushV = [&](const Vec3& v, float uu, float vv) {
            verts.insert(verts.end(), {v.x, v.y, v.z, uu, vv, cr, cg, cb, alpha});
        };
        pushV(p0, 0, 0); pushV(p1, 1, 0); pushV(p2, 1, 1);
        pushV(p0, 0, 0); pushV(p2, 1, 1); pushV(p3, 0, 1);
    }
    glBindBuffer(GL_ARRAY_BUFFER, particleVbo_);
    glBufferSubData(GL_ARRAY_BUFFER, 0, static_cast<GLsizeiptr>(verts.size() * sizeof(float)), verts.data());
    particleCountVerts_ = static_cast<GLsizei>(verts.size() / 9);
}

void Renderer::endWorldAndPostProcess() {
    // 1) Shadow Depth Pass
    Vec3 sunD = env_.sunDir.normalized();
    Vec3 focus = env_.playerPos + Vec3(0.0f, 0.0f, -38.0f);
    Mat4 lightView = Mat4::lookAt(focus + sunD * 95.0f, focus, Vec3(0.0f, 1.0f, 0.0f));
    Mat4 lightProj = Mat4::ortho(-42.0f, 42.0f, -68.0f, 68.0f, 10.0f, 220.0f);
    lightSpace_ = lightProj * lightView;

    if (shadowRes_ > 0 && fboShadow_) {
        glBindFramebuffer(GL_FRAMEBUFFER, fboShadow_);
        glViewport(0, 0, shadowRes_, shadowRes_);
        glClear(GL_DEPTH_BUFFER_BIT);
        glEnable(GL_DEPTH_TEST);
        glEnable(GL_CULL_FACE);
        glCullFace(GL_FRONT); // reduce shadow acne
        glUseProgram(progShadow_);
        GLint uLMvp = glGetUniformLocation(progShadow_, "uLightMVP");

        for (const auto& dc : drawCalls_) {
            if (!dc.castShadow || !dc.mesh) continue;
            Mat4 mvp = lightSpace_ * dc.model;
            glUniformMatrix4fv(uLMvp, 1, GL_FALSE, mvp.m);
            for (const auto& sm : dc.mesh->submeshes) {
                glBindVertexArray(sm.vao);
                glDrawElements(GL_TRIANGLES, sm.indexCount, GL_UNSIGNED_INT, nullptr);
            }
        }
        glCullFace(GL_BACK);
    }

    // 2) HDR Main World Pass
    glBindFramebuffer(GL_FRAMEBUFFER, fboHdr_);
    glViewport(0, 0, fboW_, fboH_);
    glClearColor(env_.skyHorizon.x, env_.skyHorizon.y, env_.skyHorizon.z, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    // 2a) Sky Dome
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glUseProgram(progSky_);
    glUniformMatrix4fv(glGetUniformLocation(progSky_, "uInvViewProj"), 1, GL_FALSE, invViewProj_.m);
    glUniform3f(glGetUniformLocation(progSky_, "uCamPos"), camPos_.x, camPos_.y, camPos_.z);
    glUniform3f(glGetUniformLocation(progSky_, "uSunDir"), sunD.x, sunD.y, sunD.z);
    glUniform3f(glGetUniformLocation(progSky_, "uSunColor"), env_.sunColor.x, env_.sunColor.y, env_.sunColor.z);
    glUniform3f(glGetUniformLocation(progSky_, "uSkyTop"), env_.skyTop.x, env_.skyTop.y, env_.skyTop.z);
    glUniform3f(glGetUniformLocation(progSky_, "uSkyHorizon"), env_.skyHorizon.x, env_.skyHorizon.y, env_.skyHorizon.z);
    glUniform1f(glGetUniformLocation(progSky_, "uSunsetMix"), env_.sunsetMix);
    glUniform1f(glGetUniformLocation(progSky_, "uTime"), env_.timeSec);
    glBindVertexArray(quadVao_);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    // 2b) Opaque PBR Geometry + Road + Coastline
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glUseProgram(progPbr_);
    glUniformMatrix4fv(glGetUniformLocation(progPbr_, "uViewProj"), 1, GL_FALSE, viewProj_.m);
    glUniformMatrix4fv(glGetUniformLocation(progPbr_, "uLightSpace"), 1, GL_FALSE, lightSpace_.m);
    glUniform3f(glGetUniformLocation(progPbr_, "uCamPos"), camPos_.x, camPos_.y, camPos_.z);
    glUniform3f(glGetUniformLocation(progPbr_, "uSunDir"), sunD.x, sunD.y, sunD.z);
    glUniform3f(glGetUniformLocation(progPbr_, "uSunColor"), env_.sunColor.x, env_.sunColor.y, env_.sunColor.z);
    glUniform3f(glGetUniformLocation(progPbr_, "uSkyTop"), env_.skyTop.x, env_.skyTop.y, env_.skyTop.z);
    glUniform3f(glGetUniformLocation(progPbr_, "uSkyHorizon"), env_.skyHorizon.x, env_.skyHorizon.y, env_.skyHorizon.z);
    glUniform1f(glGetUniformLocation(progPbr_, "uSunsetMix"), env_.sunsetMix);
    glUniform1i(glGetUniformLocation(progPbr_, "uShadowsEnabled"), (shadowRes_ > 0 && texShadow_) ? 1 : 0);

    int numL = std::min<int>(static_cast<int>(env_.pointLights.size()), 6);
    glUniform1i(glGetUniformLocation(progPbr_, "uNumLights"), numL);
    for (int i = 0; i < numL; ++i) {
        char nameBuf[32];
        std::snprintf(nameBuf, sizeof(nameBuf), "uLightPosRad[%d]", i);
        glUniform4f(glGetUniformLocation(progPbr_, nameBuf), env_.pointLights[i].pos.x, env_.pointLights[i].pos.y, env_.pointLights[i].pos.z, env_.pointLights[i].radius);
        std::snprintf(nameBuf, sizeof(nameBuf), "uLightCol[%d]", i);
        glUniform3f(glGetUniformLocation(progPbr_, nameBuf), env_.pointLights[i].color.x, env_.pointLights[i].color.y, env_.pointLights[i].color.z);
    }

    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, texShadow_ ? texShadow_ : texWhite_);
    glUniform1i(glGetUniformLocation(progPbr_, "uShadowTex"), 2);
    glUniform1i(glGetUniformLocation(progPbr_, "uAlbedoTex"), 0);
    glUniform1i(glGetUniformLocation(progPbr_, "uNormRoughTex"), 1);

    GLint uModel = glGetUniformLocation(progPbr_, "uModel");
    GLint uUvScale = glGetUniformLocation(progPbr_, "uUvScale");
    GLint uUvOffset = glGetUniformLocation(progPbr_, "uUvOffset");
    GLint uBaseColor = glGetUniformLocation(progPbr_, "uBaseColor");
    GLint uEmissive = glGetUniformLocation(progPbr_, "uEmissive");
    GLint uMetallic = glGetUniformLocation(progPbr_, "uMetallic");
    GLint uRoughness = glGetUniformLocation(progPbr_, "uRoughness");
    GLint uClearcoat = glGetUniformLocation(progPbr_, "uClearcoat");
    GLint uUseAlbedoTex = glGetUniformLocation(progPbr_, "uUseAlbedoTex");
    GLint uUseNormTex = glGetUniformLocation(progPbr_, "uUseNormTex");
    GLint uAlphaCutout = glGetUniformLocation(progPbr_, "uAlphaCutout");

    auto drawSubmesh = [&](const Submesh& sm, const Vec4& tint, bool tintOverride, float emScale) {
        const Material& m = sm.material;
        if (m.flags & 1u) glDisable(GL_CULL_FACE);
        else { glEnable(GL_CULL_FACE); glCullFace(GL_BACK); }

        Vec4 col = tintOverride ? Vec4{tint.x, tint.y, tint.z, m.baseColor.w * tint.w}
                                : Vec4{m.baseColor.x * tint.x, m.baseColor.y * tint.y, m.baseColor.z * tint.z, m.baseColor.w * tint.w};
        glUniform4f(uBaseColor, col.x, col.y, col.z, col.w);
        glUniform3f(uEmissive, m.emissive.x * emScale, m.emissive.y * emScale, m.emissive.z * emScale);
        glUniform1f(uMetallic, m.metallic);
        glUniform1f(uRoughness, m.roughness);
        glUniform1f(uClearcoat, m.clearcoat);
        glUniform1i(uAlphaCutout, (m.flags & 2u) ? 1 : 0);

        bool hasAlb = (m.textureId != 0 && m.textureId != texWhite_);
        bool hasNorm = (m.normalRoughTexId != 0);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, hasAlb ? m.textureId : texWhite_);
        glUniform1i(uUseAlbedoTex, hasAlb ? 1 : 0);

        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, hasNorm ? m.normalRoughTexId : texFlatNormal_);
        glUniform1i(uUseNormTex, hasNorm ? 1 : 0);

        glBindVertexArray(sm.vao);
        glDrawElements(GL_TRIANGLES, sm.indexCount, GL_UNSIGNED_INT, nullptr);
    };

    // Draw highway chunks
    glUniform2f(uUvScale, 1.0f, 1.0f);
    glUniform2f(uUvOffset, 0.0f, 0.0f);
    for (float cz : roadChunkZs_) {
        Mat4 rm = Mat4::translate({0.0f, 0.0f, cz});
        glUniformMatrix4fv(uModel, 1, GL_FALSE, rm.m);
        for (const auto& sm : roadMesh_.submeshes) drawSubmesh(sm, {1, 1, 1, 1}, false, 1.0f);
        for (const auto& sm : curbLeftMesh_.submeshes) drawSubmesh(sm, {1, 1, 1, 1}, false, 1.0f);
        for (const auto& sm : curbRightMesh_.submeshes) drawSubmesh(sm, {1, 1, 1, 1}, false, 1.0f);
        for (const auto& sm : beachMesh_.submeshes) drawSubmesh(sm, {1, 1, 1, 1}, false, 1.0f);
    }

    // Draw all scene meshes
    for (const auto& dc : drawCalls_) {
        glUniformMatrix4fv(uModel, 1, GL_FALSE, dc.model.m);
        for (size_t i = 0; i < dc.mesh->submeshes.size(); ++i) {
            bool overridePaint = (dc.useTintOverride && i == 0);
            drawSubmesh(dc.mesh->submeshes[i], overridePaint ? dc.tint : Vec4{1, 1, 1, 1}, overridePaint, dc.emissiveScale);
        }
    }

    // 2c) Animated Coastal Ocean
    if (hasOcean_ && !oceanMesh_.submeshes.empty()) {
        glEnable(GL_CULL_FACE);
        glCullFace(GL_BACK);
        glUseProgram(progOcean_);
        Mat4 om = Mat4::translate({0.0f, 0.0f, oceanZ_});
        glUniformMatrix4fv(glGetUniformLocation(progOcean_, "uModel"), 1, GL_FALSE, om.m);
        glUniformMatrix4fv(glGetUniformLocation(progOcean_, "uViewProj"), 1, GL_FALSE, viewProj_.m);
        glUniform3f(glGetUniformLocation(progOcean_, "uCamPos"), camPos_.x, camPos_.y, camPos_.z);
        glUniform3f(glGetUniformLocation(progOcean_, "uSunDir"), sunD.x, sunD.y, sunD.z);
        glUniform3f(glGetUniformLocation(progOcean_, "uSunColor"), env_.sunColor.x, env_.sunColor.y, env_.sunColor.z);
        glUniform3f(glGetUniformLocation(progOcean_, "uSkyTop"), env_.skyTop.x, env_.skyTop.y, env_.skyTop.z);
        glUniform3f(glGetUniformLocation(progOcean_, "uSkyHorizon"), env_.skyHorizon.x, env_.skyHorizon.y, env_.skyHorizon.z);
        glUniform1f(glGetUniformLocation(progOcean_, "uSunsetMix"), env_.sunsetMix);
        glUniform1f(glGetUniformLocation(progOcean_, "uTime"), env_.timeSec);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, oceanMesh_.submeshes[0].material.textureId);
        glUniform1i(glGetUniformLocation(progOcean_, "uWaterNorm"), 0);
        glBindVertexArray(oceanMesh_.submeshes[0].vao);
        glDrawElements(GL_TRIANGLES, oceanMesh_.submeshes[0].indexCount, GL_UNSIGNED_INT, nullptr);
    }

    // 2d) Glowing 3D Particles & Weapon Tracers
    if (particleCountVerts_ > 0) {
        glDisable(GL_CULL_FACE);
        glDepthMask(GL_FALSE);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE);
        glUseProgram(progParticle_);
        glUniformMatrix4fv(glGetUniformLocation(progParticle_, "uViewProj"), 1, GL_FALSE, viewProj_.m);
        glBindVertexArray(particleVao_);
        glDrawArrays(GL_TRIANGLES, 0, particleCountVerts_);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    }

    // 3) Bloom Post-Process
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    int bw = std::max(160, fboW_ / 2);
    int bh = std::max(120, fboH_ / 2);
    float bloomStrength = (quality_ == 0) ? 0.0f : (quality_ == 1 ? 0.45f : 0.65f);

    if (quality_ > 0) {
        glBindFramebuffer(GL_FRAMEBUFFER, fboBloom_[0]);
        glViewport(0, 0, bw, bh);
        glUseProgram(progBloomExtract_);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, texHdrColor_);
        glUniform1i(glGetUniformLocation(progBloomExtract_, "uSceneTex"), 0);
        glBindVertexArray(quadVao_);
        glDrawArrays(GL_TRIANGLES, 0, 6);

        int passes = (quality_ >= 2) ? 2 : 1;
        glUseProgram(progBloomBlur_);
        glUniform1i(glGetUniformLocation(progBloomBlur_, "uTex"), 0);
        GLint uDir = glGetUniformLocation(progBloomBlur_, "uDir");
        for (int p = 0; p < passes; ++p) {
            glBindFramebuffer(GL_FRAMEBUFFER, fboBloom_[1]);
            glBindTexture(GL_TEXTURE_2D, texBloom_[0]);
            glUniform2f(uDir, 1.0f / bw, 0.0f);
            glDrawArrays(GL_TRIANGLES, 0, 6);

            glBindFramebuffer(GL_FRAMEBUFFER, fboBloom_[0]);
            glBindTexture(GL_TEXTURE_2D, texBloom_[1]);
            glUniform2f(uDir, 0.0f, 1.0f / bh);
            glDrawArrays(GL_TRIANGLES, 0, 6);
        }
    }

    // 4) Final ACES Tonemap & Screen Composite
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, viewW_, viewH_);
    glUseProgram(progComposite_);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texHdrColor_);
    glUniform1i(glGetUniformLocation(progComposite_, "uSceneTex"), 0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, texBloom_[0]);
    glUniform1i(glGetUniformLocation(progComposite_, "uBloomTex"), 1);
    glUniform1f(glGetUniformLocation(progComposite_, "uBloomStrength"), bloomStrength);
    glUniform1f(glGetUniformLocation(progComposite_, "uNitroAmount"), env_.nitroAmount);
    glUniform1f(glGetUniformLocation(progComposite_, "uCrashFade"), env_.crashFade);
    glBindVertexArray(quadVao_);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glBindVertexArray(0);
}

// ---------------------------------------------------------------------------
// 2D Batched HUD & Vector / Atlas Rendering
// ---------------------------------------------------------------------------

void Renderer::beginHud() {
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(progHud_);
    glUniform2f(glGetUniformLocation(progHud_, "uScreenSize"), static_cast<float>(viewW_), static_cast<float>(viewH_));
    hudVerts_.clear();
    activeHudTex_ = texWhite_;
}

void Renderer::flushHudBatch() {
    if (hudVerts_.empty()) return;
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, activeHudTex_ ? activeHudTex_ : texWhite_);
    glUniform1i(glGetUniformLocation(progHud_, "uTex"), 0);
    glBindVertexArray(hudVao_);
    glBindBuffer(GL_ARRAY_BUFFER, hudVbo_);

    size_t offset = 0;
    while (offset < hudVerts_.size()) {
        size_t chunk = std::min<size_t>(4096, hudVerts_.size() - offset);
        // Ensure chunk aligns on triangle boundary (multiple of 3)
        if (chunk == 4096) chunk = 4095;
        glBufferSubData(GL_ARRAY_BUFFER, 0, static_cast<GLsizeiptr>(chunk * sizeof(HudVert)), &hudVerts_[offset]);
        glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(chunk));
        offset += chunk;
    }
    hudVerts_.clear();
}

void Renderer::endHud() {
    flushHudBatch();
    glBindVertexArray(0);
    glDisable(GL_BLEND);
}

void Renderer::drawRect(float x, float y, float w, float h, const Vec4& c, float radius) {
    if (activeHudTex_ != texWhite_) {
        flushHudBatch();
        activeHudTex_ = texWhite_;
    }
    float mode = (radius > 0.5f) ? 3.0f : 0.0f;
    HudVert v0{x,     y,     0, 0, c.x, c.y, c.z, c.w, mode, w, h, radius};
    HudVert v1{x + w, y,     1, 0, c.x, c.y, c.z, c.w, mode, w, h, radius};
    HudVert v2{x + w, y + h, 1, 1, c.x, c.y, c.z, c.w, mode, w, h, radius};
    HudVert v3{x,     y + h, 0, 1, c.x, c.y, c.z, c.w, mode, w, h, radius};
    hudVerts_.insert(hudVerts_.end(), {v0, v1, v2, v0, v2, v3});
}

void Renderer::drawRingArc(float cx, float cy, float radius, float thickness, float startDeg, float endDeg, const Vec4& c) {
    if (activeHudTex_ != texWhite_) {
        flushHudBatch();
        activeHudTex_ = texWhite_;
    }
    int segs = std::max(8, static_cast<int>(std::abs(endDeg - startDeg) / 7.5f));
    float rIn = std::max(0.5f, radius - thickness * 0.5f);
    float rOut = radius + thickness * 0.5f;
    for (int i = 0; i < segs; ++i) {
        float a0 = lerp(startDeg, endDeg, static_cast<float>(i) / segs) * kDeg2Rad;
        float a1 = lerp(startDeg, endDeg, static_cast<float>(i + 1) / segs) * kDeg2Rad;
        float c0 = std::cos(a0), s0 = std::sin(a0);
        float c1 = std::cos(a1), s1 = std::sin(a1);
        HudVert p0{cx + c0 * rIn,  cy + s0 * rIn,  0, 0, c.x, c.y, c.z, c.w, 0.0f, 0, 0, 0};
        HudVert p1{cx + c0 * rOut, cy + s0 * rOut, 0, 0, c.x, c.y, c.z, c.w, 0.0f, 0, 0, 0};
        HudVert p2{cx + c1 * rOut, cy + s1 * rOut, 0, 0, c.x, c.y, c.z, c.w, 0.0f, 0, 0, 0};
        HudVert p3{cx + c1 * rIn,  cy + s1 * rIn,  0, 0, c.x, c.y, c.z, c.w, 0.0f, 0, 0, 0};
        hudVerts_.insert(hudVerts_.end(), {p0, p1, p2, p0, p2, p3});
    }
}

void Renderer::drawIcon(int iconIdx, float x, float y, float w, float h, const Vec4& c) {
    GLuint tex = getTexture("ui_icons");
    if (activeHudTex_ != tex) {
        flushHudBatch();
        activeHudTex_ = tex;
    }
    int col = iconIdx % 8;
    int row = iconIdx / 8;
    float u0 = col / 8.0f + 0.002f;
    float v0 = row / 4.0f + 0.004f;
    float u1 = (col + 1) / 8.0f - 0.002f;
    float v1 = (row + 1) / 4.0f - 0.004f;
    HudVert p0{x,     y,     u0, v0, c.x, c.y, c.z, c.w, 2.0f, 0, 0, 0};
    HudVert p1{x + w, y,     u1, v0, c.x, c.y, c.z, c.w, 2.0f, 0, 0, 0};
    HudVert p2{x + w, y + h, u1, v1, c.x, c.y, c.z, c.w, 2.0f, 0, 0, 0};
    HudVert p3{x,     y + h, u0, v1, c.x, c.y, c.z, c.w, 2.0f, 0, 0, 0};
    hudVerts_.insert(hudVerts_.end(), {p0, p1, p2, p0, p2, p3});
}

float Renderer::measureTextWidth(const std::string& text, float fontSizePx) const {
    if (glyphs_.empty()) return static_cast<float>(text.size()) * fontSizePx * 0.55f;
    float w = 0.0f;
    for (unsigned char ch : text) {
        int idx = static_cast<int>(ch) - 32;
        if (idx >= 0 && idx < static_cast<int>(glyphs_.size())) {
            w += glyphs_[idx].advance * fontSizePx;
        }
    }
    return w;
}

void Renderer::drawText(const std::string& text, float x, float y, float fontSizePx, const Vec4& color, int align, bool shadow) {
    if (glyphs_.empty() || text.empty()) return;
    GLuint tex = getTexture("font_atlas");
    if (activeHudTex_ != tex) {
        flushHudBatch();
        activeHudTex_ = tex;
    }

    float totalW = measureTextWidth(text, fontSizePx);
    float startX = x;
    if (align == 1) startX -= totalW * 0.5f;
    else if (align == 2) startX -= totalW;

    auto emitPass = [&](float ox, float oy, const Vec4& col) {
        float cx = startX + ox;
        for (unsigned char ch : text) {
            int idx = static_cast<int>(ch) - 32;
            if (idx < 0 || idx >= static_cast<int>(glyphs_.size())) continue;
            const FontGlyph& g = glyphs_[idx];
            if (ch != ' ') {
                float gx = cx;
                float gy = y + oy + g.yOffset * fontSizePx;
                float gw = g.w * fontSizePx;
                float gh = g.h * fontSizePx;
                HudVert p0{gx,      gy,      g.u0, g.v0, col.x, col.y, col.z, col.w, 1.0f, 0, 0, 0};
                HudVert p1{gx + gw, gy,      g.u1, g.v0, col.x, col.y, col.z, col.w, 1.0f, 0, 0, 0};
                HudVert p2{gx + gw, gy + gh, g.u1, g.v1, col.x, col.y, col.z, col.w, 1.0f, 0, 0, 0};
                HudVert p3{gx,      gy + gh, g.u0, g.v1, col.x, col.y, col.z, col.w, 1.0f, 0, 0, 0};
                hudVerts_.insert(hudVerts_.end(), {p0, p1, p2, p0, p2, p3});
            }
            cx += g.advance * fontSizePx;
        }
    };

    if (shadow) {
        float off = std::max(1.5f, fontSizePx * 0.06f);
        emitPass(off, off, {0.02f, 0.03f, 0.06f, color.w * 0.85f});
    }
    emitPass(0.0f, 0.0f, color);
}

} // namespace vx
