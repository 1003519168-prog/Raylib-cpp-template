// ==================== RAINFOREST RELIC HUNTER: PROCEDURAL EDITION ====================
// Single-file C++ / Raylib 3D Open-World Survival & Parkour RPG
// Custom Procedural Meshes & Textures (NO DrawCube/DrawSphere/DrawCylinder primitives!)
// Huge 360x360 world | Vine Swinging | 8 Guaranteed-Passable Parkour Temples
// Zero external dependencies | No internet | Windows & Android ready
// =====================================================================================

#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"
#define RAYGUI_IMPLEMENTATION
#include "raygui.h"

#include <vector>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <string>

static const float WORLD_HALF   = 180.0f; // 360 x 360 open world
static const float DRAW_DIST    = 85.0f;  // Culling distance for smooth Android FPS
static const int   TOTAL_RELICS = 8;
static const int   TOTAL_IDOLS  = 4;

// Player physics constants (used by both movement loop AND parkour validator)
static const float P_JUMP_VEL   = 11.2f;
static const float P_GRAVITY    = 26.0f;
static const float P_WALK_SPEED = 7.6f;

struct Platform {
    Vector3 center;
    Vector3 size; // full width, height, depth
    Color col;
    bool isWood = false;
    bool isMoving = false;
    Vector3 moveAxis = { 0, 0, 0 };
    float moveAmp = 0.0f;
    float moveSpeed = 1.0f;
    float phase = 0.0f;
};

struct Vine {
    Vector3 anchor;
    float length;
    float angle;
    float angVel;
    Vector3 dir;
};

struct Tree {
    Vector3 pos;
    float trunkH;
    float radius;
    float rotY;
    Color leafCol;
};

struct Berry {
    Vector3 pos;
    bool collected = false;
};

struct Idol {
    Vector3 pos;
    bool collected = false;
};

struct Campfire {
    Vector3 pos;
    bool lit = false;
};

struct Temple {
    Vector3 pos;
    bool relicTaken = false;
    std::string name;
    Vector3 relicPos;
};

struct Jaguar {
    Vector3 pos;
    Vector3 home;
    float yaw = 0.0f;
    float hp = 3.0f;
    float hurtTimer = 0.0f;
    float attackCd = 0.0f;
    bool alive = true;
};

// Procedural Assets
static Texture2D texGrass, texBark, texLeaves, texStone, texWood, texWater;
static Model mdlTerrain, mdlTrunk, mdlCanopy, mdlStoneBlock, mdlWoodDeck;
static Model mdlRelic, mdlIdol, mdlBerryBush, mdlCampStone, mdlFlame;
static Model mdlJaguar, mdlExplorer, mdlWaterSeg, mdlVineBead;

// World containers
static std::vector<Tree>     trees;
static std::vector<Platform> platforms;
static std::vector<Vine>     vines;
static std::vector<Berry>    berries;
static std::vector<Idol>     idols;
static std::vector<Campfire> camps;
static std::vector<Temple>   temples;
static std::vector<Jaguar>   jaguars;

// Player state
static Vector3 playerPos   = { -8.0f, 0.0f, 0.0f };
static Vector3 playerVel   = { 0.0f, 0.0f, 0.0f };
static Vector3 spawnPos    = { -8.0f, 0.0f, 0.0f };
static float playerYaw     = 0.0f;
static bool  isGrounded    = true;
static float coyoteTimer   = 0.0f;
static float fallPeakY     = 0.0f;

// Vine swinging state
static int   attachedVine  = -1;
static float vineCooldown  = 0.0f;

// Camera & combat state
static float camYaw        = 0.6f;
static float camPitch      = 0.42f;
static float swingTimer    = 0.0f;
static float hurtFlash     = 0.0f;
static float dayTime       = 0.15f;

// Survival & progression
static float hp            = 100.0f;
static float hunger        = 100.0f;
static float thirst        = 100.0f;
static float stamina       = 100.0f;
static int   relics        = 0;
static int   idolsFound    = 0;
static bool  gameWon       = false;
static bool  gameOver      = false;
static std::string toastMsg = "Swing vines & climb 8 temples to recover all relics!";
static float toastTimer    = 5.0f;

// Deterministic RNG
static unsigned int rngState = 987654321;
static float Rand01() {
    rngState = rngState * 1664525u + 1013904223u;
    return (float)(rngState & 0x00FFFFFF) / (float)0x01000000;
}
static float RandRange(float a, float b) { return a + (b - a) * Rand01(); }

// Fast hash noise for procedural textures & organic vertex displacement
static float Hash2(int x, int y) {
    unsigned int n = (unsigned int)(x * 374761393 + y * 668265263);
    n = (n ^ (n >> 13)) * 1274126177u;
    return (float)((n ^ (n >> 16)) & 0x00FFFFFF) / (float)0x01000000;
}
static float ValueNoise(float x, float y) {
    int xi = (int)floorf(x), yi = (int)floorf(y);
    float xf = x - xi, yf = y - yi;
    float u = xf * xf * (3.0f - 2.0f * xf);
    float v = yf * yf * (3.0f - 2.0f * yf);
    float a = Hash2(xi, yi), b = Hash2(xi + 1, yi);
    float c = Hash2(xi, yi + 1), d = Hash2(xi + 1, yi + 1);
    return Lerp(Lerp(a, b, u), Lerp(c, d, u), v);
}
static float FBM(float x, float y) {
    return ValueNoise(x, y) * 0.55f + ValueNoise(x * 2.1f, y * 2.1f) * 0.30f + ValueNoise(x * 4.3f, y * 4.3f) * 0.15f;
}

// ==================== PROCEDURAL TEXTURES ====================
static Texture2D MakeGrassTexture() {
    const int S = 128;
    Image img = GenImageColor(S, S, WHITE);
    Color* px = (Color*)img.data;
    for (int y = 0; y < S; y++) {
        for (int x = 0; x < S; x++) {
            float n = FBM(x * 0.08f, y * 0.08f);
            float blade = Hash2(x, y);
            unsigned char r = (unsigned char)Clamp(26 + n * 30 + blade * 10, 0, 255);
            unsigned char g = (unsigned char)Clamp(68 + n * 55 + blade * 18, 0, 255);
            unsigned char b = (unsigned char)Clamp(22 + n * 24 + blade * 8, 0, 255);
            px[y * S + x] = { r, g, b, 255 };
        }
    }
    Texture2D t = LoadTextureFromImage(img);
    UnloadImage(img);
    return t;
}

static Texture2D MakeBarkTexture() {
    const int S = 128;
    Image img = GenImageColor(S, S, WHITE);
    Color* px = (Color*)img.data;
    for (int y = 0; y < S; y++) {
        for (int x = 0; x < S; x++) {
            float ridge = FBM(x * 0.25f, y * 0.05f);
            float moss = FBM(x * 0.07f + 11.0f, y * 0.07f + 5.0f);
            float r = 56 + ridge * 46;
            float g = 38 + ridge * 30;
            float b = 24 + ridge * 18;
            if (moss > 0.62f) { r = Lerp(r, 32, 0.5f); g = Lerp(g, 82, 0.5f); b = Lerp(b, 30, 0.5f); }
            px[y * S + x] = { (unsigned char)r, (unsigned char)g, (unsigned char)b, 255 };
        }
    }
    Texture2D t = LoadTextureFromImage(img);
    UnloadImage(img);
    return t;
}

