// ==================== CONFIG ====================
static const char* GROQ_API_KEY = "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";
// ================================================

#include "raylib.h"
#include "raymath.h"
#define RAYGUI_IMPLEMENTATION
#include "raygui.h"

#include <string>
#include <vector>
#include <cstdlib>
#include <cmath>
#include <cctype>
#include <algorithm>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winhttp.h>
#endif

// Pieces: >0 White, <0 Black. 1=P, 2=N, 3=B, 4=R, 5=Q, 6=K
static int board[8][8];
static int selR = -1, selC = -1;
static bool whiteTurn = true;
static bool gameOver = false;
static std::string statusText = "White to move";
static std::string lastMoveText = "";

static void ResetBoard() {
    const int back[8] = {4, 2, 3, 5, 6, 3, 2, 4};
    for (int r = 0; r < 8; r++)
        for (int c = 0; c < 8; c++)
            board[r][c] = 0;
    for (int c = 0; c < 8; c++) {
        board[0][c] = -back[c];
        board[1][c] = -1;
        board[6][c] = 1;
        board[7][c] = back[c];
    }
    selR = selC = -1;
    whiteTurn = true;
    gameOver = false;
    statusText = "White to move";
    lastMoveText = "";
}

static char PieceChar(int p) {
    int a = abs(p);
    const char* s = ".PNBRQK";
    char ch = (a >= 1 && a <= 6) ? s[a] : '.';
    return p < 0 ? (char)tolower(ch) : ch;
}

static std::string BoardToFEN() {
    std::string fen;
    for (int r = 0; r < 8; r++) {
        int empty = 0;
        for (int c = 0; c < 8; c++) {
            if (board[r][c] == 0) empty++;
            else {
                if (empty) { fen += (char)('0' + empty); empty = 0; }
                fen += PieceChar(board[r][c]);
            }
        }
        if (empty) fen += (char)('0' + empty);
        if (r < 7) fen += '/';
    }
    fen += whiteTurn ? " w - - 0 1" : " b - - 0 1";
    return fen;
}

static bool IsPathClear(int r1, int c1, int r2, int c2) {
    int dr = (r2 > r1) - (r2 < r1);
    int dc = (c2 > c1) - (c2 < c1);
    int r = r1 + dr, c = c1 + dc;
    while (r != r2 || c != c2) {
        if (board[r][c] != 0) return false;
        r += dr; c += dc;
    }
    return true;
}

static bool IsValidMove(int r1, int c1, int r2, int c2) {
    if (r2 < 0 || r2 > 7 || c2 < 0 || c2 > 7) return false;
    if (r1 == r2 && c1 == c2) return false;
    int p = board[r1][c1], t = board[r2][c2];
    if (p == 0) return false;
    if (t != 0 && ((p > 0) == (t > 0))) return false;

    int dr = r2 - r1, dc = c2 - c1;
    int adr = abs(dr), adc = abs(dc);
    int a = abs(p);

    if (a == 1) { // Pawn
        int dir = (p > 0) ? -1 : 1;
        int startRow = (p > 0) ? 6 : 1;
        if (dc == 0 && t == 0) {
            if (dr == dir) return true;
            if (r1 == startRow && dr == 2 * dir && board[r1 + dir][c1] == 0) return true;
        }
        if (adc == 1 && dr == dir && t != 0) return true;
        return false;
    }
    if (a == 2) return (adr == 2 && adc == 1) || (adr == 1 && adc == 2);
    if (a == 3) return (adr == adc) && IsPathClear(r1, c1, r2, c2);
    if (a == 4) return (dr == 0 || dc == 0) && IsPathClear(r1, c1, r2, c2);
    if (a == 5) return ((adr == adc) || (dr == 0 || dc == 0)) && IsPathClear(r1, c1, r2, c2);
    if (a == 6) return (adr <= 1 && adc <= 1);
    return false;
}

static std::string MoveToUCI(int r1, int c1, int r2, int c2) {
    std::string s;
    s += (char)('a' + c1); s += (char)('8' - r1);
    s += (char)('a' + c2); s += (char)('8' - r2);
    return s;
}

