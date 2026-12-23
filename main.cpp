// ==================== RAINFOREST RELIC HUNTER: PARKOUR EDITION ====================
// Single-file C++ / Raylib 3D Open-World Survival & Parkour RPG
// Huge 360x360 world | Vine Swinging | 8 Parkour Temples | Zero External Deps
// ==================================================================================

#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"
#define RAYGUI_IMPLEMENTATION
#include "raygui.h"

#include <vector>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <string>

static const float WORLD_HALF   = 180.0f; // 360 x 360 open world
static const float DRAW_DIST    = 85.0f;  // Culling distance for smooth Android FPS
static const int   TOTAL_RELICS = 8;
static const int   TOTAL_IDOLS  = 4;

struct Platform {
    Vector3 center;
    Vector3 size; // full width, height, depth
    Color col;
    bool isMoving = false;
    Vector3 moveAxis = { 0, 0, 0 };
    float moveAmp = 0.0f;
    float moveSpeed = 1.0f;
    float phase = 0.0f;
};

struct Vine {
    Vector3 anchor; // Top attachment point on tree branch / arch
    float length;
    float angle;    // Current swing angle (radians)
    float angVel;
    Vector3 dir;    // Horizontal swing direction (normalized XZ)
};

struct Tree {
    Vector3 pos;
    float trunkH;
    float radius;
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
    float hp = 3.0f;
    float hurtTimer = 0.0f;
    float attackCd = 0.0f;
    bool alive = true;
};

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
    return {
        v.anchor.x + v.dir.x * horiz,
        v.anchor.y - vert,
        v.anchor.z + v.dir.z * horiz
    };
}

static void ShowToast(const std::string& msg, float dur = 2.6f) {
    toastMsg = msg;
    toastTimer = dur;
}

static void AddParkourTemple(const Vector3& base, const std::string& name, int style) {
    // Ground foundation
    platforms.push_back({ { base.x, 0.5f, base.z }, { 14.0f, 1.0f, 14.0f }, { 108, 104, 94, 255 } });
    // Second tier
    platforms.push_back({ { base.x, 2.0f, base.z }, { 10.0f, 2.0f, 10.0f }, { 124, 120, 108, 255 } });

    // Spiral / Pillar Parkour Ascent up to the Relic Summit (y = ~12-14)
    float curY = 3.6f;
    float radius = 7.8f;
    for (int step = 0; step < 6; step++) {
        float ang = (step * 0.85f) + style * 0.7f;
        Vector3 sp = { base.x + cosf(ang) * radius, curY, base.z + sinf(ang) * radius };
        Platform p;
        p.center = sp;
        p.size = { 2.8f, 0.7f, 2.8f };
        p.col = (step % 2 == 0) ? Color{ 148, 142, 122, 255 } : Color{ 118, 134, 112, 255 };
        if (step == 2 || step == 4) {
            p.isMoving = true;
            p.moveAxis = { -sinf(ang), 0.0f, cosf(ang) };
            p.moveAmp = 1.6f;
            p.moveSpeed = 1.2f + (style % 3) * 0.25f;
            p.phase = step * 1.1f;
        }
        platforms.push_back(p);
        curY += 1.75f;
    }

    // Add a temple-entry swinging vine
    Vector3 vDir = Vector3Normalize({ 1.0f, 0.0f, (style % 2 == 0) ? 0.5f : -0.5f });
    vines.push_back({ { base.x - vDir.x * 11.0f, 10.5f, base.z - vDir.z * 11.0f }, 6.2f, 0.35f, 0.0f, vDir });

    // Summit platform holding the Golden Relic
    float summitY = curY + 0.6f;
    platforms.push_back({ { base.x, summitY, base.z }, { 4.8f, 1.0f, 4.8f }, { 166, 154, 118, 255 } });

    Temple t;
    t.pos = base;
    t.relicTaken = false;
    t.name = name;
    t.relicPos = { base.x, summitY + 2.0f, base.z };
    temples.push_back(t);

    // Campfire checkpoint near temple entrance
    camps.push_back({ { base.x + 11.5f, 0.0f, base.z + 11.5f }, false });

    // Guarding jaguar
    Vector3 jp = { base.x - 10.0f, 0.0f, base.z + 9.0f };
    jaguars.push_back({ jp, jp, 3.0f, 0.0f, 0.0f, true });
}