static Texture2D MakeLeafTexture() {
    const int S = 128;
    Image img = GenImageColor(S, S, WHITE);
    Color* px = (Color*)img.data;
    for (int y = 0; y < S; y++) {
        for (int x = 0; x < S; x++) {
            float n = FBM(x * 0.16f, y * 0.16f);
            unsigned char r = (unsigned char)Clamp(20 + n * 48, 0, 255);
            unsigned char g = (unsigned char)Clamp(68 + n * 95, 0, 255);
            unsigned char b = (unsigned char)Clamp(18 + n * 38, 0, 255);
            px[y * S + x] = { r, g, b, 255 };
        }
    }
    Texture2D t = LoadTextureFromImage(img);
    UnloadImage(img);
    return t;
}

static Texture2D MakeStoneTexture() {
    const int S = 128;
    Image img = GenImageColor(S, S, WHITE);
    Color* px = (Color*)img.data;
    for (int y = 0; y < S; y++) {
        for (int x = 0; x < S; x++) {
            int row = y / 32;
            int ox = (row % 2) * 32;
            bool seam = (y % 32 < 2) || ((x + ox) % 64 < 2);
            float n = FBM(x * 0.12f, y * 0.12f);
            float moss = FBM(x * 0.06f + 4.0f, y * 0.06f + 9.0f);
            float base = seam ? 48.0f : (92.0f + n * 58.0f);
            float r = base + 8.0f, g = base + 6.0f, b = base - 4.0f;
            if (moss > 0.64f) { r = Lerp(r, 48, 0.55f); g = Lerp(g, 92, 0.55f); b = Lerp(b, 42, 0.55f); }
            px[y * S + x] = { (unsigned char)Clamp(r, 0, 255), (unsigned char)Clamp(g, 0, 255), (unsigned char)Clamp(b, 0, 255), 255 };
        }
    }
    Texture2D t = LoadTextureFromImage(img);
    UnloadImage(img);
    return t;
}

static Texture2D MakeWoodTexture() {
    const int S = 128;
    Image img = GenImageColor(S, S, WHITE);
    Color* px = (Color*)img.data;
    for (int y = 0; y < S; y++) {
        for (int x = 0; x < S; x++) {
            bool seam = (y % 26 == 0);
            float grain = FBM(x * 0.06f, y * 0.35f);
            float m = seam ? 0.5f : 1.0f;
            unsigned char r = (unsigned char)Clamp((88 + grain * 58) * m, 0, 255);
            unsigned char g = (unsigned char)Clamp((58 + grain * 42) * m, 0, 255);
            unsigned char b = (unsigned char)Clamp((32 + grain * 24) * m, 0, 255);
            px[y * S + x] = { r, g, b, 255 };
        }
    }
    Texture2D t = LoadTextureFromImage(img);
    UnloadImage(img);
    return t;
}

static Texture2D MakeWaterTexture() {
    const int S = 128;
    Image img = GenImageColor(S, S, WHITE);
    Color* px = (Color*)img.data;
    for (int y = 0; y < S; y++) {
        for (int x = 0; x < S; x++) {
            float rip = FBM(x * 0.14f, y * 0.08f);
            unsigned char r = (unsigned char)Clamp(28 + rip * 40, 0, 255);
            unsigned char g = (unsigned char)Clamp(105 + rip * 78, 0, 255);
            unsigned char b = (unsigned char)Clamp(155 + rip * 85, 0, 255);
            px[y * S + x] = { r, g, b, 255 };
        }
    }
    Texture2D t = LoadTextureFromImage(img);
    UnloadImage(img);
    return t;
}

// ==================== CUSTOM PROCEDURAL MESH BUILDER ====================
struct MeshBuilder {
    std::vector<float> verts;
    std::vector<float> uvs;
    std::vector<float> norms;

    void AddTri(Vector3 a, Vector3 b, Vector3 c, Vector2 ua, Vector2 ub, Vector2 uc) {
        Vector3 ab = Vector3Subtract(b, a);
        Vector3 ac = Vector3Subtract(c, a);
        Vector3 n = Vector3Normalize(Vector3CrossProduct(ab, ac));
        Vector3 pts[3] = { a, b, c };
        Vector2 tcs[3] = { ua, ub, uc };
        for (int i = 0; i < 3; i++) {
            verts.push_back(pts[i].x); verts.push_back(pts[i].y); verts.push_back(pts[i].z);
            uvs.push_back(tcs[i].x);   uvs.push_back(tcs[i].y);
            norms.push_back(n.x);      norms.push_back(n.y);      norms.push_back(n.z);
        }
    }

    void AddQuad(Vector3 a, Vector3 b, Vector3 c, Vector3 d, Vector2 ua, Vector2 ub, Vector2 uc, Vector2 ud) {
        AddTri(a, b, c, ua, ub, uc);
        AddTri(a, c, d, ua, uc, ud);
    }

    // Tapered organic box / limb
    void AddBox(Vector3 center, Vector3 size, float topScale = 1.0f) {
        float hx = size.x * 0.5f, hy = size.y * 0.5f, hz = size.z * 0.5f;
        float tx = hx * topScale, tz = hz * topScale;
        Vector3 b0 = { center.x - hx, center.y - hy, center.z - hz };
        Vector3 b1 = { center.x + hx, center.y - hy, center.z - hz };
        Vector3 b2 = { center.x + hx, center.y - hy, center.z + hz };
        Vector3 b3 = { center.x - hx, center.y - hy, center.z + hz };
        Vector3 t0 = { center.x - tx, center.y + hy, center.z - tz };
        Vector3 t1 = { center.x + tx, center.y + hy, center.z - tz };
        Vector3 t2 = { center.x + tx, center.y + hy, center.z + tz };
        Vector3 t3 = { center.x - tx, center.y + hy, center.z + tz };
        Vector2 u0 = { 0, 0 }, u1 = { 1, 0 }, u2 = { 1, 1 }, u3 = { 0, 1 };
        AddQuad(t3, t2, t1, t0, u0, u1, u2, u3); // top
        AddQuad(b0, b1, b2, b3, u0, u1, u2, u3); // bottom
        AddQuad(b3, b2, t2, t3, u0, u1, u2, u3); // front
        AddQuad(b1, b0, t0, t1, u0, u1, u2, u3); // back
        AddQuad(b0, b3, t3, t0, u0, u1, u2, u3); // left
        AddQuad(b2, b1, t1, t2, u0, u1, u2, u3); // right
    }

    // Displaced low-poly organic blob (for foliage clusters, rocks, flames)
    void AddBlob(Vector3 center, float rx, float ry, float rz, int segs, int rings, float bump) {
        for (int r = 0; r < rings; r++) {
            float v0 = (float)r / rings, v1 = (float)(r + 1) / rings;
            float phi0 = v0 * PI, phi1 = v1 * PI;
            for (int s = 0; s < segs; s++) {
                float u0 = (float)s / segs, u1 = (float)(s + 1) / segs;
                float th0 = u0 * 2.0f * PI, th1 = u1 * 2.0f * PI;
                auto Pt = [&](float th, float phi) {
                    float d = 1.0f + (FBM(th * 1.4f + center.x, phi * 1.4f + center.z) - 0.5f) * bump;
                    return Vector3{
                        center.x + sinf(phi) * cosf(th) * rx * d,
                        center.y + cosf(phi) * ry * d,
                        center.z + sinf(phi) * sinf(th) * rz * d
                    };
                };
                AddQuad(Pt(th0, phi0), Pt(th1, phi0), Pt(th1, phi1), Pt(th0, phi1),
                        { u0, v0 }, { u1, v0 }, { u1, v1 }, { u0, v1 });
            }
        }
    }