static bool ApplyMove(int r1, int c1, int r2, int c2) {
    if (!IsValidMove(r1, c1, r2, c2)) return false;
    int captured = board[r2][c2];
    int p = board[r1][c1];
    board[r2][c2] = p;
    board[r1][c1] = 0;

    if (p == 1 && r2 == 0) board[r2][c2] = 5;
    if (p == -1 && r2 == 7) board[r2][c2] = -5;

    lastMoveText = MoveToUCI(r1, c1, r2, c2);
    if (abs(captured) == 6) {
        gameOver = true;
        statusText = (captured < 0) ? "White wins!" : "Black wins!";
    } else {
        whiteTurn = !whiteTurn;
        statusText = whiteTurn ? "White to move" : "Black thinking...";
    }
    return true;
}

struct Move { int r1, c1, r2, c2; };

static std::vector<Move> GetLegalMoves(bool forWhite) {
    std::vector<Move> moves;
    for (int r1 = 0; r1 < 8; r1++)
        for (int c1 = 0; c1 < 8; c1++)
            if (board[r1][c1] != 0 && ((board[r1][c1] > 0) == forWhite))
                for (int r2 = 0; r2 < 8; r2++)
                    for (int c2 = 0; c2 < 8; c2++)
                        if (IsValidMove(r1, c1, r2, c2))
                            moves.push_back({r1, c1, r2, c2});
    return moves;
}

static int PieceValue(int p) {
    switch (abs(p)) {
        case 1: return 1; case 2: return 3; case 3: return 3;
        case 4: return 5; case 5: return 9; case 6: return 100;
    }
    return 0;
}

static bool TryLocalAI(std::string& outSource) {
    auto moves = GetLegalMoves(false);
    if (moves.empty()) { gameOver = true; statusText = "White wins!"; return false; }
    int bestScore = -999;
    std::vector<Move> best;
    for (auto& m : moves) {
        int score = PieceValue(board[m.r2][m.c2]) * 10 + (m.r2 - m.r1);
        if (score > bestScore) { bestScore = score; best.clear(); best.push_back(m); }
        else if (score == bestScore) best.push_back(m);
    }
    Move pick = best[GetRandomValue(0, (int)best.size() - 1)];
    outSource = "Local AI";
    return ApplyMove(pick.r1, pick.c1, pick.r2, pick.c2);
}