static void GenerateWorld() {
    rngState = 987654321;
    trees.clear();
    platforms.clear();
    vines.clear();
    berries.clear();
    idols.clear();
    camps.clear();
    temples.clear();
    jaguars.clear();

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

    // Starting safe campfire
    camps.push_back({ { -8.0f, 0.0f, -6.0f }, true });

    // Rope bridges across the winding river
    for (int z = -120; z <= 120; z += 40) {
        float rx = RiverCenterX((float)z);
        platforms.push_back({ { rx, 0.55f, (float)z }, { 11.5f, 0.35f, 3.8f }, { 126, 86, 48, 255 } });
    }

    // 8 Giant Parkour Temples spread across the 360x360 rainforest
    const char* tNames[8] = {
        "Temple of Dawn", "Jaguar Shrine", "Sun Ziggurat", "Serpent Altar",
        "Canopy Spire", "Moon Sanctuary", "Emerald Vault", "Sky Citadel"
    };
    Vector3 tCoords[8] = {
        { -52, 0, -48 }, {  58, 0, -46 }, {  54, 0,  58 }, { -56, 0,  54 },
        { -125, 0, -110 }, { 130, 0, -105 }, { 122, 0, 125 }, { -120, 0, 120 }
    };
    for (int i = 0; i < 8; i++) AddParkourTemple(tCoords[i], tNames[i], i);

    // Vine-swinging canopy highway heading north & south from spawn
    for (int i = 0; i < 18; i++) {
        float x = -18.0f + sinf(i * 0.9f) * 32.0f;
        float z = -150.0f + i * 17.5f;
        if (IsInRiver(x, z)) x += 10.0f;
        Vector3 dir = Vector3Normalize({ cosf(i * 0.7f), 0.0f, 1.0f });
        vines.push_back({ { x, 11.0f, z }, 6.8f, 0.2f * ((i % 2 == 0) ? 1.0f : -1.0f), 0.0f, dir });

        // Treehouse platform every 3rd vine
        if (i % 3 == 0) {
            platforms.push_back({ { x, 5.2f, z + 6.5f }, { 4.2f, 0.5f, 4.2f }, { 118, 82, 46, 255 } });
            if (idols.size() < TOTAL_IDOLS && (i == 3 || i == 6 || i == 12 || i == 15)) {
                idols.push_back({ { x, 6.6f, z + 6.5f }, false });
            }
        }
    }

    // Dense rainforest trees (avoiding spawn, river, and temple clearings)
    for (int i = 0; i < 420; i++) {
        float x = RandRange(-WORLD_HALF + 4, WORLD_HALF - 4);
        float z = RandRange(-WORLD_HALF + 4, WORLD_HALF - 4);
        if (IsInRiver(x, z)) continue;
        if (Vector2Distance({ x, z }, { playerPos.x, playerPos.z }) < 10.0f) continue;

        bool nearTemple = false;
        for (const auto& t : temples) {
            if (Vector2Distance({ x, z }, { t.pos.x, t.pos.z }) < 15.0f) {
                nearTemple = true;
                break;
            }
        }
        if (nearTemple) continue;

        Color leaves[] = {
            { 28, 92, 36, 255 }, { 36, 112, 42, 255 },
            { 22, 74, 30, 255 }, { 48, 128, 44, 255 }
        };
        trees.push_back({
            { x, 0.0f, z },
            RandRange(5.5f, 9.5f),
            RandRange(0.50f, 0.85f),
            leaves[(int)(Rand01() * 4) % 4]
        });
    }

    // Plenty of wild berry bushes across the giant map
    for (int i = 0; i < 120; i++) {
        float x = RandRange(-WORLD_HALF + 5, WORLD_HALF - 5);
        float z = RandRange(-WORLD_HALF + 5, WORLD_HALF - 5);
        if (IsInRiver(x, z)) continue;
        berries.push_back({ { x, 0.0f, z }, false });
    }
}

