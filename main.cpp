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

#ifdef __ANDROID__
#include <jni.h>
#include <android_native_app_glue.h>
extern "C" struct android_app* GetAndroidApp(void);
#endif

#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"
#define RAYGUI_IMPLEMENTATION
#include "raygui.h"

#include <string>
#include <vector>
#include <cstdlib>
#include <cmath>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <thread>
#include <atomic>
#include <mutex>

// Pieces: >0 White, <0 Black. 1=P, 2=N, 3=B, 4=R, 5=Q, 6=K
struct GameState {
    int b[8][8];
    bool whiteTurn = true;
    bool wCastleK = true, wCastleQ = true;
    bool bCastleK = true, bCastleQ = true;
    int epR = -1, epC = -1; // En passant target square
    int halfmoveClock = 0;  // For 50-move rule
    int fullmoveNumber = 1;
};

struct Move {
    int r1, c1, r2, c2;
    char promo = 0; // 'q', 'r', 'b', 'n', or 0
};

static GameState gs;
static int selR = -1, selC = -1;
static bool gameOver = false;
static bool promoPending = false;
static int promoR1 = -1, promoC1 = -1, promoR2 = -1, promoC2 = -1;

// Chess.com-style Glicko-1 Rating
static float playerElo = 400.0f;
static float playerRD  = 350.0f; // Starts uncertain, shrinks toward 50
static int   aiElo     = 400;    // Matches your earned rating (400..2400)

static std::string statusText = "White to move";
static std::string lastMoveText = "";
static std::string apiKeyActive = "";
static std::vector<Move> legalCache;

// Async AI thread state (prevents UI freeze / Android ANR)
static std::atomic<bool> aiThinking{false};
static std::atomic<bool> aiResultReady{false};
static std::mutex aiMutex;
static bool aiResultOk = false;
static Move aiResultMove = {0, 0, 0, 0, 0};
static std::string aiResultSource = "";

static std::string GetConfigPath() {
#ifdef __ANDROID__
    struct android_app* app = GetAndroidApp();
    if (app && app->activity && app->activity->internalDataPath) {
        return std::string(app->activity->internalDataPath) + "/config.json";
    }
#endif
    return "config.json";
}

static void SaveApiKeyToJson(const std::string& key) {
    if (key.empty() || key == "YOUR_GROQ_API_KEY_HERE") return;
    std::ofstream out(GetConfigPath());
    if (out.is_open()) {
        out << "{\"groq_api_key\":\"" << key << "\"}";
    }
}

static std::string LoadApiKeyFromJson() {
    std::ifstream in(GetConfigPath());
    if (!in.is_open()) return "";
    std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    auto pos = content.find("\"groq_api_key\"");
    if (pos == std::string::npos) return "";
    pos = content.find(':', pos);
    if (pos == std::string::npos) return "";
    pos = content.find('"', pos);
    if (pos == std::string::npos) return "";
    auto end = content.find('"', pos + 1);
    if (end == std::string::npos) return "";
    return content.substr(pos + 1, end - pos - 1);
}

static void InitApiKey() {
    std::string hardcoded = GROQ_API_KEY;
    if (!hardcoded.empty() && hardcoded != "YOUR_GROQ_API_KEY_HERE") {
        apiKeyActive = hardcoded;
        SaveApiKeyToJson(apiKeyActive);
    } else {
        apiKeyActive = LoadApiKeyFromJson();
    }
}

static void ClampElo() {
    if (aiElo < 400) aiElo = 400;
    if (aiElo > 2400) aiElo = 2400;
}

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
    gs.halfmoveClock = 0;
    gs.fullmoveNumber = 1;
    selR = selC = -1;
    promoPending = false;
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

