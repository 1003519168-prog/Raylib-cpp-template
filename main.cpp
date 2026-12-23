// ==================== CONFIG ====================
static const char* GROQ_API_KEY = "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";
// ================================================

// Isolate WinHTTP BEFORE raylib.h to prevent Windows macro collisions
// (Rectangle, CloseWindow, ShowCursor, DrawText)
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOGDI
#define NOUSER
#define NOMINMAX
#include <windows.h>
#include <winhttp.h>
#endif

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

// Pieces: >0 White, <0 Black. 1=P, 2=N, 3=B, 4=R, 5=Q, 6=K
struct GameState {
    int b[8][8];
    bool whiteTurn = true;
    bool wCastleK = true, wCastleQ = true;
    bool bCastleK = true, bCastleQ = true;
    int epR = -1, epC = -1; // En passant target square
};

struct Move {
    int r1, c1, r2, c2;
    char promo = 0; // 'q' etc.
};

static GameState gs;
static int selR = -1, selC = -1;
static bool gameOver = false;
static std::string statusText = "White to move";
static std::string lastMoveText = "";
static std::vector<Move> legalCache;

static void ResetBoard() {
    const int back[8] = {4, 2, 3, 5, 6, 3, 2, 4};
    for (int r = 0; r < 8; r++)
        for (int c = 0; c < 8; c++)
            gs.b[r][c] = 0;
    for (int c = 0; c < 8; c++) {
        gs.b[0][c] = -back[c];
        gs.b[1][c] = -1;
        gs.b[6][c] = 1;
        gs.b[7][c] = back[c];
    }
    gs.whiteTurn = true;
    gs.wCastleK = gs.wCastleQ = gs.bCastleK = gs.bCastleQ = true;
    gs.epR = gs.epC = -1;
    selR = selC = -1;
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

static std::string BoardToFEN(const GameState& s) {
    std::string fen;
    for (int r = 0; r < 8; r++) {
        int empty = 0;
        for (int c = 0; c < 8; c++) {
            if (s.b[r][c] == 0) empty++;
            else {
                if (empty) { fen += (char)('0' + empty); empty = 0; }
                fen += PieceChar(s.b[r][c]);
            }
        }
        if (empty) fen += (char)('0' + empty);
        if (r < 7) fen += '/';
    }
    fen += s.whiteTurn ? " w " : " b ";
    std::string cast;
    if (s.wCastleK) cast += 'K';
    if (s.wCastleQ) cast += 'Q';
    if (s.bCastleK) cast += 'k';
    if (s.bCastleQ) cast += 'q';
    fen += cast.empty() ? "-" : cast;
    if (s.epR != -1) {
        fen += ' ';
        fen += (char)('a' + s.epC);
        fen += (char)('8' - s.epR);
    } else {
        fen += " -";
    }
    fen += " 0 1";
    return fen;
}

static bool IsPathClear(const GameState& s, int r1, int c1, int r2, int c2) {
    int dr = (r2 > r1) - (r2 < r1);
    int dc = (c2 > c1) - (c2 < c1);
    int r = r1 + dr, c = c1 + dc;
    while (r != r2 || c != c2) {
        if (s.b[r][c] != 0) return false;
        r += dr; c += dc;
    }
    return true;
}

static bool IsSquareAttacked(const GameState& s, int tr, int tc, bool byWhite) {
    int pawnDir = byWhite ? 1 : -1; // Pawns attacking tr,tc sit at tr + pawnDir
    int pr = tr + pawnDir;
    if (pr >= 0 && pr < 8) {
        int pVal = byWhite ? 1 : -1;
        if (tc - 1 >= 0 && s.b[pr][tc - 1] == pVal) return true;
        if (tc + 1 < 8 && s.b[pr][tc + 1] == pVal) return true;
    }
    for (int r = 0; r < 8; r++) {
        for (int c = 0; c < 8; c++) {
            int p = s.b[r][c];
            if (p == 0 || (p > 0) != byWhite) continue;
            int a = abs(p);
            int dr = tr - r, dc = tc - c;
            int adr = abs(dr), adc = abs(dc);
            if (a == 2 && ((adr == 2 && adc == 1) || (adr == 1 && adc == 2))) return true;
            if (a == 3 && adr == adc && adr > 0 && IsPathClear(s, r, c, tr, tc)) return true;
            if (a == 4 && (dr == 0 || dc == 0) && (adr + adc > 0) && IsPathClear(s, r, c, tr, tc)) return true;
            if (a == 5 && ((adr == adc) || (dr == 0 || dc == 0)) && (adr + adc > 0) && IsPathClear(s, r, c, tr, tc)) return true;
            if (a == 6 && adr <= 1 && adc <= 1 && (adr + adc > 0)) return true;
        }
    }
    return false;
}

static bool IsInCheck(const GameState& s, bool whiteKing) {
    int kVal = whiteKing ? 6 : -6;
    for (int r = 0; r < 8; r++)
        for (int c = 0; c < 8; c++)
            if (s.b[r][c] == kVal)
                return IsSquareAttacked(s, r, c, !whiteKing);
    return true;
}

static GameState MakeMoveCopy(const GameState& s, const Move& m) {
    GameState n = s;
    int p = n.b[m.r1][m.c1];
    n.b[m.r2][m.c2] = p;
    n.b[m.r1][m.c1] = 0;

    // En passant capture
    if (abs(p) == 1 && m.r2 == s.epR && m.c2 == s.epC) {
        n.b[m.r1][m.c2] = 0;
    }

    // Castling rook move
    if (abs(p) == 6 && abs(m.c2 - m.c1) == 2) {
        if (m.c2 == 6) { n.b[m.r1][5] = n.b[m.r1][7]; n.b[m.r1][7] = 0; }
        if (m.c2 == 2) { n.b[m.r1][3] = n.b[m.r1][0]; n.b[m.r1][0] = 0; }
    }

    // Auto-promote to Queen
    if (p == 1 && m.r2 == 0) n.b[m.r2][m.c2] = 5;
    if (p == -1 && m.r2 == 7) n.b[m.r2][m.c2] = -5;

    // Update castling rights
    if (p == 6) { n.wCastleK = n.wCastleQ = false; }
    if (p == -6) { n.bCastleK = n.bCastleQ = false; }
    if (m.r1 == 7 && m.c1 == 7) n.wCastleK = false;
    if (m.r1 == 7 && m.c1 == 0) n.wCastleQ = false;
    if (m.r2 == 7 && m.c2 == 7) n.wCastleK = false;
    if (m.r2 == 7 && m.c2 == 0) n.wCastleQ = false;
    if (m.r1 == 0 && m.c1 == 7) n.bCastleK = false;
    if (m.r1 == 0 && m.c1 == 0) n.bCastleQ = false;
    if (m.r2 == 0 && m.c2 == 7) n.bCastleK = false;
    if (m.r2 == 0 && m.c2 == 0) n.bCastleQ = false;

    // Set en passant square
    n.epR = n.epC = -1;
    if (abs(p) == 1 && abs(m.r2 - m.r1) == 2) {
        n.epR = (m.r1 + m.r2) / 2;
        n.epC = m.c1;
    }

    n.whiteTurn = !s.whiteTurn;
    return n;
}

static bool IsPseudoLegal(const GameState& s, int r1, int c1, int r2, int c2) {
    if (r2 < 0 || r2 > 7 || c2 < 0 || c2 > 7) return false;
    if (r1 == r2 && c1 == c2) return false;
    int p = s.b[r1][c1], t = s.b[r2][c2];
    if (p == 0 || (p > 0) != s.whiteTurn) return false;
    if (t != 0 && ((p > 0) == (t > 0))) return false;

    int dr = r2 - r1, dc = c2 - c1;
    int adr = abs(dr), adc = abs(dc);
    int a = abs(p);

    if (a == 1) {
        int dir = (p > 0) ? -1 : 1;
        int startRow = (p > 0) ? 6 : 1;
        if (dc == 0 && t == 0) {
            if (dr == dir) return true;
            if (r1 == startRow && dr == 2 * dir && s.b[r1 + dir][c1] == 0) return true;
        }
        if (adc == 1 && dr == dir && (t != 0 || (r2 == s.epR && c2 == s.epC))) return true;
        return false;
    }
    if (a == 2) return (adr == 2 && adc == 1) || (adr == 1 && adc == 2);
    if (a == 3) return (adr == adc) && IsPathClear(s, r1, c1, r2, c2);
    if (a == 4) return (dr == 0 || dc == 0) && IsPathClear(s, r1, c1, r2, c2);
    if (a == 5) return ((adr == adc) || (dr == 0 || dc == 0)) && IsPathClear(s, r1, c1, r2, c2);
    if (a == 6) {
        if (adr <= 1 && adc <= 1) return true;
        // Castling
        if (dr == 0 && adc == 2 && !IsInCheck(s, s.whiteTurn)) {
            int row = s.whiteTurn ? 7 : 0;
            if (r1 == row && c1 == 4) {
                if (c2 == 6 && (s.whiteTurn ? s.wCastleK : s.bCastleK)) {
                    if (s.b[row][5] == 0 && s.b[row][6] == 0 &&
                        !IsSquareAttacked(s, row, 5, !s.whiteTurn) &&
                        !IsSquareAttacked(s, row, 6, !s.whiteTurn))
                        return true;
                }
                if (c2 == 2 && (s.whiteTurn ? s.wCastleQ : s.bCastleQ)) {
                    if (s.b[row][1] == 0 && s.b[row][2] == 0 && s.b[row][3] == 0 &&
                        !IsSquareAttacked(s, row, 3, !s.whiteTurn) &&
                        !IsSquareAttacked(s, row, 2, !s.whiteTurn))
                        return true;
                }
            }
        }
    }
    return false;
}

static std::vector<Move> GenerateLegalMoves(const GameState& s) {
    std::vector<Move> out;
    for (int r1 = 0; r1 < 8; r1++) {
        for (int c1 = 0; c1 < 8; c1++) {
            int p = s.b[r1][c1];
            if (p == 0 || (p > 0) != s.whiteTurn) continue;
            for (int r2 = 0; r2 < 8; r2++) {
                for (int c2 = 0; c2 < 8; c2++) {
                    if (IsPseudoLegal(s, r1, c1, r2, c2)) {
                        Move m = {r1, c1, r2, c2, 0};
                        GameState next = MakeMoveCopy(s, m);
                        if (!IsInCheck(next, s.whiteTurn)) {
                            out.push_back(m);
                        }
                    }
                }
            }
        }
    }
    return out;
}

static bool IsLegalMoveInCache(int r1, int c1, int r2, int c2) {
    for (const auto& m : legalCache)
        if (m.r1 == r1 && m.c1 == c1 && m.r2 == r2 && m.c2 == c2)
            return true;
    return false;
}

static std::string MoveToUCI(int r1, int c1, int r2, int c2) {
    std::string s;
    s += (char)('a' + c1); s += (char)('8' - r1);
    s += (char)('a' + c2); s += (char)('8' - r2);
    return s;
}

static void RefreshStatus() {
    legalCache = GenerateLegalMoves(gs);
    bool inChk = IsInCheck(gs, gs.whiteTurn);
    if (legalCache.empty()) {
        gameOver = true;
        if (inChk) statusText = gs.whiteTurn ? "Checkmate! Black wins" : "Checkmate! White wins";
        else statusText = "Stalemate (Draw)";
    } else {
        if (inChk) statusText = gs.whiteTurn ? "White in CHECK!" : "Black in CHECK!";
        else statusText = gs.whiteTurn ? "White to move" : "Black thinking...";
    }
}

static bool ApplyMove(int r1, int c1, int r2, int c2) {
    if (!IsLegalMoveInCache(r1, c1, r2, c2)) return false;
    gs = MakeMoveCopy(gs, {r1, c1, r2, c2, 0});
    lastMoveText = MoveToUCI(r1, c1, r2, c2);
    RefreshStatus();
    return true;
}

static int PieceValue(int p) {
    switch (abs(p)) {
        case 1: return 1; case 2: return 3; case 3: return 3;
        case 4: return 5; case 5: return 9; case 6: return 100;
    }
    return 0;
}

static bool TryLocalAI(std::string& outSource) {
    if (legalCache.empty()) return false;
    int bestScore = -999;
    std::vector<Move> best;
    for (const auto& m : legalCache) {
        int score = PieceValue(gs.b[m.r2][m.c2]) * 10 + (m.r2 - m.r1);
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
    if (key.empty() || key == "YOUR_GROQ_API_KEY_HERE") return false;

    std::string resp = CallGroqAPI(key, BoardToFEN(gs));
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
            if (ApplyMove(r1, c1, r2, c2)) {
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
    Color col = (p > 0) ? RAYWHITE : Color{ 48, 48, 58, 255 };
    Color trim = (p > 0) ? Color{ 195, 195, 205, 255 } : Color{ 120, 120, 140, 255 };
    int a = abs(p);
    // Cleanly stacked above y = 0.0f to eliminate Z-fighting with the board
    DrawCylinder({pos.x, 0.02f, pos.z}, 0.36f, 0.32f, 0.14f, 16, trim);
    if (a == 1) {
        DrawCylinder({pos.x, 0.16f, pos.z}, 0.28f, 0.18f, 0.34f, 16, col);
        DrawSphere({pos.x, 0.62f, pos.z}, 0.18f, col);
    } else if (a == 2) {
        DrawCylinder({pos.x, 0.16f, pos.z}, 0.28f, 0.22f, 0.34f, 16, col);
        DrawCube({pos.x, 0.64f, pos.z}, 0.28f, 0.42f, 0.46f, col);
    } else if (a == 3) {
        DrawCylinder({pos.x, 0.16f, pos.z}, 0.28f, 0.20f, 0.54f, 16, col);
        DrawSphere({pos.x, 0.84f, pos.z}, 0.16f, col);
        DrawSphere({pos.x, 1.04f, pos.z}, 0.07f, trim);
    } else if (a == 4) {
        DrawCylinder({pos.x, 0.16f, pos.z}, 0.30f, 0.26f, 0.54f, 16, col);
        DrawCube({pos.x, 0.80f, pos.z}, 0.48f, 0.18f, 0.48f, col);
    } else if (a == 5) {
        DrawCylinder({pos.x, 0.16f, pos.z}, 0.32f, 0.22f, 0.72f, 16, col);
        DrawSphere({pos.x, 0.98f, pos.z}, 0.20f, trim);
        DrawSphere({pos.x, 1.18f, pos.z}, 0.08f, col);
    } else if (a == 6) {
        DrawCylinder({pos.x, 0.16f, pos.z}, 0.34f, 0.24f, 0.82f, 16, col);
        DrawCube({pos.x, 1.14f, pos.z}, 0.10f, 0.30f, 0.10f, trim);
        DrawCube({pos.x, 1.18f, pos.z}, 0.26f, 0.09f, 0.09f, trim);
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
    RefreshStatus();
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

        if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT) && !isDragging && !overHUD && gs.whiteTurn && !gameOver) {
            Ray ray = GetScreenToWorldRay(GetMousePosition(), cam);
            if (fabs(ray.direction.y) > 0.0001f) {
                float t = -ray.position.y / ray.direction.y;
                if (t > 0.0f) {
                    Vector3 hit = Vector3Add(ray.position, Vector3Scale(ray.direction, t));
                    int c = (int)floor(hit.x + 4.0f);
                    int r = (int)floor(hit.z + 4.0f);
                    if (r >= 0 && r < 8 && c >= 0 && c < 8) {
                        if (selR == -1) {
                            if (gs.b[r][c] > 0) { selR = r; selC = c; }
                        } else if (gs.b[r][c] > 0) {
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
                    else if (selR != -1 && IsLegalMoveInCache(selR, selC, r, c)) sq = Color{ 100, 210, 120, 255 };
                    // Board top sits cleanly at y = 0.0f
                    DrawCube({p.x, -0.15f, p.z}, 0.99f, 0.30f, 0.99f, sq);
                    if (gs.b[r][c] != 0) DrawPiece3D(gs.b[r][c], p);
                }
            }
        EndMode3D();

        DrawText(statusText.c_str(), 20, (int)topPad, 30, WHITE);
        if (!lastMoveText.empty()) {
            DrawText(TextFormat("Last: %s (%s)", lastMoveText.c_str(), aiSource.c_str()), 20, (int)topPad + 38, 20, LIGHTGRAY);
        }

        if (GuiButton(resetBtn, "Reset")) {
            ResetBoard();
            RefreshStatus();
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