    Mesh Build() {
        Mesh m = { 0 };
        m.vertexCount = (int)(verts.size() / 3);
        m.triangleCount = m.vertexCount / 3;
        m.vertices = (float*)MemAlloc(verts.size() * sizeof(float));
        m.texcoords = (float*)MemAlloc(uvs.size() * sizeof(float));
        m.normals = (float*)MemAlloc(norms.size() * sizeof(float));
        memcpy(m.vertices, verts.data(), verts.size() * sizeof(float));
        memcpy(m.texcoords, uvs.data(), uvs.size() * sizeof(float));
        memcpy(m.normals, norms.data(), norms.size() * sizeof(float));
        UploadMesh(&m, false);
        return m;
    }
};

static Model LoadTexturedModel(Mesh mesh, Texture2D tex) {
    Model mdl = LoadModelFromMesh(mesh);
    mdl.materials[0].maps[MATERIAL_MAP_DIFFUSE].texture = tex;
    return mdl;
}

static void InitProceduralAssets() {
    texGrass  = MakeGrassTexture();
    texBark   = MakeBarkTexture();
    texLeaves = MakeLeafTexture();
    texStone  = MakeStoneTexture();
    texWood   = MakeWoodTexture();
    texWater  = MakeWaterTexture();

    // 1. Undulating Rainforest Terrain Mesh
    {
        MeshBuilder mb;
        const int N = 48;
        float step = (WORLD_HALF * 2.1f) / N;
        float start = -WORLD_HALF * 1.05f;
        for (int z = 0; z < N; z++) {
            for (int x = 0; x < N; x++) {
                float x0 = start + x * step, x1 = x0 + step;
                float z0 = start + z * step, z1 = z0 + step;
                auto H = [](float px, float pz) {
                    return (FBM(px * 0.04f, pz * 0.04f) - 0.5f) * 0.28f;
                };
                mb.AddQuad(
                    { x0, H(x0, z1), z1 }, { x1, H(x1, z1), z1 },
                    { x1, H(x1, z0), z0 }, { x0, H(x0, z0), z0 },
                    { 0, 1 }, { 1, 1 }, { 1, 0 }, { 0, 0 }
                );
            }
        }
        mdlTerrain = LoadTexturedModel(mb.Build(), texGrass);
    }

    // 2. Gnarled Tapered Tree Trunk Mesh (unit height 1.0, radius ~1.0)
    {
        MeshBuilder mb;
        const int segs = 10, rings = 5;
        for (int r = 0; r < rings; r++) {
            float y0 = (float)r / rings, y1 = (float)(r + 1) / rings;
            float rad0 = 1.0f - y0 * 0.35f + (r == 0 ? 0.32f : 0.0f); // Flared roots at base
            float rad1 = 1.0f - y1 * 0.35f;
            float bend0 = sinf(y0 * PI) * 0.14f;
            float bend1 = sinf(y1 * PI) * 0.14f;
            for (int s = 0; s < segs; s++) {
                float u0 = (float)s / segs, u1 = (float)(s + 1) / segs;
                float a0 = u0 * 2.0f * PI, a1 = u1 * 2.0f * PI;
                Vector3 p0 = { cosf(a0) * rad0 + bend0, y0, sinf(a0) * rad0 };
                Vector3 p1 = { cosf(a1) * rad0 + bend0, y0, sinf(a1) * rad0 };
                Vector3 p2 = { cosf(a1) * rad1 + bend1, y1, sinf(a1) * rad1 };
                Vector3 p3 = { cosf(a0) * rad1 + bend1, y1, sinf(a0) * rad1 };
                mb.AddQuad(p0, p1, p2, p3, { u0, y0 }, { u1, y0 }, { u1, y1 }, { u0, y1 });
            }
        }
        mdlTrunk = LoadTexturedModel(mb.Build(), texBark);
    }

    // 3. Multi-Cluster Organic Foliage Canopy Mesh
    {
        MeshBuilder mb;
        mb.AddBlob({  0.0f, 0.35f,  0.0f }, 2.6f, 1.55f, 2.5f, 9, 5, 0.45f);
        mb.AddBlob({  1.4f, 0.05f,  0.8f }, 1.7f, 1.15f, 1.6f, 7, 4, 0.42f);
        mb.AddBlob({ -1.3f, 0.10f, -0.7f }, 1.8f, 1.10f, 1.7f, 7, 4, 0.42f);
        mb.AddBlob({  0.2f, 0.95f, -0.4f }, 1.5f, 1.00f, 1.5f, 7, 4, 0.38f);
        mdlCanopy = LoadTexturedModel(mb.Build(), texLeaves);
    }

    // 4. Beveled Carved Temple Stone Block & Wood Deck
    {
        MeshBuilder mb;
        mb.AddBox({ 0, 0, 0 }, { 1.0f, 1.0f, 1.0f }, 0.94f);
        mdlStoneBlock = LoadTexturedModel(mb.Build(), texStone);
    }
    {
        MeshBuilder mb;
        mb.AddBox({ 0, 0, 0 }, { 1.0f, 1.0f, 1.0f }, 0.98f);
        mdlWoodDeck = LoadTexturedModel(mb.Build(), texWood);
    }

    // 5. Octahedral Golden Relic & Secret Idol Meshes
    {
        MeshBuilder mb;
        mb.AddBlob({ 0, 0.0f, 0 }, 0.48f, 0.72f, 0.48f, 6, 4, 0.15f);
        mb.AddBox({ 0, 0, 0 }, { 0.85f, 0.16f, 0.85f }, 1.0f);
        mdlRelic = LoadTexturedModel(mb.Build(), texStone);
    }
    {
        MeshBuilder mb;
        mb.AddBox({ 0, -0.15f, 0 }, { 0.45f, 0.55f, 0.35f }, 0.82f);
        mb.AddBlob({ 0, 0.28f, 0 }, 0.28f, 0.28f, 0.28f, 6, 4, 0.25f);
        mdlIdol = LoadTexturedModel(mb.Build(), texStone);
    }

    // 6. Berry Bush, Campfire Ring, Flame, Water Segment, Vine Handle
    {
        MeshBuilder mb;
        mb.AddBlob({ 0, 0.32f, 0 }, 0.58f, 0.42f, 0.56f, 7, 4, 0.48f);
        mdlBerryBush = LoadTexturedModel(mb.Build(), texLeaves);
    }
    {
        MeshBuilder mb;
        for (int i = 0; i < 7; i++) {
            float a = i * (2.0f * PI / 7.0f);
            mb.AddBlob({ cosf(a) * 0.78f, 0.14f, sinf(a) * 0.78f }, 0.24f, 0.18f, 0.22f, 5, 3, 0.35f);
        }
        mdlCampStone = LoadTexturedModel(mb.Build(), texStone);
    }
    {
        MeshBuilder mb;
        mb.AddBox({ 0, 0.38f, 0 }, { 0.42f, 0.78f, 0.42f }, 0.15f);
        mdlFlame = LoadTexturedModel(mb.Build(), texWater);
    }
    {
        MeshBuilder mb;
        mb.AddQuad({ -4.5f, 0.04f, 2.2f }, { 4.5f, 0.04f, 2.2f },
                   { 4.5f, 0.04f, -2.2f }, { -4.5f, 0.04f, -2.2f },
                   { 0, 1 }, { 1, 1 }, { 1, 0 }, { 0, 0 });
        mdlWaterSeg = LoadTexturedModel(mb.Build(), texWater);
    }
    {
        MeshBuilder mb;
        mb.AddBlob({ 0, 0, 0 }, 0.28f, 0.36f, 0.28f, 6, 4, 0.22f);
        mdlVineBead = LoadTexturedModel(mb.Build(), texLeaves);
    }

    // 7. Articulated Procedural Jaguar Mesh
    {
        MeshBuilder mb;
        mb.AddBox({ 0, 0.62f, 0 }, { 0.56f, 0.48f, 1.32f }, 0.88f);      // Body
        mb.AddBox({ 0, 0.82f, 0.76f }, { 0.44f, 0.40f, 0.46f }, 0.85f);   // Head
        mb.AddBox({ -0.15f, 1.05f, 0.72f }, { 0.10f, 0.14f, 0.10f }, 0.5f); // Ears
        mb.AddBox({  0.15f, 1.05f, 0.72f }, { 0.10f, 0.14f, 0.10f }, 0.5f);
        mb.AddBox({ -0.20f, 0.28f,  0.46f }, { 0.16f, 0.56f, 0.16f }, 0.8f); // Legs
        mb.AddBox({  0.20f, 0.28f,  0.46f }, { 0.16f, 0.56f, 0.16f }, 0.8f);
        mb.AddBox({ -0.20f, 0.28f, -0.46f }, { 0.16f, 0.56f, 0.16f }, 0.8f);
        mb.AddBox({  0.20f, 0.28f, -0.46f }, { 0.16f, 0.56f, 0.16f }, 0.8f);
        mb.AddBox({ 0, 0.72f, -0.88f }, { 0.12f, 0.12f, 0.68f }, 0.5f);   // Tail
        mdlJaguar = LoadTexturedModel(mb.Build(), texWood);
    }

    // 8. Detailed Procedural Explorer Character Mesh
    {
        MeshBuilder mb;
        mb.AddBox({ -0.18f, 0.46f, 0.0f }, { 0.22f, 0.92f, 0.24f }, 0.85f); // Left leg
        mb.AddBox({  0.18f, 0.46f, 0.0f }, { 0.22f, 0.92f, 0.24f }, 0.85f); // Right leg
        mb.AddBox({ 0.0f, 1.24f, 0.0f },   { 0.64f, 0.80f, 0.38f }, 0.92f); // Torso vest
        mb.AddBox({ 0.0f, 1.28f, -0.28f }, { 0.50f, 0.62f, 0.24f }, 0.90f); // Backpack
        mb.AddBox({ -0.42f, 1.26f, 0.0f }, { 0.18f, 0.66f, 0.18f }, 0.85f); // Left arm
        mb.AddBox({  0.42f, 1.26f, 0.0f }, { 0.18f, 0.66f, 0.18f }, 0.85f); // Right arm
        mb.AddBlob({ 0.0f, 1.90f, 0.0f },  0.27f, 0.29f, 0.27f, 8, 5, 0.08f); // Head
        mb.AddBox({ 0.0f, 2.12f, 0.0f },   { 0.92f, 0.07f, 0.92f }, 0.88f); // Hat brim
        mb.AddBox({ 0.0f, 2.28f, 0.0f },   { 0.48f, 0.24f, 0.48f }, 0.72f); // Hat crown
        mdlExplorer = LoadTexturedModel(mb.Build(), texWood);
    }
}