static int PromoCharToVal(char ch, bool isWhite) {
    int v = 5;
    switch ((char)tolower(ch)) {
        case 'r': v = 4; break;
        case 'b': v = 3; break;
        case 'n': v = 2; break;
        case 'q': default: v = 5; break;
    }
    return isWhite ? v : -v;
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
    fen += " " + std::to_string(s.halfmoveClock) + " " + std::to_string(s.fullmoveNumber);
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
    int pawnDir = byWhite ? 1 : -1;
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

static bool IsInsufficientMaterial(const GameState& s) {
    int minors = 0;
    int bishopColor[2] = { -1, -1 };
    int bishops = 0;
    for (int r = 0; r < 8; r++) {
        for (int c = 0; c < 8; c++) {
            int a = abs(s.b[r][c]);
            if (a == 0 || a == 6) continue;
            if (a == 1 || a == 4 || a == 5) return false; // pawn, rook, or queen exists
            if (a == 2) minors++;
            if (a == 3) {
                minors++;
                if (bishops < 2) bishopColor[bishops] = (r + c) % 2;
                bishops++;
            }
        }
    }
    if (minors <= 1) return true; // K vs K, K+B vs K, K+N vs K
    if (minors == 2 && bishops == 2 && bishopColor[0] == bishopColor[1]) return true; // same-color bishops
    return false;
}

static GameState MakeMoveCopy(const GameState& s, const Move& m) {
    GameState n = s;
    int p = n.b[m.r1][m.c1];
    int captured = n.b[m.r2][m.c2];
    n.b[m.r2][m.c2] = p;
    n.b[m.r1][m.c1] = 0;

    // En passant capture
    bool isEP = (abs(p) == 1 && m.r2 == s.epR && m.c2 == s.epC);
    if (isEP) {
        n.b[m.r1][m.c2] = 0;
    }

    // Halfmove clock & fullmove counter
    if (abs(p) == 1 || captured != 0 || isEP) n.halfmoveClock = 0;
    else n.halfmoveClock++;
    if (!s.whiteTurn) n.fullmoveNumber++;

    // Castling rook move
    if (abs(p) == 6 && abs(m.c2 - m.c1) == 2) {
        if (m.c2 == 6) { n.b[m.r1][5] = n.b[m.r1][7]; n.b[m.r1][7] = 0; }
        if (m.c2 == 2) { n.b[m.r1][3] = n.b[m.r1][0]; n.b[m.r1][0] = 0; }
    }

    // Explicit promotion (no forced auto-queen)
    if (p == 1 && m.r2 == 0) n.b[m.r2][m.c2] = PromoCharToVal(m.promo ? m.promo : 'q', true);
    if (p == -1 && m.r2 == 7) n.b[m.r2][m.c2] = PromoCharToVal(m.promo ? m.promo : 'q', false);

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

static bool IsPromotionMove(int r1, int c1, int r2) {
    int p = gs.b[r1][c1];
    return (p == 1 && r2 == 0) || (p == -1 && r2 == 7);
}

static std::string MoveToUCI(int r1, int c1, int r2, int c2, char promo) {
    std::string s;
    s += (char)('a' + c1); s += (char)('8' - r1);
    s += (char)('a' + c2); s += (char)('8' - r2);
    if (promo) s += (char)tolower(promo);
    return s;
}

static void UpdateGlicko(float score) {
    const float q = 0.00575646273f; // ln(10) / 400
    float oppRD = 100.0f;
    float g = 1.0f / sqrtf(1.0f + 3.0f * q * q * oppRD * oppRD / (PI * PI));
    float E = 1.0f / (1.0f + powf(10.0f, -g * (playerElo - (float)aiElo) / 400.0f));
    float d2 = 1.0f / (q * q * g * g * E * (1.0f - E));
    float denom = 1.0f / (playerRD * playerRD) + 1.0f / d2;

    float delta = (q / denom) * g * (score - E);
    playerElo += delta;
    playerRD = sqrtf(1.0f / denom);

    if (playerElo < 100.0f) playerElo = 100.0f;
    if (playerElo > 3000.0f) playerElo = 3000.0f;
    if (playerRD < 50.0f) playerRD = 50.0f;
    if (playerRD > 350.0f) playerRD = 350.0f;

    aiElo = (int)roundf(playerElo);
    ClampElo();
}

static void RefreshStatus() {
    legalCache = GenerateLegalMoves(gs);
    bool inChk = IsInCheck(gs, gs.whiteTurn);
    if (legalCache.empty()) {
        gameOver = true;
        int oldElo = (int)roundf(playerElo);
        if (inChk) {
            if (gs.whiteTurn) {
                UpdateGlicko(0.0f);
                int diff = (int)roundf(playerElo) - oldElo;
                statusText = TextFormat("Checkmate! Black wins (%d Elo)", diff);
            } else {
                UpdateGlicko(1.0f);
                int diff = (int)roundf(playerElo) - oldElo;
                statusText = TextFormat("Checkmate! White wins (+%d Elo)", diff);
            }
        } else {
            UpdateGlicko(0.5f);
            int diff = (int)roundf(playerElo) - oldElo;
            statusText = TextFormat("Stalemate (%s%d Elo)", diff >= 0 ? "+" : "", diff);
        }
    } else if (IsInsufficientMaterial(gs)) {
        gameOver = true;
        int oldElo = (int)roundf(playerElo);
        UpdateGlicko(0.5f);
        int diff = (int)roundf(playerElo) - oldElo;
        statusText = TextFormat("Draw: Insufficient (%s%d)", diff >= 0 ? "+" : "", diff);
    } else if (gs.halfmoveClock >= 100) {
        gameOver = true;
        int oldElo = (int)roundf(playerElo);
        UpdateGlicko(0.5f);
        int diff = (int)roundf(playerElo) - oldElo;
        statusText = TextFormat("Draw: 50-move (%s%d)", diff >= 0 ? "+" : "", diff);
    } else {
        if (inChk) statusText = gs.whiteTurn ? "White in CHECK!" : "Black in CHECK!";
        else statusText = gs.whiteTurn ? "White to move" : "Black thinking...";
    }
}

static bool ApplyMove(int r1, int c1, int r2, int c2, char promo = 0) {
    if (!IsLegalMoveInCache(r1, c1, r2, c2)) return false;
    gs = MakeMoveCopy(gs, {r1, c1, r2, c2, promo});
    lastMoveText = MoveToUCI(r1, c1, r2, c2, promo);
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

static bool PickLocalAIMove(const GameState& s, const std::vector<Move>& moves, int elo, Move& outMove) {
    if (moves.empty()) return false;
    int randomChance = (elo < 900) ? 55 : (elo < 1300) ? 25 : 5;
    if (GetRandomValue(1, 100) <= randomChance) {
        outMove = moves[GetRandomValue(0, (int)moves.size() - 1)];
    } else {
        int bestScore = -999;
        std::vector<Move> best;
        for (const auto& m : moves) {
            int score = PieceValue(s.b[m.r2][m.c2]) * 10 + (m.r2 - m.r1);
            if (score > bestScore) { bestScore = score; best.clear(); best.push_back(m); }
            else if (score == bestScore) best.push_back(m);
        }
        outMove = best[GetRandomValue(0, (int)best.size() - 1)];
    }
    int p = s.b[outMove.r1][outMove.c1];
    if ((p == 1 && outMove.r2 == 0) || (p == -1 && outMove.r2 == 7)) outMove.promo = 'q';
    return true;
}

static std::string ExtractJsonContent(const std::string& resp) {
    auto pos = resp.find("\"content\"");
    if (pos == std::string::npos) return "";
    pos = resp.find(':', pos);
    if (pos == std::string::npos) return "";
    while (pos + 1 < resp.size() && isspace((unsigned char)resp[pos + 1])) pos++;
    if (pos + 1 >= resp.size() || resp[pos + 1] != '"') return "";
    pos += 2;
    std::string text;
    while (pos < resp.size() && resp[pos] != '"') {
        if (resp[pos] == '\\' && pos + 1 < resp.size()) {
            pos++;
            text += resp[pos++];
        } else {
            text += resp[pos++];
        }
    }
    return text;
}

#ifdef _WIN32
static int CallGroqAPI(const std::string& key, const std::string& fen, int elo, std::string& outResp) {
    float temp = 0.9f - (float)(elo - 400) / 2500.0f;
    if (temp < 0.1f) temp = 0.1f;
    if (temp > 0.95f) temp = 0.95f;
    char tempBuf[16];
    snprintf(tempBuf, sizeof(tempBuf), "%.2f", temp);

    std::string body =
        "{\"model\":\"llama-3.1-8b-instant\",\"temperature\":" + std::string(tempBuf) + ",\"max_tokens\":10,"
        "\"messages\":[{\"role\":\"user\",\"content\":\"Play Black at roughly " + std::to_string(elo) +
        " Elo. Chess FEN: " + fen +
        ". Reply with ONLY one legal Black move in UCI format (e.g. e7e5 or e7e8q). No explanation.\"}]}";

    std::wstring wkey(key.begin(), key.end());
    std::wstring headers = L"Content-Type: application/json\r\nAuthorization: Bearer " + wkey + L"\r\n";

    HINTERNET hSession = WinHttpOpen(L"RaylibChess/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, NULL, NULL, 0);
    if (!hSession) return 0;
    WinHttpSetTimeouts(hSession, 8000, 8000, 8000, 8000);
    HINTERNET hConnect = WinHttpConnect(hSession, L"api.groq.com", INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!hConnect) { WinHttpCloseHandle(hSession); return 0; }
    HINTERNET hReq = WinHttpOpenRequest(hConnect, L"POST", L"/openai/v1/chat/completions",
                                        NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (!hReq) { WinHttpCloseHandle(hConnect); WinHttpCloseHandle(hSession); return 0; }

    DWORD statusCode = 0;
    BOOL ok = WinHttpSendRequest(hReq, headers.c_str(), (DWORD)headers.size(),
                                 (LPVOID)body.data(), (DWORD)body.size(), (DWORD)body.size(), 0);
    if (ok && WinHttpReceiveResponse(hReq, NULL)) {
        DWORD sz = sizeof(statusCode);
        WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &sz, WINHTTP_NO_HEADER_INDEX);
        DWORD avail = 0;
        while (WinHttpQueryDataAvailable(hReq, &avail) && avail > 0) {
            std::string chunk(avail, '\0');
            DWORD read = 0;
            WinHttpReadData(hReq, &chunk[0], avail, &read);
            outResp.append(chunk.data(), read);
        }
    }
    WinHttpCloseHandle(hReq);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);
    return (int)statusCode;
}
#endif

#ifdef __ANDROID__
static int CallGroqAPI(const std::string& key, const std::string& fen, int elo, std::string& outResp) {
    float temp = 0.9f - (float)(elo - 400) / 2500.0f;
    if (temp < 0.1f) temp = 0.1f;
    if (temp > 0.95f) temp = 0.95f;
    char tempBuf[16];
    snprintf(tempBuf, sizeof(tempBuf), "%.2f", temp);

    std::string body =
        "{\"model\":\"llama-3.1-8b-instant\",\"temperature\":" + std::string(tempBuf) + ",\"max_tokens\":10,"
        "\"messages\":[{\"role\":\"user\",\"content\":\"Play Black at roughly " + std::to_string(elo) +
        " Elo. Chess FEN: " + fen +
        ". Reply with ONLY one legal Black move in UCI format (e.g. e7e5 or e7e8q). No explanation.\"}]}";

    struct android_app* app = GetAndroidApp();
    if (!app || !app->activity || !app->activity->vm) return 0;

    JNIEnv* env = nullptr;
    bool attached = false;
    JavaVM* vm = app->activity->vm;
    if (vm->GetEnv((void**)&env, JNI_VERSION_1_6) != JNI_OK) {
        if (vm->AttachCurrentThread(&env, nullptr) != JNI_OK) return 0;
        attached = true;
    }

    int httpCode = 0;
    if (env->PushLocalFrame(32) == 0) {
        do {
            jclass urlClass = env->FindClass("java/net/URL");
            jmethodID urlCtor = env->GetMethodID(urlClass, "<init>", "(Ljava/lang/String;)V");
            jstring jUrlStr = env->NewStringUTF("https://api.groq.com/openai/v1/chat/completions");
            jobject urlObj = env->NewObject(urlClass, urlCtor, jUrlStr);

            jmethodID openConn = env->GetMethodID(urlClass, "openConnection", "()Ljava/net/URLConnection;");
            jobject conn = env->CallObjectMethod(urlObj, openConn);
            jclass httpClass = env->FindClass("java/net/HttpURLConnection");

            env->CallVoidMethod(conn, env->GetMethodID(httpClass, "setRequestMethod", "(Ljava/lang/String;)V"),
                                env->NewStringUTF("POST"));
            env->CallVoidMethod(conn, env->GetMethodID(httpClass, "setDoOutput", "(Z)V"), JNI_TRUE);
            env->CallVoidMethod(conn, env->GetMethodID(httpClass, "setConnectTimeout", "(I)V"), 8000);
            env->CallVoidMethod(conn, env->GetMethodID(httpClass, "setReadTimeout", "(I)V"), 8000);

            jmethodID setHeader = env->GetMethodID(httpClass, "setRequestProperty", "(Ljava/lang/String;Ljava/lang/String;)V");
            env->CallVoidMethod(conn, setHeader, env->NewStringUTF("Content-Type"), env->NewStringUTF("application/json"));
            std::string auth = "Bearer " + key;
            env->CallVoidMethod(conn, setHeader, env->NewStringUTF("Authorization"), env->NewStringUTF(auth.c_str()));

            jobject outStream = env->CallObjectMethod(conn, env->GetMethodID(httpClass, "getOutputStream", "()Ljava/io/OutputStream;"));
            if (!outStream || env->ExceptionCheck()) { env->ExceptionClear(); break; }
            jclass outClass = env->FindClass("java/io/OutputStream");
            jbyteArray jBody = env->NewByteArray((jsize)body.size());
            env->SetByteArrayRegion(jBody, 0, (jsize)body.size(), (const jbyte*)body.data());
            env->CallVoidMethod(outStream, env->GetMethodID(outClass, "write", "([B)V"), jBody);
            env->CallVoidMethod(outStream, env->GetMethodID(outClass, "flush", "()V"));
            env->CallVoidMethod(outStream, env->GetMethodID(outClass, "close", "()V"));

            if (env->ExceptionCheck()) { env->ExceptionClear(); break; }
            httpCode = (int)env->CallIntMethod(conn, env->GetMethodID(httpClass, "getResponseCode", "()I"));
            jobject inStream = (httpCode >= 200 && httpCode < 300)
                ? env->CallObjectMethod(conn, env->GetMethodID(httpClass, "getInputStream", "()Ljava/io/InputStream;"))
                : env->CallObjectMethod(conn, env->GetMethodID(httpClass, "getErrorStream", "()Ljava/io/InputStream;"));
            if (!inStream || env->ExceptionCheck()) { env->ExceptionClear(); break; }

            jclass inClass = env->FindClass("java/io/InputStream");
            jmethodID readMethod = env->GetMethodID(inClass, "read", "([B)I");
            jbyteArray buf = env->NewByteArray(1024);
            while (true) {
                jint n = env->CallIntMethod(inStream, readMethod, buf);
                if (n <= 0) break;
                jbyte* bytes = env->GetByteArrayElements(buf, nullptr);
                outResp.append((const char*)bytes, (size_t)n);
                env->ReleaseByteArrayElements(buf, bytes, JNI_ABORT);
            }
            env->CallVoidMethod(inStream, env->GetMethodID(inClass, "close", "()V"));
            env->CallVoidMethod(conn, env->GetMethodID(httpClass, "disconnect", "()V"));
        } while (false);

        if (env->ExceptionCheck()) env->ExceptionClear();
        env->PopLocalFrame(nullptr);
    }

    if (attached) vm->DetachCurrentThread();
    return httpCode;
}
#endif

static bool TryFindLegalMoveInText(const std::string& text, const std::vector<Move>& legal, Move& outMove) {
    for (size_t i = 0; i + 3 < text.size(); i++) {
        char fc = (char)tolower((unsigned char)text[i]);
        char fr = text[i + 1];
        char tc = (char)tolower((unsigned char)text[i + 2]);
        char tr = text[i + 3];
        if (fc >= 'a' && fc <= 'h' && fr >= '1' && fr <= '8' &&
            tc >= 'a' && tc <= 'h' && tr >= '1' && tr <= '8') {
            int c1 = fc - 'a', r1 = '8' - fr, c2 = tc - 'a', r2 = '8' - tr;
            char promo = 0;
            if (i + 4 < text.size()) {
                char pc = (char)tolower((unsigned char)text[i + 4]);
                if (pc == 'q' || pc == 'r' || pc == 'b' || pc == 'n') promo = pc;
            }
            for (const auto& m : legal) {
                if (m.r1 == r1 && m.c1 == c1 && m.r2 == r2 && m.c2 == c2) {
                    outMove = {r1, c1, r2, c2, promo};
                    return true;
                }
            }
        }
    }
    return false;
}

static void StartAsyncAI() {
    if (aiThinking.load()) return;
    aiThinking.store(true);
    aiResultReady.store(false);

    GameState snapshot = gs;
    std::vector<Move> legalSnap = legalCache;
    std::string keySnap = apiKeyActive;
    int eloSnap = aiElo;

    std::thread([snapshot, legalSnap, keySnap, eloSnap]() {
        Move chosen = {0, 0, 0, 0, 0};
        bool ok = false;
        std::string source = "Local AI";

#if defined(_WIN32) || defined(__ANDROID__)
        if (keySnap.empty() || keySnap == "YOUR_GROQ_API_KEY_HERE") {
            source = "Local (No Key)";
        } else {
            std::string resp;
            int httpCode = CallGroqAPI(keySnap, BoardToFEN(snapshot), eloSnap, resp);
            if (httpCode < 200 || httpCode >= 300) {
                source = "Local (HTTP " + std::to_string(httpCode) + ")";
            } else {
                std::string text = ExtractJsonContent(resp);
                if (text.empty()) {
                    source = "Local (Bad API Resp)";
                } else if (TryFindLegalMoveInText(text, legalSnap, chosen)) {
                    ok = true;
                    source = "Groq " + std::to_string(eloSnap);
                } else {
                    source = "Local (Groq Illegal)";
                }
            }
        }
#endif
        if (!ok) {
            ok = PickLocalAIMove(snapshot, legalSnap, eloSnap, chosen);
        }

        {
            std::lock_guard<std::mutex> lock(aiMutex);
            aiResultOk = ok;
            aiResultMove = chosen;
            aiResultSource = source;
        }
        aiResultReady.store(true);
        aiThinking.store(false);
    }).detach();
}

static Vector3 CellCenter(int r, int c) {
    return { (c - 3.5f) * 1.0f, 0.0f, (r - 3.5f) * 1.0f };
}

static void DrawPiece3D(int p, Vector3 pos) {
    bool isWhite = (p > 0);
    Color col  = isWhite ? Color{ 242, 240, 232, 255 } : Color{ 42, 46, 58, 255 };
    Color trim = isWhite ? Color{ 180, 175, 160, 255 } : Color{ 95, 102, 122, 255 };
    Color edge = isWhite ? Color{ 90, 88, 82, 255 }    : Color{ 170, 178, 200, 255 };
    int a = abs(p);
    float by = pos.y;

    DrawCylinder({pos.x, by, pos.z}, 0.36f, 0.32f, 0.14f, 12, trim);
    DrawCylinderWires({pos.x, by, pos.z}, 0.36f, 0.32f, 0.14f, 12, edge);

    if (a == 1) {
        DrawCylinder({pos.x, by + 0.16f, pos.z}, 0.24f, 0.16f, 0.30f, 12, col);
        DrawSphere({pos.x, by + 0.58f, pos.z}, 0.17f, col);
        DrawSphereWires({pos.x, by + 0.58f, pos.z}, 0.17f, 6, 8, edge);
    } else if (a == 2) {
        DrawCylinder({pos.x, by + 0.16f, pos.z}, 0.26f, 0.22f, 0.30f, 12, col);
        DrawCube({pos.x, by + 0.64f, pos.z}, 0.26f, 0.36f, 0.44f, col);
        DrawCubeWires({pos.x, by + 0.64f, pos.z}, 0.26f, 0.36f, 0.44f, edge);
    } else if (a == 3) {
        DrawCylinder({pos.x, by + 0.16f, pos.z}, 0.26f, 0.18f, 0.52f, 12, col);
        DrawSphere({pos.x, by + 0.80f, pos.z}, 0.16f, col);
        DrawSphereWires({pos.x, by + 0.80f, pos.z}, 0.16f, 6, 8, edge);
    } else if (a == 4) {
        DrawCylinder({pos.x, by + 0.16f, pos.z}, 0.28f, 0.24f, 0.48f, 12, col);
        DrawCube({pos.x, by + 0.74f, pos.z}, 0.44f, 0.18f, 0.44f, col);
        DrawCubeWires({pos.x, by + 0.74f, pos.z}, 0.44f, 0.18f, 0.44f, edge);
    } else if (a == 5) {
        DrawCylinder({pos.x, by + 0.16f, pos.z}, 0.30f, 0.20f, 0.68f, 12, col);
        DrawSphere({pos.x, by + 0.96f, pos.z}, 0.20f, trim);
        DrawSphereWires({pos.x, by + 0.96f, pos.z}, 0.20f, 6, 8, edge);
    } else if (a == 6) {
        DrawCylinder({pos.x, by + 0.16f, pos.z}, 0.32f, 0.22f, 0.78f, 12, col);
        DrawCube({pos.x, by + 1.11f, pos.z}, 0.10f, 0.28f, 0.10f, trim);
        DrawCube({pos.x, by + 1.14f, pos.z}, 0.26f, 0.08f, 0.08f, trim);
        DrawCubeWires({pos.x, by + 1.11f, pos.z}, 0.10f, 0.28f, 0.10f, edge);
    }
}

int main() {
#ifdef __ANDROID__
    InitWindow(0, 0, "3D Chess");
#else
    SetConfigFlags(FLAG_WINDOW_HIGHDPI | FLAG_VSYNC_HINT);
    InitWindow(900, 680, "3D Chess vs Groq");
#endif
    SetTargetFPS(60);
    rlSetClipPlanes(0.5, 50.0); // Fixes mobile 16-bit depth buffer tearing

    InitApiKey();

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
    std::string aiSource = "";

    Vector2 touchStart = { 0 };
    bool isDragging = false;

    while (!WindowShouldClose()) {
        // Apply completed background AI move safely on the main thread
        if (aiResultReady.load()) {
            aiResultReady.store(false);
            Move m;
            bool ok = false;
            std::string src;
            {
                std::lock_guard<std::mutex> lock(aiMutex);
                ok = aiResultOk;
                m = aiResultMove;
                src = aiResultSource;
            }
            if (ok && !gs.whiteTurn && !gameOver) {
                aiSource = src;
                ApplyMove(m.r1, m.c1, m.r2, m.c2, m.promo);
            }
        }

        float topPad = 20.0f;
#ifdef __ANDROID__
        topPad = 60.0f;
#endif
        Rectangle resetBtn = { 20, topPad + 75, 130, 50 };
        bool overHUD = promoPending || CheckCollisionPointRec(GetMousePosition(), resetBtn);

        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
            touchStart = GetMousePosition();
            isDragging = false;
        }

        // Smooth drag-only orbit
        bool rightDrag = IsMouseButtonDown(MOUSE_BUTTON_RIGHT);
        bool leftDrag = IsMouseButtonDown(MOUSE_BUTTON_LEFT) && !overHUD &&
                        Vector2Distance(GetMousePosition(), touchStart) > 12.0f;

        if (rightDrag || leftDrag) {
            if (leftDrag) isDragging = true;
            Vector2 d = GetMouseDelta();
            Vector3 offset = Vector3Subtract(cam.position, cam.target);
            offset = Vector3RotateByAxisAngle(offset, { 0, 1, 0 }, -d.x * 0.008f);
            cam.position = Vector3Add(cam.target, offset);
        }

        if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT) && !isDragging && !overHUD &&
            gs.whiteTurn && !gameOver && !aiThinking.load()) {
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
                        } else if (IsLegalMoveInCache(selR, selC, r, c)) {
                            if (IsPromotionMove(selR, selC, r)) {
                                promoPending = true;
                                promoR1 = selR; promoC1 = selC; promoR2 = r; promoC2 = c;
                                selR = selC = -1;
                            } else if (ApplyMove(selR, selC, r, c, 0)) {
                                selR = selC = -1;
                                if (!gameOver) StartAsyncAI();
                            }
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
            DrawCube({ 0.0f, -0.35f, 0.0f }, 8.4f, 0.20f, 8.4f, { 45, 34, 26, 255 });

            for (int r = 0; r < 8; r++) {
                for (int c = 0; c < 8; c++) {
                    Vector3 p = CellCenter(r, c);
                    bool light = (r + c) % 2 == 0;
                    Color sq = light ? Color{ 212, 198, 172, 255 } : Color{ 98, 72, 54, 255 };
                    if (r == selR && c == selC) sq = Color{ 90, 180, 255, 255 };
                    else if (selR != -1 && IsLegalMoveInCache(selR, selC, r, c)) sq = Color{ 100, 210, 120, 255 };

                    DrawCube({ p.x, -0.10f, p.z }, 0.98f, 0.20f, 0.98f, sq);

                    if (gs.b[r][c] != 0) {
                        DrawPiece3D(gs.b[r][c], { p.x, 0.08f, p.z });
                    }
                }
            }
        EndMode3D();

        // Crisp 2D piece badges
        for (int r = 0; r < 8; r++) {
            for (int c = 0; c < 8; c++) {
                int p = gs.b[r][c];
                if (p == 0) continue;