static void DrawExplorer(Vector3 pos, float yaw, float swing, bool onVine) {
    if (isGrounded)
        DrawCylinder({ pos.x, pos.y + 0.04f, pos.z }, 0.55f, 0.55f, 0.02f, 10, { 15, 30, 15, 110 });

    rlPushMatrix();
    rlTranslatef(pos.x, pos.y, pos.z);
    rlRotatef(yaw * RAD2DEG, 0, 1, 0);

    // Legs
    DrawCube({ -0.18f, 0.45f, 0.0f }, 0.22f, 0.90f, 0.22f, { 72, 54, 38, 255 });
    DrawCube({  0.18f, 0.45f, 0.0f }, 0.22f, 0.90f, 0.22f, { 72, 54, 38, 255 });
    // Torso
    DrawCube({ 0.0f, 1.25f, 0.0f }, 0.62f, 0.80f, 0.36f, { 184, 152, 98, 255 });
    // Backpack
    DrawCube({ 0.0f, 1.28f, -0.26f }, 0.48f, 0.62f, 0.22f, { 112, 74, 42, 255 });
    // Head & Hat
    DrawSphere({ 0.0f, 1.92f, 0.0f }, 0.28f, { 228, 190, 152, 255 });
    DrawCylinder({ 0.0f, 2.12f, 0.0f }, 0.52f, 0.48f, 0.08f, 12, { 136, 98, 56, 255 });
    DrawCylinder({ 0.0f, 2.26f, 0.0f }, 0.30f, 0.26f, 0.22f, 12, { 120, 84, 46, 255 });

    // Raised vine-grab arm
    if (onVine) {
        DrawCube({ -0.38f, 1.85f, 0.1f }, 0.18f, 0.85f, 0.18f, { 184, 152, 98, 255 });
    }

    // Machete arm
    rlPushMatrix();
    rlTranslatef(0.42f, 1.38f, 0.15f);
    if (swing > 0.0f) {
        rlRotatef(sinf(swing * 18.0f) * 75.0f, 0, 1, 0);
        rlRotatef(45.0f, 1, 0, 0);
    }
    DrawCube({ 0.0f, 0.0f, 0.52f }, 0.08f, 0.14f, 0.95f, { 210, 218, 224, 255 });
    DrawCube({ 0.0f, 0.0f, 0.05f }, 0.12f, 0.16f, 0.24f, { 68, 44, 28, 255 });
    rlPopMatrix();

    rlPopMatrix();
}