static void UnloadProceduralAssets() {
    UnloadModel(mdlTerrain); UnloadModel(mdlTrunk); UnloadModel(mdlCanopy);
    UnloadModel(mdlStoneBlock); UnloadModel(mdlWoodDeck); UnloadModel(mdlRelic);
    UnloadModel(mdlIdol); UnloadModel(mdlBerryBush); UnloadModel(mdlCampStone);
    UnloadModel(mdlFlame); UnloadModel(mdlJaguar); UnloadModel(mdlExplorer);
    UnloadModel(mdlWaterSeg); UnloadModel(mdlVineBead);
    UnloadTexture(texGrass); UnloadTexture(texBark); UnloadTexture(texLeaves);
    UnloadTexture(texStone); UnloadTexture(texWood); UnloadTexture(texWater);
}

static float RiverCenterX(float z) { return sinf(z * 0.045f) * 24.0f; }
static bool  IsInRiver(float x, float z) { return fabsf(x - RiverCenterX(z)) < 4.5f; }

static Vector3 GetPlatformPos(const Platform& p, float t) {
    if (!p.isMoving) return p.center;
    float s = sinf(t * p.moveSpeed + p.phase) * p.moveAmp;
    return Vector3Add(p.center, Vector3Scale(p.moveAxis, s));
}

static Vector3 GetVineTip(const Vine& v) {
    float horiz = sinf(v.angle) * v.length;
    float vert  = cosf(v.angle) * v.length;
    return { v.anchor.x + v.dir.x * horiz, v.anchor.y - vert, v.anchor.z + v.dir.z * horiz };
}

static void ShowToast(const std::string& msg, float dur = 2.6f) {
    toastMsg = msg;
    toastTimer = dur;
}

static bool IsJumpReachable(const Platform& a, const Platform& b) {
    float aTop = a.center.y + a.size.y * 0.5f;
    float bTop = b.center.y + b.size.y * 0.5f;
    float dy = bTop - aTop;
    float maxH = (P_JUMP_VEL * P_JUMP_VEL) / (2.0f * P_GRAVITY) * 0.78f;
    if (dy > maxH) return false;
    float disc = P_JUMP_VEL * P_JUMP_VEL - 2.0f * P_GRAVITY * dy;
    if (disc <= 0.0f) return false;
    float airTime = (P_JUMP_VEL + sqrtf(disc)) / P_GRAVITY;
    float maxGap = P_WALK_SPEED * airTime * 0.72f;
    float dx = fabsf(b.center.x - a.center.x);
    float dz = fabsf(b.center.z - a.center.z);
    float gapX = fmaxf(0.0f, dx - (a.size.x * 0.5f + b.size.x * 0.5f));
    float gapZ = fmaxf(0.0f, dz - (a.size.z * 0.5f + b.size.z * 0.5f));
    float edgeGap = sqrtf(gapX * gapX + gapZ * gapZ);
    float worstMove = (a.isMoving ? a.moveAmp : 0.0f) + (b.isMoving ? b.moveAmp : 0.0f);
    return (edgeGap + worstMove) <= maxGap;
}