#ifdef _WIN32
static std::string CallGroqAPI(const std::string& key, const std::string& fen) {
    std::string body =
        "{\"model\":\"llama-3.1-8b-instant\",\"temperature\":0.2,\"max_tokens\":10,"
        "\"messages\":[{\"role\":\"user\",\"content\":\"Chess FEN: " + fen +
        ". Reply with ONLY one legal Black move in UCI format (e.g. e7e5). No explanation.\"}]}";

    std::wstring wkey(key.begin(), key.end());
    std::wstring headers = L"Content-Type: application/json\r\nAuthorization: Bearer " + wkey + L"\r\n";

    HINTERNET hSession = WinHttpOpen(L"RaylibChess/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, NULL, NULL, 0);
    if (!hSession) return "";
    HINTERNET hConnect = WinHttpConnect(hSession, L"api.groq.com", INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!hConnect) { WinHttpCloseHandle(hSession); return ""; }
    HINTERNET hReq = WinHttpOpenRequest(hConnect, L"POST", L"/openai/v1/chat/completions",
                                        NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (!hReq) { WinHttpCloseHandle(hConnect); WinHttpCloseHandle(hSession); return ""; }

    BOOL ok = WinHttpSendRequest(hReq, headers.c_str(), (DWORD)headers.size(),
                                 (LPVOID)body.data(), (DWORD)body.size(), (DWORD)body.size(), 0);
    std::string resp;
    if (ok && WinHttpReceiveResponse(hReq, NULL)) {
        DWORD avail = 0;
        while (WinHttpQueryDataAvailable(hReq, &avail) && avail > 0) {
            std::string chunk(avail, '\0');
            DWORD read = 0;
            WinHttpReadData(hReq, &chunk[0], avail, &read);
            resp.append(chunk.data(), read);
        }
    }
    WinHttpCloseHandle(hReq);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);
    return resp;
}

static bool TryGroqMove(std::string& outSource) {
    std::string key = GROQ_API_KEY;
    if (key.empty() || key == "YOUR_GROQ_API_KEY_HERE") {
        const char* envKey = std::getenv("GROQ_API_KEY");
        if (envKey) key = envKey;
    }
    if (key.empty() || key == "YOUR_GROQ_API_KEY_HERE") return false;

    std::string resp = CallGroqAPI(key, BoardToFEN());
    auto pos = resp.find("\"content\":\"");
    if (pos == std::string::npos) return false;
    pos += 11;
    std::string text;
    while (pos < resp.size() && resp[pos] != '"') text += resp[pos++];

    for (size_t i = 0; i + 3 < text.size(); i++) {
        char fc = (char)tolower(text[i]), fr = text[i + 1];
        char tc = (char)tolower(text[i + 2]), tr = text[i + 3];
        if (fc >= 'a' && fc <= 'h' && fr >= '1' && fr <= '8' &&
            tc >= 'a' && tc <= 'h' && tr >= '1' && tr <= '8') {
            int c1 = fc - 'a', r1 = '8' - fr, c2 = tc - 'a', r2 = '8' - tr;
            if (board[r1][c1] < 0 && ApplyMove(r1, c1, r2, c2)) {
                outSource = "Groq";
                return true;
            }
        }
    }
    return false;
}
#endif

static Vector3 CellCenter(int r, int c) {
    return { (c - 3.5f) * 1.0f, 0.0f, (r - 3.5f) * 1.0f };
}

static void DrawPiece3D(int p, Vector3 pos) {
    Color col = (p > 0) ? RAYWHITE : Color{ 45, 45, 55, 255 };
    Color trim = (p > 0) ? Color{ 190, 190, 200, 255 } : Color{ 110, 110, 130, 255 };
    int a = abs(p);
    DrawCylinder({pos.x, 0.05f, pos.z}, 0.34f, 0.38f, 0.14f, 12, trim);
    if (a == 1) {
        DrawCylinder({pos.x, 0.18f, pos.z}, 0.20f, 0.28f, 0.36f, 12, col);
        DrawSphere({pos.x, 0.62f, pos.z}, 0.18f, col);
    } else if (a == 2) {
        DrawCylinder({pos.x, 0.18f, pos.z}, 0.22f, 0.28f, 0.35f, 12, col);
        DrawCube({pos.x, 0.62f, pos.z}, 0.28f, 0.42f, 0.48f, col);
    } else if (a == 3) {
        DrawCylinder({pos.x, 0.18f, pos.z}, 0.22f, 0.28f, 0.55f, 12, col);
        DrawSphere({pos.x, 0.85f, pos.z}, 0.16f, col);
        DrawSphere({pos.x, 1.04f, pos.z}, 0.07f, trim);
    } else if (a == 4) {
        DrawCylinder({pos.x, 0.18f, pos.z}, 0.26f, 0.30f, 0.56f, 12, col);
        DrawCube({pos.x, 0.80f, pos.z}, 0.48f, 0.18f, 0.48f, col);
    } else if (a == 5) {
        DrawCylinder({pos.x, 0.18f, pos.z}, 0.24f, 0.32f, 0.72f, 12, col);
        DrawSphere({pos.x, 0.98f, pos.z}, 0.20f, trim);
        DrawSphere({pos.x, 1.18f, pos.z}, 0.08f, col);
    } else if (a == 6) {
        DrawCylinder({pos.x, 0.18f, pos.z}, 0.26f, 0.34f, 0.82f, 12, col);
        DrawCube({pos.x, 1.12f, pos.z}, 0.10f, 0.30f, 0.10f, trim);
        DrawCube({pos.x, 1.16f, pos.z}, 0.26f, 0.09f, 0.09f, trim);
    }
}

int main() {
#ifdef __ANDROID__
    InitWindow(0, 0, "3D Chess");
#else
    SetConfigFlags(FLAG_WINDOW_HIGHDPI | FLAG_MSAA_4X_HINT);
    InitWindow(900, 680, "3D Chess vs Groq");
#endif
    SetTargetFPS(60);

    // Multiples of 10 keep built-in font crisp (no blur, no .ttf needed)
    GuiSetStyle(DEFAULT, TEXT_SIZE, 20);
    GuiSetStyle(DEFAULT, BASE_COLOR_NORMAL, 0x2b2b2bff);
    GuiSetStyle(DEFAULT, TEXT_COLOR_NORMAL, 0xffffffff);
    GuiSetStyle(DEFAULT, BORDER_COLOR_NORMAL, 0x666666ff);

    Camera3D cam = { 0 };
    bool portrait = GetScreenHeight() > GetScreenWidth();
    cam.position = portrait ? Vector3{ 0.0f, 13.5f, 11.5f } : Vector3{ 0.0f, 9.5f, 8.5f };
    cam.target = { 0.0f, 0.0f, 0.0f };
    cam.up = { 0.0f, 1.0f, 0.0f };
    cam.fovy = 45.0f;
    cam.projection = CAMERA_PERSPECTIVE;

    ResetBoard();
    bool aiPending = false;
    std::string aiSource = "";

    Vector2 touchStart = { 0 };
    bool isDragging = false;

    while (!WindowShouldClose()) {
        float topPad = 20.0f;
#ifdef __ANDROID__
        topPad = 60.0f;
#endif
        Rectangle resetBtn = { 20, topPad + 75, 160, 56 };
        bool overHUD = CheckCollisionPointRec(GetMousePosition(), resetBtn);

        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
            touchStart = GetMousePosition();
            isDragging = false;
        }

        // Right-click drag (desktop) OR single-finger drag (mobile) to orbit
        if (IsMouseButtonDown(MOUSE_BUTTON_RIGHT)) {
            UpdateCamera(&cam, CAMERA_ORBITAL);
        } else if (IsMouseButtonDown(MOUSE_BUTTON_LEFT) && !overHUD) {
            if (Vector2Distance(GetMousePosition(), touchStart) > 12.0f) {
                isDragging = true;
                Vector2 d = GetMouseDelta();
                Vector3 offset = Vector3Subtract(cam.position, cam.target);
                offset = Vector3RotateByAxisAngle(offset, { 0, 1, 0 }, -d.x * 0.008f);
                cam.position = Vector3Add(cam.target, offset);
            }
        }

        // Pick square only on a clean tap/click off the HUD
        if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT) && !isDragging && !overHUD && whiteTurn && !gameOver) {
            Ray ray = GetScreenToWorldRay(GetMousePosition(), cam);
            if (fabs(ray.direction.y) > 0.0001f) {
                float t = -ray.position.y / ray.direction.y;
                if (t > 0.0f) {
                    Vector3 hit = Vector3Add(ray.position, Vector3Scale(ray.direction, t));
                    int c = (int)floor(hit.x + 4.0f);
                    int r = (int)floor(hit.z + 4.0f);
                    if (r >= 0 && r < 8 && c >= 0 && c < 8) {
                        if (selR == -1) {
                            if (board[r][c] > 0) { selR = r; selC = c; }
                        } else if (board[r][c] > 0) {
                            selR = r; selC = c;
                        } else if (ApplyMove(selR, selC, r, c)) {
                            selR = selC = -1;
                            if (!gameOver) aiPending = true;
                        } else {
                            selR = selC = -1;
                        }
                    }
                }
            }
        }

        BeginDrawing();
        ClearBackground({ 22, 24, 30, 255 });

        BeginMode3D(cam);
            for (int r = 0; r < 8; r++) {
                for (int c = 0; c < 8; c++) {
                    Vector3 p = CellCenter(r, c);
                    bool light = (r + c) % 2 == 0;
                    Color sq = light ? Color{ 212, 198, 172, 255 } : Color{ 98, 72, 54, 255 };
                    if (r == selR && c == selC) sq = Color{ 90, 180, 255, 255 };
                    else if (selR != -1 && IsValidMove(selR, selC, r, c)) sq = Color{ 100, 210, 120, 255 };
                    DrawCube({p.x, -0.1f, p.z}, 1.0f, 0.2f, 1.0f, sq);
                    if (board[r][c] != 0) DrawPiece3D(board[r][c], p);
                }
            }
        EndMode3D();

        DrawText(statusText.c_str(), 20, (int)topPad, 30, WHITE);
        if (!lastMoveText.empty()) {
            DrawText(TextFormat("Last: %s (%s)", lastMoveText.c_str(), aiSource.c_str()), 20, (int)topPad + 38, 20, LIGHTGRAY);
        }

        if (GuiButton(resetBtn, "Reset")) {
            ResetBoard();
            aiPending = false;
            aiSource = "";
        }

        EndDrawing();

        if (aiPending && !gameOver) {
            aiPending = false;
            bool moved = false;
#ifdef _WIN32
            moved = TryGroqMove(aiSource);
#endif
            if (!moved) TryLocalAI(aiSource);
        }
    }

    CloseWindow();
    return 0;
}