int main() {
#ifdef __ANDROID__
    InitWindow(0, 0, "Rainforest Relic Hunter");
#else
    SetConfigFlags(FLAG_WINDOW_HIGHDPI | FLAG_VSYNC_HINT);
    InitWindow(1024, 680, "Rainforest Relic Hunter - Parkour Edition");
#endif
    SetTargetFPS(60);
    rlSetClipPlanes(0.5, 160.0);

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

        // Day/Night cycle (~3 min)
        dayTime = fmodf(dayTime + dt * 0.005f, 1.0f);
        float sun = 0.5f + 0.5f * sinf(dayTime * 2.0f * PI);
        Color skyCol = {
            (unsigned char)(18 + 68 * sun),
            (unsigned char)(28 + 118 * sun),
            (unsigned char)(38 + 92 * sun),
            255
        };

        // Touch / HUD controls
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

        // Update pendulum vines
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

            // VINE GRAB / RELEASE
            if (doVine) {
                if (attachedVine != -1) {
                    // Launch off the vine!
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
                        Vector3 tip = GetVineTip(vines[i]);
                        if (Vector3Distance(playerPos, tip) < 5.2f) {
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
                // Pump the swing with forward/back input
                v.angVel += fwd * 2.8f * dt;
                Vector3 tip = GetVineTip(v);
                playerPos = { tip.x, tip.y - 1.2f, tip.z };
                playerYaw = atan2f(v.dir.x, v.dir.z);
                fallPeakY = playerPos.y;

                if (doJump) {
                    float launchSpd = v.angVel * v.length * 1.55f;
                    playerVel.x = v.dir.x * launchSpd + sinf(-camYaw) * 4.5f;
                    playerVel.z = v.dir.z * launchSpd - cosf(camYaw) * 4.5f;
                    playerVel.y = 11.2f;
                    attachedVine = -1;
                    vineCooldown = 0.45f;
                    isGrounded = false;
                }
            } else {
                // Normal grounded / parkour movement
                bool sprinting = (IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT)) && stamina > 5.0f && (fwd != 0 || side != 0);
                float speed = sprinting ? 12.5f : 7.6f;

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

                // Coyote-time jump
                if (isGrounded) coyoteTimer = 0.14f;
                else coyoteTimer -= dt;

                if (doJump && coyoteTimer > 0.0f) {
                    playerVel.y = 11.2f;
                    isGrounded = false;
                    coyoteTimer = 0.0f;
                    fallPeakY = playerPos.y;
                }

                // Gravity
                playerVel.y -= 26.0f * dt;
                Vector3 nextPos = Vector3Add(playerPos, Vector3Scale(playerVel, dt));
                nextPos.x = Clamp(nextPos.x, -WORLD_HALF + 3, WORLD_HALF - 3);
                nextPos.z = Clamp(nextPos.z, -WORLD_HALF + 3, WORLD_HALF - 3);

                // Tree trunk collision (only when near ground/trunk height)
                for (const auto& tr : trees) {
                    if (nextPos.y < tr.trunkH - 0.5f &&
                        Vector2Distance({ nextPos.x, nextPos.z }, { tr.pos.x, tr.pos.z }) < tr.radius + 0.5f) {
                        nextPos.x = playerPos.x;
                        nextPos.z = playerPos.z;
                        break;
                    }
                }

                // Find highest walkable surface under player (ground = 0.0f or platforms)
                float surfaceY = 0.0f;
                for (const auto& p : platforms) {
                    Vector3 pp = GetPlatformPos(p, tNow);
                    float hx = p.size.x * 0.5f + 0.35f;
                    float hz = p.size.z * 0.5f + 0.35f;
                    float topY = pp.y + p.size.y * 0.5f;
                    if (fabsf(nextPos.x - pp.x) <= hx && fabsf(nextPos.z - pp.z) <= hz) {
                        if (playerPos.y >= topY - 0.9f && topY > surfaceY) {
                            surfaceY = topY;
                        }
                    }
                }

                if (nextPos.y > fallPeakY) fallPeakY = nextPos.y;

                if (nextPos.y <= surfaceY && playerVel.y <= 0.0f) {
                    if (!isGrounded) {
                        float fallDist = fallPeakY - surfaceY;
                        if (fallDist > 9.0f) {
                            float dmg = (fallDist - 8.0f) * 6.0f;
                            hp -= dmg;
                            hurtFlash = 0.3f;
                            ShowToast(TextFormat("Hard fall! -%d HP", (int)dmg), 1.8f);
                        }
                    }
                    nextPos.y = surfaceY;
                    playerVel.y = 0.0f;
                    isGrounded = true;
                    fallPeakY = nextPos.y;
                } else {
                    isGrounded = false;
                }

                playerPos = nextPos;
                if (sprinting) stamina = Clamp(stamina - dt * 20.0f, 0.0f, 100.0f);
                else stamina = Clamp(stamina + dt * 18.0f, 0.0f, 100.0f);
            }

            // Survival stats drain
            hunger = Clamp(hunger - dt * 0.70f, 0.0f, 100.0f);
            thirst = Clamp(thirst - dt * 0.95f, 0.0f, 100.0f);
            if (hunger <= 0.0f || thirst <= 0.0f) hp -= dt * 3.5f;
            else if (hunger > 65.0f && thirst > 65.0f && hp < 100.0f) hp = Clamp(hp + dt * 1.8f, 0.0f, 100.0f);

            // Jaguars AI
            for (auto& j : jaguars) {
                if (!j.alive) continue;
                if (j.hurtTimer > 0.0f) j.hurtTimer -= dt;
                if (j.attackCd > 0.0f) j.attackCd -= dt;
                float dist = Vector3Distance(j.pos, playerPos);
                if (dist < 15.0f && dist > 1.9f && playerPos.y < 3.0f) {
                    Vector3 dir = Vector3Normalize(Vector3Subtract({ playerPos.x, 0, playerPos.z }, j.pos));
                    j.pos = Vector3Add(j.pos, Vector3Scale(dir, 4.8f * dt));
                } else if (dist <= 1.9f && playerPos.y < 2.2f && j.attackCd <= 0.0f) {
                    hp -= 12.0f;
                    hurtFlash = 0.35f;
                    j.attackCd = 1.4f;
                    ShowToast("Jaguar attack! Swing machete (F/HIT)!", 2.0f);
                }
            }

            if (hp <= 0.0f) {
                // Respawn at last campfire checkpoint
                playerPos = spawnPos;
                playerVel = { 0, 0, 0 };
                attachedVine = -1;
                hp = 100.0f;
                hunger = fmaxf(hunger, 50.0f);
                thirst = fmaxf(thirst, 50.0f);
                ShowToast("Respawned at campfire checkpoint!", 2.6f);
            }
        }

        // Camera follow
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
            // Ground
            DrawCube({ 0.0f, -0.50f, 0.0f }, WORLD_HALF * 2.1f, 1.0f, WORLD_HALF * 2.1f, { 40, 80, 36, 255 });

            // River (culled to player Z range)
            int zStart = (int)Clamp(playerPos.z - DRAW_DIST, -WORLD_HALF, WORLD_HALF);
            int zEnd   = (int)Clamp(playerPos.z + DRAW_DIST, -WORLD_HALF, WORLD_HALF);
            for (int z = (zStart / 4) * 4; z <= zEnd; z += 4) {
                float rx = RiverCenterX((float)z);
                DrawCube({ rx, 0.03f, (float)z }, 9.0f, 0.06f, 4.4f, { 42, 132, 188, 255 });
            }

            // Platforms (temples, moving steps, bridges, treehouses)
            for (const auto& p : platforms) {
                Vector3 pp = GetPlatformPos(p, tNow);
                if (Vector3Distance(pp, playerPos) > DRAW_DIST + 12.0f) continue;
                DrawCube(pp, p.size.x, p.size.y, p.size.z, p.col);
                DrawCubeWires(pp, p.size.x, p.size.y, p.size.z, { 40, 38, 32, 120 });
            }

            // Swinging Vines
            for (size_t i = 0; i < vines.size(); i++) {
                const auto& v = vines[i];
                if (Vector3Distance(v.anchor, playerPos) > DRAW_DIST) continue;
                Vector3 tip = GetVineTip(v);
                DrawLine3D(v.anchor, tip, { 76, 138, 52, 255 });
                DrawSphere(tip, (attachedVine == (int)i) ? 0.34f : 0.28f, { 112, 212, 72, 255 });
            }

            // Campfires
            for (const auto& c : camps) {
                if (Vector3Distance(c.pos, playerPos) > DRAW_DIST) continue;
                DrawCylinder({ c.pos.x, 0.12f, c.pos.z }, 0.8f, 0.9f, 0.24f, 8, { 88, 86, 80, 255 });
                if (c.lit) {
                    float f = 0.35f + sinf(tNow * 10.0f) * 0.08f;
                    DrawSphere({ c.pos.x, 0.48f, c.pos.z }, f, { 255, 148, 42, 255 });
                }
            }

            // Temples' golden relics & beacons (always draw beacon so players can navigate!)
            for (const auto& t : temples) {
                if (t.relicTaken) continue;
                float bob = sinf(tNow * 3.0f) * 0.28f;
                Vector3 rp = { t.relicPos.x, t.relicPos.y + bob, t.relicPos.z };
                DrawSphere(rp, 0.56f, { 255, 214, 56, 255 });
                DrawCylinder({ t.pos.x, 22.0f, t.pos.z }, 0.35f, 1.0f, 40.0f, 8, { 255, 225, 95, 50 });
            }

            // Hidden Ancient Idols
            for (const auto& id : idols) {
                if (id.collected || Vector3Distance(id.pos, playerPos) > DRAW_DIST) continue;
                DrawSphere({ id.pos.x, id.pos.y + sinf(tNow * 4.0f) * 0.2f, id.pos.z }, 0.38f, { 90, 240, 220, 255 });
            }

            // Berries (culled)
            for (const auto& b : berries) {
                if (b.collected || Vector3Distance(b.pos, playerPos) > DRAW_DIST) continue;
                DrawCylinder({ b.pos.x, 0.25f, b.pos.z }, 0.35f, 0.42f, 0.45f, 6, { 28, 86, 32, 255 });
                DrawSphere({ b.pos.x, 0.52f, b.pos.z }, 0.14f, { 225, 42, 58, 255 });
            }

            // Rainforest Trees (culled for high FPS)
            for (const auto& tr : trees) {
                if (Vector3Distance(tr.pos, playerPos) > DRAW_DIST) continue;
                DrawCylinder({ tr.pos.x, tr.trunkH * 0.5f, tr.pos.z }, tr.radius * 0.8f, tr.radius, tr.trunkH, 6, { 92, 64, 42, 255 });
                DrawSphere({ tr.pos.x, tr.trunkH + 0.8f, tr.pos.z }, 2.6f, tr.leafCol);
            }

            // Jaguars
            for (const auto& j : jaguars) {
                if (!j.alive || Vector3Distance(j.pos, playerPos) > DRAW_DIST) continue;
                Color body = (j.hurtTimer > 0.0f) ? RED : Color{ 204, 152, 62, 255 };
                DrawCube({ j.pos.x, 0.55f, j.pos.z }, 0.65f, 0.55f, 1.35f, body);
                DrawCube({ j.pos.x, 0.82f, j.pos.z + 0.65f }, 0.48f, 0.42f, 0.48f, body);
            }

            DrawExplorer(playerPos, playerYaw, swingTimer, attachedVine != -1);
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

        // On-screen controls
        GuiButton(btnUp, "W"); GuiButton(btnDown, "S"); GuiButton(btnLeft, "A"); GuiButton(btnRight, "D");
        GuiButton(btnJump, "JUMP (Space)");
        GuiButton(btnVine, attachedVine != -1 ? "RELEASE (Q)" : "VINE (Q)");
        GuiButton(btnUse, "USE");
        GuiButton(btnSwing, "HIT");

        // Interact logic
        if (doUse && !gameOver && !gameWon) {
            bool used = false;
            for (auto& t : temples) {
                if (!t.relicTaken && Vector3Distance(playerPos, t.relicPos) < 4.5f) {
                    t.relicTaken = true;
                    relics++;
                    hp = Clamp(hp + 25.0f, 0.0f, 100.0f);
                    ShowToast("Claimed relic: " + t.name + "!", 3.2f);
                    used = true;
                    if (relics >= TOTAL_RELICS) {
                        gameWon = true;
                        ShowToast("VICTORY! All 8 temple relics recovered!", 12.0f);
                    }
                    break;
                }
            }
            if (!used) {
                for (auto& id : idols) {
                    if (!id.collected && Vector3Distance(playerPos, id.pos) < 3.5f) {
                        id.collected = true;
                        idolsFound++;
                        hp = 100.0f; stamina = 100.0f;
                        ShowToast("Found Secret Canopy Idol! (Full HP/Stamina)", 3.0f);
                        used = true;
                        break;
                    }
                }
            }
            if (!used) {
                for (auto& c : camps) {
                    if (Vector3Distance(playerPos, c.pos) < 4.2f) {
                        c.lit = true;
                        spawnPos = { c.pos.x + 2.0f, 0.2f, c.pos.z + 2.0f };
                        hp = 100.0f; stamina = 100.0f;
                        ShowToast("Campfire lit! Checkpoint saved & HP restored.", 2.6f);
                        used = true;
                        break;
                    }
                }
            }
            if (!used) {
                for (auto& b : berries) {
                    if (!b.collected && Vector3Distance(playerPos, b.pos) < 3.0f) {
                        b.collected = true;
                        hunger = Clamp(hunger + 28.0f, 0.0f, 100.0f);
                        hp = Clamp(hp + 8.0f, 0.0f, 100.0f);
                        ShowToast("Ate wild berries (+28 Food)", 2.0f);
                        used = true;
                        break;
                    }
                }
            }
            if (!used && IsInRiver(playerPos.x, playerPos.z)) {
                thirst = 100.0f;
                ShowToast("Drank fresh river water!", 2.0f);
                used = true;
            }
        }

        // Machete swing
        if (doSwing && !gameOver && !gameWon && swingTimer <= 0.0f) {
            swingTimer = 0.35f;
            for (auto& j : jaguars) {
                if (j.alive && Vector3Distance(playerPos, j.pos) < 3.8f) {
                    j.hp -= 1.0f;
                    j.hurtTimer = 0.2f;
                    if (j.hp <= 0.0f) {
                        j.alive = false;
                        hunger = Clamp(hunger + 25.0f, 0.0f, 100.0f);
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

    CloseWindow();
    return 0;
}