static void AddParkourTemple(const Vector3& base, const std::string& name, int style) {
    platforms.push_back({ { base.x, 0.5f, base.z }, { 14.0f, 1.0f, 14.0f }, { 215, 210, 198, 255 }, false });
    platforms.push_back({ { base.x, 2.0f, base.z }, { 10.0f, 2.0f, 10.0f }, { 230, 224, 210, 255 }, false });

    Platform prev = platforms.back();
    float radius = 7.8f;

    for (int step = 0; step < 6; step++) {
        float ang = (step * 0.85f) + style * 0.7f;
        float dy = RandRange(1.1f, 1.7f);
        Platform p;
        p.size = { 2.8f, 0.7f, 2.8f };
        p.col = (step % 2 == 0) ? Color{ 235, 228, 212, 255 } : Color{ 195, 212, 192, 255 };
        p.center = {
            base.x + cosf(ang) * radius,
            (prev.center.y + prev.size.y * 0.5f) + dy - p.size.y * 0.5f,
            base.z + sinf(ang) * radius
        };
        if (step == 2 || step == 4) {
            p.isMoving = true;
            p.moveAxis = { -sinf(ang), 0.0f, cosf(ang) };
            p.moveAmp = 1.4f;
            p.moveSpeed = 1.2f + (style % 3) * 0.25f;
            p.phase = step * 1.1f;
        }
        while (!IsJumpReachable(prev, p)) {
            Vector3 toPrev = Vector3Subtract(prev.center, p.center);
            toPrev.y = 0.0f;
            if (Vector3Length(toPrev) < 0.5f) break;
            p.center = Vector3Add(p.center, Vector3Scale(Vector3Normalize(toPrev), 0.35f));
            if (p.isMoving) p.moveAmp *= 0.85f;
        }
        platforms.push_back(p);
        prev = p;
    }

    Vector3 vDir = Vector3Normalize({ 1.0f, 0.0f, (style % 2 == 0) ? 0.5f : -0.5f });
    vines.push_back({ { base.x - vDir.x * 11.0f, 10.5f, base.z - vDir.z * 11.0f }, 6.2f, 0.35f, 0.0f, vDir });

    float summitY = (prev.center.y + prev.size.y * 0.5f) + 1.2f;
    Platform summit = { { base.x, summitY, base.z }, { 4.8f, 1.0f, 4.8f }, { 245, 232, 195, 255 }, false };
    while (!IsJumpReachable(prev, summit)) summit.center.y -= 0.15f;
    platforms.push_back(summit);

    temples.push_back({ base, false, name, { base.x, summit.center.y + 2.0f, base.z } });
    camps.push_back({ { base.x + 11.5f, 0.0f, base.z + 11.5f }, false });
    Vector3 jp = { base.x - 10.0f, 0.0f, base.z + 9.0f };
    jaguars.push_back({ jp, jp, 0.0f, 3.0f, 0.0f, 0.0f, true });
}

static void GenerateWorld() {
    rngState = 987654321;
    trees.clear(); platforms.clear(); vines.clear(); berries.clear();
    idols.clear(); camps.clear(); temples.clear(); jaguars.clear();

    playerPos = spawnPos = { -8.0f, 0.2f, 0.0f };
    playerVel = { 0, 0, 0 };
    playerYaw = 0.0f;
    isGrounded = true;
    attachedVine = -1;
    vineCooldown = 0.0f;
    hp = hunger = thirst = stamina = 100.0f;
    relics = idolsFound = 0;
    gameWon = gameOver = false;
    swingTimer = hurtFlash = 0.0f;
    dayTime = 0.15f;
    ShowToast("Explore the jungle! Swing vines (Q) & climb 8 temples.", 5.0f);

    camps.push_back({ { -8.0f, 0.0f, -6.0f }, true });

    for (int z = -120; z <= 120; z += 40) {
        float rx = RiverCenterX((float)z);
        platforms.push_back({ { rx, 0.55f, (float)z }, { 11.5f, 0.35f, 3.8f }, { 235, 220, 200, 255 }, true });
    }

    const char* tNames[8] = {
        "Temple of Dawn", "Jaguar Shrine", "Sun Ziggurat", "Serpent Altar",
        "Canopy Spire", "Moon Sanctuary", "Emerald Vault", "Sky Citadel"
    };
    Vector3 tCoords[8] = {
        { -52, 0, -48 }, {  58, 0, -46 }, {  54, 0,  58 }, { -56, 0,  54 },
        { -125, 0, -110 }, { 130, 0, -105 }, { 122, 0, 125 }, { -120, 0, 120 }
    };
    for (int i = 0; i < 8; i++) AddParkourTemple(tCoords[i], tNames[i], i);

    for (int i = 0; i < 18; i++) {
        float x = -18.0f + sinf(i * 0.9f) * 32.0f;
        float z = -150.0f + i * 17.5f;
        if (IsInRiver(x, z)) x += 10.0f;
        Vector3 dir = Vector3Normalize({ cosf(i * 0.7f), 0.0f, 1.0f });
        vines.push_back({ { x, 11.0f, z }, 6.8f, 0.2f * ((i % 2 == 0) ? 1.0f : -1.0f), 0.0f, dir });
        if (i % 3 == 0) {
            platforms.push_back({ { x, 5.2f, z + 6.5f }, { 4.2f, 0.5f, 4.2f }, { 225, 210, 188, 255 }, true });
            if (idols.size() < TOTAL_IDOLS && (i == 3 || i == 6 || i == 12 || i == 15)) {
                idols.push_back({ { x, 6.6f, z + 6.5f }, false });
            }
        }
    }

    for (int i = 0; i < 420; i++) {
        float x = RandRange(-WORLD_HALF + 4, WORLD_HALF - 4);
        float z = RandRange(-WORLD_HALF + 4, WORLD_HALF - 4);
        if (IsInRiver(x, z)) continue;
        if (Vector2Distance({ x, z }, { playerPos.x, playerPos.z }) < 10.0f) continue;
        bool nearTemple = false;
        for (const auto& t : temples) {
            if (Vector2Distance({ x, z }, { t.pos.x, t.pos.z }) < 15.0f) { nearTemple = true; break; }
        }
        if (nearTemple) continue;
        Color leaves[] = {
            { 195, 235, 195, 255 }, { 220, 250, 210, 255 },
            { 170, 215, 175, 255 }, { 235, 255, 200, 255 }
        };
        trees.push_back({
            { x, 0.0f, z }, RandRange(5.5f, 9.5f), RandRange(0.50f, 0.85f),
            RandRange(0.0f, 360.0f), leaves[(int)(Rand01() * 4) % 4]
        });
    }

    for (int i = 0; i < 120; i++) {
        float x = RandRange(-WORLD_HALF + 5, WORLD_HALF - 5);
        float z = RandRange(-WORLD_HALF + 5, WORLD_HALF - 5);
        if (IsInRiver(x, z)) continue;
        berries.push_back({ { x, 0.0f, z }, false });
    }
}

int main() {
#ifdef __ANDROID__
    InitWindow(0, 0, "Rainforest Relic Hunter");
#else
    SetConfigFlags(FLAG_WINDOW_HIGHDPI | FLAG_VSYNC_HINT);
    InitWindow(1024, 680, "Rainforest Relic Hunter - Procedural Edition");
#endif
    SetTargetFPS(60);
    rlSetClipPlanes(0.5, 160.0);

    InitProceduralAssets();

    GuiSetStyle(DEFAULT, TEXT_SIZE, 18);
    GuiSetStyle(DEFAULT, BASE_COLOR_NORMAL, 0x223026cc);
    GuiSetStyle(DEFAULT, TEXT_COLOR_NORMAL, 0xffffffff);
    GuiSetStyle(DEFAULT, BORDER_COLOR_NORMAL, 0x6ea072ff);

    Camera3D cam = { 0 };
    cam.up = { 0.0f, 1.0f, 0.0f };
    cam.fovy = 52.0f;
    cam.projection = CAMERA_PERSPECTIVE;

    GenerateWorld();

    while (!WindowShouldClose()) {
        float dt = GetFrameTime();
        if (dt > 0.05f) dt = 0.05f;
        float tNow = (float)GetTime();
        int sw = GetScreenWidth();
        int sh = GetScreenHeight();

        dayTime = fmodf(dayTime + dt * 0.005f, 1.0f);
        float sun = 0.5f + 0.5f * sinf(dayTime * 2.0f * PI);
        Color skyCol = {
            (unsigned char)(18 + 68 * sun),
            (unsigned char)(28 + 118 * sun),
            (unsigned char)(38 + 92 * sun),
            255
        };

        float bSz = (sh > sw) ? 66.0f : 54.0f;
        Rectangle btnUp    = { 80, sh - 206.0f, bSz, bSz };
        Rectangle btnDown  = { 80, sh - 78.0f,  bSz, bSz };
        Rectangle btnLeft  = { 15, sh - 142.0f, bSz, bSz };
        Rectangle btnRight = { 145, sh - 142.0f, bSz, bSz };
        Rectangle btnJump  = { sw - 170.0f, sh - 210.0f, 145, 50 };
        Rectangle btnVine  = { sw - 170.0f, sh - 152.0f, 145, 50 };
        Rectangle btnUse   = { sw - 170.0f, sh - 94.0f,  70,  50 };
        Rectangle btnSwing = { sw - 95.0f,  sh - 94.0f,  70,  50 };
        Rectangle btnReset = { sw - 130.0f, 16.0f, 112, 42 };

        Vector2 mPos = GetMousePosition();
        bool mDown = IsMouseButtonDown(MOUSE_BUTTON_LEFT);
        bool onPad = CheckCollisionPointRec(mPos, btnUp) || CheckCollisionPointRec(mPos, btnDown) ||
                     CheckCollisionPointRec(mPos, btnLeft) || CheckCollisionPointRec(mPos, btnRight) ||
                     CheckCollisionPointRec(mPos, btnJump) || CheckCollisionPointRec(mPos, btnVine) ||
                     CheckCollisionPointRec(mPos, btnUse) || CheckCollisionPointRec(mPos, btnSwing) ||
                     CheckCollisionPointRec(mPos, btnReset);

        if (IsMouseButtonDown(MOUSE_BUTTON_RIGHT) || (mDown && !onPad)) {
            Vector2 d = GetMouseDelta();
            camYaw -= d.x * 0.008f;
            camPitch = Clamp(camPitch + d.y * 0.005f, 0.20f, 1.05f);
        }

        if (toastTimer > 0.0f) toastTimer -= dt;
        if (hurtFlash > 0.0f) hurtFlash -= dt;
        if (swingTimer > 0.0f) swingTimer -= dt;
        if (vineCooldown > 0.0f) vineCooldown -= dt;

        bool doJump  = IsKeyPressed(KEY_SPACE) || (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && CheckCollisionPointRec(mPos, btnJump));
        bool doVine  = IsKeyPressed(KEY_Q)     || (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && CheckCollisionPointRec(mPos, btnVine));
        bool doUse   = IsKeyPressed(KEY_E)     || (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && CheckCollisionPointRec(mPos, btnUse));
        bool doSwing = IsKeyPressed(KEY_F)     || (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && CheckCollisionPointRec(mPos, btnSwing));

        for (auto& v : vines) {
            float acc = -(14.0f / v.length) * sinf(v.angle);
            v.angVel += acc * dt;
            v.angVel *= 0.992f;
            v.angle += v.angVel * dt;
        }

        if (!gameOver && !gameWon) {
            float fwd = 0.0f, side = 0.0f;
            if (IsKeyDown(KEY_W) || IsKeyDown(KEY_UP) || (mDown && CheckCollisionPointRec(mPos, btnUp))) fwd += 1.0f;
            if (IsKeyDown(KEY_S) || IsKeyDown(KEY_DOWN) || (mDown && CheckCollisionPointRec(mPos, btnDown))) fwd -= 1.0f;
            if (IsKeyDown(KEY_D) || IsKeyDown(KEY_RIGHT) || (mDown && CheckCollisionPointRec(mPos, btnRight))) side += 1.0f;
            if (IsKeyDown(KEY_A) || IsKeyDown(KEY_LEFT) || (mDown && CheckCollisionPointRec(mPos, btnLeft))) side -= 1.0f;

            if (doVine) {
                if (attachedVine != -1) {
                    Vine& v = vines[attachedVine];
                    float launchSpd = v.angVel * v.length * 1.45f;
                    playerVel.x = v.dir.x * launchSpd;
                    playerVel.z = v.dir.z * launchSpd;
                    playerVel.y = 10.5f;
                    attachedVine = -1;
                    vineCooldown = 0.45f;
                    isGrounded = false;
                    fallPeakY = playerPos.y;
                } else if (vineCooldown <= 0.0f) {
                    for (size_t i = 0; i < vines.size(); i++) {
                        if (Vector3Distance(playerPos, GetVineTip(vines[i])) < 5.2f) {
                            attachedVine = (int)i;
                            vines[i].angVel += (fwd != 0.0f ? fwd : 1.0f) * 1.2f;
                            ShowToast("Swinging! Press Q / VINE or SPACE to launch!", 1.8f);
                            break;
                        }
                    }
                }
            }

            if (attachedVine != -1) {
                Vine& v = vines[attachedVine];
                v.angVel += fwd * 2.8f * dt;
                Vector3 tip = GetVineTip(v);
                playerPos = { tip.x, tip.y - 1.2f, tip.z };
                playerYaw = atan2f(v.dir.x, v.dir.z);
                fallPeakY = playerPos.y;

                if (doJump) {
                    float launchSpd = v.angVel * v.length * 1.55f;
                    playerVel.x = v.dir.x * launchSpd + sinf(-camYaw) * 4.5f;
                    playerVel.z = v.dir.z * launchSpd - cosf(camYaw) * 4.5f;
                    playerVel.y = P_JUMP_VEL;
                    attachedVine = -1;
                    vineCooldown = 0.45f;
                    isGrounded = false;
                }
            } else {
                bool sprinting = (IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT)) && stamina > 5.0f && (fwd != 0 || side != 0);
                float speed = sprinting ? 12.5f : P_WALK_SPEED;

                Vector3 forwardVec = { -sinf(camYaw), 0.0f, -cosf(camYaw) };
                Vector3 rightVec   = {  cosf(camYaw), 0.0f, -sinf(camYaw) };
                Vector3 move = Vector3Add(Vector3Scale(forwardVec, fwd), Vector3Scale(rightVec, side));

                if (Vector3Length(move) > 0.01f) {
                    move = Vector3Normalize(move);
                    playerYaw = atan2f(move.x, move.z);
                    float accel = isGrounded ? 1.0f : 0.45f;
                    playerVel.x = Lerp(playerVel.x, move.x * speed, 10.0f * accel * dt);
                    playerVel.z = Lerp(playerVel.z, move.z * speed, 10.0f * accel * dt);
                } else {
                    float drag = isGrounded ? 12.0f : 2.5f;
                    playerVel.x = Lerp(playerVel.x, 0.0f, drag * dt);
                    playerVel.z = Lerp(playerVel.z, 0.0f, drag * dt);
                }

                if (isGrounded) coyoteTimer = 0.14f;
                else coyoteTimer -= dt;

                if (doJump && coyoteTimer > 0.0f) {
                    playerVel.y = P_JUMP_VEL;
                    isGrounded = false;
                    coyoteTimer = 0.0f;
                    fallPeakY = playerPos.y;
                }

                playerVel.y -= P_GRAVITY * dt;
                Vector3 nextPos = Vector3Add(playerPos, Vector3Scale(playerVel, dt));
                nextPos.x = Clamp(nextPos.x, -WORLD_HALF + 3, WORLD_HALF - 3);
                nextPos.z = Clamp(nextPos.z, -WORLD_HALF + 3, WORLD_HALF - 3);

                for (const auto& tr : trees) {
                    if (nextPos.y < tr.trunkH - 0.5f &&
                        Vector2Distance({ nextPos.x, nextPos.z }, { tr.pos.x, tr.pos.z }) < tr.radius + 0.5f) {
                        nextPos.x = playerPos.x; nextPos.z = playerPos.z; break;
                    }
                }

                float surfaceY = 0.0f;
                for (const auto& p : platforms) {
                    Vector3 pp = GetPlatformPos(p, tNow);
                    float hx = p.size.x * 0.5f + 0.35f, hz = p.size.z * 0.5f + 0.35f;
                    float topY = pp.y + p.size.y * 0.5f;
                    if (fabsf(nextPos.x - pp.x) <= hx && fabsf(nextPos.z - pp.z) <= hz) {
                        if (playerPos.y >= topY - 0.9f && topY > surfaceY) surfaceY = topY;
                    }
                }

                if (nextPos.y > fallPeakY) fallPeakY = nextPos.y;
                if (nextPos.y <= surfaceY && playerVel.y <= 0.0f) {
                    if (!isGrounded) {
                        float fallDist = fallPeakY - surfaceY;
                        if (fallDist > 9.0f) {
                            float dmg = (fallDist - 8.0f) * 6.0f;
                            hp -= dmg; hurtFlash = 0.3f;
                            ShowToast(TextFormat("Hard fall! -%d HP", (int)dmg), 1.8f);
                        }
                    }
                    nextPos.y = surfaceY; playerVel.y = 0.0f; isGrounded = true; fallPeakY = nextPos.y;
                } else isGrounded = false;

                playerPos = nextPos;
                if (sprinting) stamina = Clamp(stamina - dt * 20.0f, 0.0f, 100.0f);
                else stamina = Clamp(stamina + dt * 18.0f, 0.0f, 100.0f);
            }

            hunger = Clamp(hunger - dt * 0.70f, 0.0f, 100.0f);
            thirst = Clamp(thirst - dt * 0.95f, 0.0f, 100.0f);
            if (hunger <= 0.0f || thirst <= 0.0f) hp -= dt * 3.5f;
            else if (hunger > 65.0f && thirst > 65.0f && hp < 100.0f) hp = Clamp(hp + dt * 1.8f, 0.0f, 100.0f);

            for (auto& j : jaguars) {
                if (!j.alive) continue;
                if (j.hurtTimer > 0.0f) j.hurtTimer -= dt;
                if (j.attackCd > 0.0f) j.attackCd -= dt;
                float dist = Vector3Distance(j.pos, playerPos);
                if (dist < 15.0f && dist > 1.9f && playerPos.y < 3.0f) {
                    Vector3 dir = Vector3Normalize(Vector3Subtract({ playerPos.x, 0, playerPos.z }, j.pos));
                    j.pos = Vector3Add(j.pos, Vector3Scale(dir, 4.8f * dt));
                    j.yaw = atan2f(dir.x, dir.z) * RAD2DEG;
                } else if (dist <= 1.9f && playerPos.y < 2.2f && j.attackCd <= 0.0f) {
                    hp -= 12.0f; hurtFlash = 0.35f; j.attackCd = 1.4f;
                    ShowToast("Jaguar attack! Swing machete (F/HIT)!", 2.0f);
                }
            }

            if (hp <= 0.0f) {
                playerPos = spawnPos; playerVel = { 0, 0, 0 }; attachedVine = -1;
                hp = 100.0f; hunger = fmaxf(hunger, 50.0f); thirst = fmaxf(thirst, 50.0f);
                ShowToast("Respawned at campfire checkpoint!", 2.6f);
            }
        }

        float camDist = 14.5f;
        cam.target = { playerPos.x, playerPos.y + 1.8f, playerPos.z };
        cam.position = {
            playerPos.x + sinf(camYaw) * cosf(camPitch) * camDist,
            playerPos.y + 1.8f + sinf(camPitch) * camDist,
            playerPos.z + cosf(camYaw) * cosf(camPitch) * camDist
        };

        BeginDrawing();
        ClearBackground(skyCol);

        BeginMode3D(cam);
            // Undulating Textured Terrain
            DrawModel(mdlTerrain, { 0, 0, 0 }, 1.0f, WHITE);

            // Winding River (procedural water mesh)
            int zStart = (int)Clamp(playerPos.z - DRAW_DIST, -WORLD_HALF, WORLD_HALF);
            int zEnd   = (int)Clamp(playerPos.z + DRAW_DIST, -WORLD_HALF, WORLD_HALF);
            for (int z = (zStart / 4) * 4; z <= zEnd; z += 4) {
                DrawModel(mdlWaterSeg, { RiverCenterX((float)z), 0.0f, (float)z }, 1.0f, { 215, 240, 255, 235 });
            }

            // Carved Stone & Wood Platforms
            for (const auto& p : platforms) {
                Vector3 pp = GetPlatformPos(p, tNow);
                if (Vector3Distance(pp, playerPos) > DRAW_DIST + 12.0f) continue;
                DrawModelEx(p.isWood ? mdlWoodDeck : mdlStoneBlock, pp, { 0, 1, 0 }, 0.0f, p.size, p.col);
            }

            // Swinging Vines (segmented organic beads along rope)
            for (size_t i = 0; i < vines.size(); i++) {
                const auto& v = vines[i];
                if (Vector3Distance(v.anchor, playerPos) > DRAW_DIST) continue;
                Vector3 tip = GetVineTip(v);
                DrawLine3D(v.anchor, tip, { 76, 138, 52, 255 });
                DrawModel(mdlVineBead, tip, (attachedVine == (int)i) ? 1.25f : 1.0f, { 160, 235, 135, 255 });
            }

            // Campfire Stone Rings & Flickering Flame Mesh
            for (const auto& c : camps) {
                if (Vector3Distance(c.pos, playerPos) > DRAW_DIST) continue;
                DrawModel(mdlCampStone, c.pos, 1.0f, { 210, 205, 195, 255 });
                if (c.lit) {
                    float fScale = 0.85f + sinf(tNow * 11.0f) * 0.18f;
                    DrawModelEx(mdlFlame, { c.pos.x, 0.10f, c.pos.z }, { 0, 1, 0 }, tNow * 140.0f,
                                { fScale, fScale * 1.25f, fScale }, { 255, 165, 42, 255 });
                }
            }

            // Temple Golden Relics
            for (const auto& t : temples) {
                if (t.relicTaken) continue;
                float bob = sinf(tNow * 3.0f) * 0.28f;
                Vector3 rp = { t.relicPos.x, t.relicPos.y + bob, t.relicPos.z };
                DrawModelEx(mdlRelic, rp, { 0, 1, 0 }, tNow * 70.0f, { 1.0f, 1.0f, 1.0f }, { 255, 214, 56, 255 });
            }

            // Hidden Ancient Idols
            for (const auto& id : idols) {
                if (id.collected || Vector3Distance(id.pos, playerPos) > DRAW_DIST) continue;
                DrawModelEx(mdlIdol, { id.pos.x, id.pos.y + sinf(tNow * 4.0f) * 0.2f, id.pos.z },
                            { 0, 1, 0 }, tNow * 55.0f, { 1.0f, 1.0f, 1.0f }, { 90, 240, 220, 255 });
            }

            // Berry Bushes
            for (const auto& b : berries) {
                if (b.collected || Vector3Distance(b.pos, playerPos) > DRAW_DIST) continue;
                DrawModel(mdlBerryBush, b.pos, 1.0f, { 185, 235, 175, 255 });
                DrawModel(mdlVineBead, { b.pos.x + 0.15f, 0.45f, b.pos.z - 0.10f }, 0.45f, { 235, 52, 62, 255 });
            }

            // Procedural Rainforest Trees (culled)
            for (const auto& tr : trees) {
                if (Vector3Distance(tr.pos, playerPos) > DRAW_DIST) continue;
                DrawModelEx(mdlTrunk, tr.pos, { 0, 1, 0 }, tr.rotY, { tr.radius, tr.trunkH, tr.radius }, WHITE);
                DrawModelEx(mdlCanopy, { tr.pos.x, tr.trunkH, tr.pos.z }, { 0, 1, 0 }, tr.rotY, { 1.0f, 1.0f, 1.0f }, tr.leafCol);
            }

            // Jaguars
            for (const auto& j : jaguars) {
                if (!j.alive || Vector3Distance(j.pos, playerPos) > DRAW_DIST) continue;
                Color body = (j.hurtTimer > 0.0f) ? RED : Color{ 225, 175, 86, 255 };
                DrawModelEx(mdlJaguar, j.pos, { 0, 1, 0 }, j.yaw, { 1.0f, 1.0f, 1.0f }, body);
            }

            // Explorer Character
            DrawModelEx(mdlExplorer, playerPos, { 0, 1, 0 }, playerYaw * RAD2DEG, { 1.0f, 1.0f, 1.0f }, WHITE);
        EndMode3D();

        if (hurtFlash > 0.0f) DrawRectangle(0, 0, sw, sh, { 220, 30, 30, (unsigned char)(hurtFlash * 200) });

        // HUD
        DrawRectangle(14, 14, 226, 114, { 12, 22, 16, 185 });
        DrawRectangleLines(14, 14, 226, 114, { 110, 160, 114, 200 });
        auto DrawBar = [](int x, int y, const char* lbl, float val, Color c) {
            DrawText(lbl, x, y, 16, WHITE);
            DrawRectangle(x + 58, y + 2, 142, 13, { 30, 36, 32, 255 });
            DrawRectangle(x + 58, y + 2, (int)(142 * Clamp(val / 100.0f, 0.0f, 1.0f)), 13, c);
        };
        DrawBar(24, 24, "HP",   hp,      { 225, 62, 62, 255 });
        DrawBar(24, 46, "FOOD", hunger,  { 235, 152, 52, 255 });
        DrawBar(24, 68, "WATR", thirst,  { 62, 168, 235, 255 });
        DrawBar(24, 90, "STAM", stamina, { 120, 220, 110, 255 });

        DrawText(TextFormat("RELICS: %d/%d  IDOLS: %d/%d", relics, TOTAL_RELICS, idolsFound, TOTAL_IDOLS),
                 sw / 2 - 145, 20, 22, { 255, 215, 70, 255 });

        if (toastTimer > 0.0f && !toastMsg.empty()) {
            int tw = MeasureText(toastMsg.c_str(), 18);
            DrawRectangle((sw - tw) / 2 - 12, 54, tw + 24, 32, { 10, 16, 12, 190 });
            DrawText(toastMsg.c_str(), (sw - tw) / 2, 61, 18, WHITE);
        }

        if (GuiButton(btnReset, "Reset")) GenerateWorld();

        GuiButton(btnUp, "W"); GuiButton(btnDown, "S"); GuiButton(btnLeft, "A"); GuiButton(btnRight, "D");
        GuiButton(btnJump, "JUMP (Space)");
        GuiButton(btnVine, attachedVine != -1 ? "RELEASE (Q)" : "VINE (Q)");
        GuiButton(btnUse, "USE");
        GuiButton(btnSwing, "HIT");

        if (doUse && !gameOver && !gameWon) {
            bool used = false;
            for (auto& t : temples) {
                if (!t.relicTaken && Vector3Distance(playerPos, t.relicPos) < 4.5f) {
                    t.relicTaken = true; relics++; hp = Clamp(hp + 25.0f, 0.0f, 100.0f);
                    ShowToast("Claimed relic: " + t.name + "!", 3.2f);
                    used = true;
                    if (relics >= TOTAL_RELICS) { gameWon = true; ShowToast("VICTORY! All 8 temple relics recovered!", 12.0f); }
                    break;
                }
            }
            if (!used) {
                for (auto& id : idols) {
                    if (!id.collected && Vector3Distance(playerPos, id.pos) < 3.5f) {
                        id.collected = true; idolsFound++; hp = 100.0f; stamina = 100.0f;
                        ShowToast("Found Secret Canopy Idol! (Full HP/Stamina)", 3.0f);
                        used = true; break;
                    }
                }
            }
            if (!used) {
                for (auto& c : camps) {
                    if (Vector3Distance(playerPos, c.pos) < 4.2f) {
                        c.lit = true; spawnPos = { c.pos.x + 2.0f, 0.2f, c.pos.z + 2.0f };
                        hp = 100.0f; stamina = 100.0f;
                        ShowToast("Campfire lit! Checkpoint saved & HP restored.", 2.6f);
                        used = true; break;
                    }
                }
            }
            if (!used) {
                for (auto& b : berries) {
                    if (!b.collected && Vector3Distance(playerPos, b.pos) < 3.0f) {
                        b.collected = true; hunger = Clamp(hunger + 28.0f, 0.0f, 100.0f); hp = Clamp(hp + 8.0f, 0.0f, 100.0f);
                        ShowToast("Ate wild berries (+28 Food)", 2.0f);
                        used = true; break;
                    }
                }
            }
            if (!used && IsInRiver(playerPos.x, playerPos.z)) {
                thirst = 100.0f; ShowToast("Drank fresh river water!", 2.0f);
            }
        }

        if (doSwing && !gameOver && !gameWon && swingTimer <= 0.0f) {
            swingTimer = 0.35f;
            for (auto& j : jaguars) {
                if (j.alive && Vector3Distance(playerPos, j.pos) < 3.8f) {
                    j.hp -= 1.0f; j.hurtTimer = 0.2f;
                    if (j.hp <= 0.0f) {
                        j.alive = false; hunger = Clamp(hunger + 25.0f, 0.0f, 100.0f);
                        ShowToast("Defeated jaguar! (+25 Food)", 2.2f);
                    }
                }
            }
        }

        if (gameWon) {
            DrawRectangle(0, sh / 2 - 55, sw, 110, { 10, 16, 12, 225 });
            const char* big = "EXPEDITION COMPLETE! (8/8 Relics)";
            DrawText(big, (sw - MeasureText(big, 30)) / 2, sh / 2 - 26, 30, GOLD);
            const char* sub = "Tap Reset to start a new expedition";
            DrawText(sub, (sw - MeasureText(sub, 20)) / 2, sh / 2 + 16, 20, LIGHTGRAY);
        }

        EndDrawing();
    }

    UnloadProceduralAssets();
    CloseWindow();
    return 0;
}
