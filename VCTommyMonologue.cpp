// VCTommyMonologue - GTA Vice City 1.0 PC (gta-vc.exe)
// Mostra uma legenda (texto do .ini) enquanto cada monologo do Tommy toca (audio\MONO_5.WAV ... MONO12.WAV),
// POR CIMA do fade preto, e remove a legenda quando a faixa termina.
//
// Como funciona (enderecos conferidos no gta-vc.exe 1.0):
//  * Deteccao: o jogo toca os monologos como streams WAV pela biblioteca Miles (mss32.dll). O mod intercepta, pela
//    tabela de importacao do exe (por NOME), AIL_open_stream / AIL_start_stream / AIL_pause_stream /
//    AIL_stream_status / AIL_close_stream. Ao abrir "MONO_n.WAV" ele guarda o stream; quando o jogo inicia a
//    reproducao, a legenda e ligada; quando o stream termina (ou e fechado), ela e desligada.
//  * Momento do desenho: a ordem de cada quadro e  CHud::Draw -> RenderFontBuffer -> FADE -> 0x005566E0 ->
//    RenderFontBuffer final. O mod desvia o call de 0x004A6138 (o 0x005566E0 de depois do fade): chama a rotina original
//    e desenha a legenda, que entra no buffer de fonte e e descarregada pelo RenderFontBuffer final (depois do fade).
//    (CHud::Draw nao serve: ele retorna sem desenhar em alguns estados da tela preta e descarrega antes do fade.)
//  * Aparencia: a legenda e desenhada com as MESMAS chamadas de CFont e os MESMOS parametros que o CHud::Draw usa para
//    as legendas do jogo (bloco de 0x0055AE58 a 0x0055B118): estilo de cutscene (fundo escuro, texto centralizado) quando
//    a flag do HUD escondido [0x007E46F5] esta ligada, e estilo normal do jogo (sombra preta) quando esta desligada.
//  * Compatibilidade: o texto e colocado em CHud::m_Message (0x00814F28) e impresso pelo alvo ATUAL do call de PrintString
//    de 0x0055B113 - o ponto que mods de legenda como o MobileSubtitlesVC interceptam (eles so agem quando o texto e o
//    CHud::m_Message). Assim esses mods tambem mudam posicao/tamanho/quebra de linha dos monologos.
//
// LOG: %TEMP%\VCTommyMonologue.log (igual aos outros mods); se a TEMP nao puder ser usada, ao lado do .asi.
//
// Compilar (x86, MSVC):  cl /nologo /O2 /MD /LD /W3 /D_CRT_SECURE_NO_WARNINGS VCTommyMonologue.cpp /Fe:VCTommyMonologue.asi /link /DLL

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BUILD_TAG "build 2026-12-10a (depois do fade, estilo nativo A/B, cadeia com MobileSubtitlesVC, opcao MobileSize)"

// ---------------- enderecos do gta-vc.exe 1.0 ----------------
static const DWORD ENTRY_RVA_VC10     = 0x267BF0;     // EntryPoint do gta-vc.exe 1.0
static const DWORD ADDR_HOOK_CALL     = 0x004A6138;   // call 0x005566E0 (desenhos depois do fade), antes do RenderFontBuffer final
static const DWORD ADDR_AFTERFADE     = 0x005566E0;
static const DWORD ADDR_SUBTITLE_CALL = 0x0055B113;   // call CFont::PrintString(x, y, CHud::m_Message) em CHud::Draw (alvo atual = cadeia de mods)
static const DWORD ADDR_PRINTSTRING   = 0x00551040;
static const DWORD ADDR_PRINT_BOTTOM  = 0x00551620;   // CFont::PrintStringFromBottom(x, y, wchar_t*) (usada pelo MobileSubtitlesVC)
static const DWORD ADDR_HUD_MESSAGE   = 0x00814F28;   // CHud::m_Message (wchar_t[256])
static const DWORD ADDR_HUDHIDDEN     = 0x007E46F5;   // flag que o CHud::Draw usa para escolher o estilo da legenda (cutscene x normal)
static const DWORD ADDR_SCREEN_W      = 0x009B48E4;   // largura da tela (int)
static const DWORD ADDR_SCREEN_H      = 0x009B48E8;   // altura da tela (int)
// rotinas de CFont usadas pelo CHud::Draw nas legendas (todas cdecl)
static const DWORD CF_A = 0x00550140, CF_B = 0x005500D0, CF_BGCOLOR = 0x005500A0, CF_C = 0x00550120, CF_D = 0x00550020;
static const DWORD CF_SHADOWPOS = 0x0054FF20, CF_DROPCOLOR = 0x0054FF30, CF_STYLE = 0x0054FFE0, CF_COLOR = 0x00550170;
static const DWORD CF_WRAP = 0x005500F0, CF_SCALE = 0x00550230;
// constantes (floats) do jogo usadas nas contas das legendas
static const DWORD K_Y448 = 0x00697A68, K_X640 = 0x00697A70, K_SX = 0x00697C28;
static const DWORD K_SY_A = 0x00697A80, K_WRAP_A = 0x00697C24, K_POSY_A = 0x00697BFC;                 // estilo de cutscene
static const DWORD K_SY_B = 0x00697C2C, K_8 = 0x00697C04, K_140 = 0x00697A88, K_20 = 0x00697AFC,
                   K_HALF = 0x00697A6C, K_2 = 0x00697A9C, K_105 = 0x00697BE0;                           // estilo normal

typedef void (__cdecl *Fn_v)(void);
typedef void (__cdecl *Fn_i)(int);
typedef void (__cdecl *Fn_rgba)(const unsigned char*);
typedef void (__cdecl *Fn_f)(float);
typedef void (__cdecl *Fn_ff)(float, float);
typedef void (__cdecl *Fn_print)(float, float, wchar_t*);

// ---------------- configuracao ----------------
static int cEnabled = 1, cExtraMs = 400, cDefaultMs = 8000, cHideWhenEnds = 1, cLog = 1;
static int cRespectOpt = 1;             // 1 = so mostra a legenda se a opcao Legendas do menu estiver ligada
static DWORD cOptAddr = 0x00869650;     // byte da opcao Legendas (Display Setup)
static int cMobile = 0;                 // 1 = mesmo tamanho/posicao do MobileSubtitlesVC
static float cMobMul = 1.0f, cMobWrap = 75.0f, cMobSX = 0.83f, cMobSY = 0.89f;
static float cNatSX = 0.60f, cNatSY = 0.74f, cNatY = 936.0f;   // estilo do jogo (sem Mobile) sob o Widescreen Fix
static const int MAX_MONO = 16;
static char g_text[MAX_MONO + 1][256];
static wchar_t g_wtext[256];            // texto da legenda (UTF-16, caracteres ASCII do jogo)
static bool g_showing = false;          // legenda ligada
static DWORD g_showUntil = 0;           // limite de seguranca (GetTickCount)

static char g_dir[MAX_PATH], g_iniPath[MAX_PATH], g_logPath[MAX_PATH], g_logFallback[MAX_PATH];
static DWORD g_t0 = 0;
static int g_logLines = 0;

static void Log(const char* fmt, ...)
{
    if (!cLog || g_logLines > 1500) return;
    char buf[1024];
    va_list ap; va_start(ap, fmt); _vsnprintf(buf, sizeof(buf) - 1, fmt, ap); va_end(ap);
    buf[sizeof(buf) - 1] = 0;
    FILE* f = fopen(g_logPath, "a");
    if (f)
    {
        DWORD t = GetTickCount() - g_t0;
        fprintf(f, "[+%lu.%03lus] %s\n", (unsigned long)(t / 1000), (unsigned long)(t % 1000), buf);
        if (++g_logLines > 1500) fprintf(f, "[log cortado: limite de linhas]\n");
        fclose(f);
    }
}

static int GetInt(const char* sec, const char* key, int def)
{
    return (int)GetPrivateProfileIntA(sec, key, def, g_iniPath);
}

static void BuildPaths(HMODULE self)
{
    char path[MAX_PATH] = { 0 };
    GetModuleFileNameA(self, path, MAX_PATH);
    strcpy(g_dir, path);
    char* s = strrchr(g_dir, '\\');
    if (s) s[1] = 0; else g_dir[0] = 0;
    char* dot = strrchr(path, '.');
    if (dot) *dot = 0;
    strcpy(g_iniPath, path); strcat(g_iniPath, ".ini");
    strcpy(g_logFallback, path); strcat(g_logFallback, ".log");
    strcpy(g_logPath, g_logFallback);
    char tmp[MAX_PATH] = { 0 };
    DWORD n = GetTempPathA(MAX_PATH, tmp);
    if (n > 0 && n < MAX_PATH - 40)
    {
        strcpy(g_logPath, tmp);
        if (g_logPath[strlen(g_logPath) - 1] != '\\') strcat(g_logPath, "\\");
        strcat(g_logPath, "VCTommyMonologue.log");
    }
}

static void ReadConfig()
{
    cEnabled      = GetInt("Settings", "Enabled", 1);
    cExtraMs      = GetInt("Settings", "ExtraTimeMs", 400);
    cDefaultMs    = GetInt("Settings", "DefaultDurationMs", 8000);
    cHideWhenEnds = GetInt("Settings", "HideWhenAudioEnds", 1);
    cLog          = GetInt("Log", "Log", 1);
    cRespectOpt   = GetInt("Settings", "RespectSubtitleOption", 1);
    {
        char ob[32];
        GetPrivateProfileStringA("Settings", "SubtitleOptionAddress", "0x00869650", ob, sizeof(ob), g_iniPath);
        char* sc = strchr(ob, ';'); if (sc) *sc = 0;
        DWORD v = (DWORD)strtoul(ob, NULL, 0);
        if (v >= 0x00400000 && v < 0x01000000) cOptAddr = v;
    }
    cMobile       = GetInt("Settings", "MobileSize", 0);
    char fb[64];
    GetPrivateProfileStringA("Settings", "MobileSizeMultiplier", "1.0", fb, sizeof(fb), g_iniPath);
    for (char* q = fb; *q; ++q) if (*q == ',') *q = '.';
    cMobMul = (float)atof(fb);
    if (cMobMul < 0.1f) cMobMul = 0.1f;
    GetPrivateProfileStringA("Settings", "MobileScaleX", "0.83", fb, sizeof(fb), g_iniPath);
    for (char* q = fb; *q; ++q) if (*q == ',') *q = '.';
    cMobSX = (float)atof(fb); if (cMobSX < 0.1f) cMobSX = 0.1f;
    GetPrivateProfileStringA("Settings", "MobileScaleY", "0.89", fb, sizeof(fb), g_iniPath);
    for (char* q = fb; *q; ++q) if (*q == ',') *q = '.';
    cMobSY = (float)atof(fb); if (cMobSY < 0.1f) cMobSY = 0.1f;
    GetPrivateProfileStringA("Settings", "NativeScaleX", "0.60", fb, sizeof(fb), g_iniPath);
    for (char* q = fb; *q; ++q) if (*q == ',') *q = '.';
    cNatSX = (float)atof(fb); if (cNatSX < 0.1f) cNatSX = 0.1f;
    GetPrivateProfileStringA("Settings", "NativeScaleY", "0.74", fb, sizeof(fb), g_iniPath);
    for (char* q = fb; *q; ++q) if (*q == ',') *q = '.';
    cNatSY = (float)atof(fb); if (cNatSY < 0.1f) cNatSY = 0.1f;
    GetPrivateProfileStringA("Settings", "NativePosY", "936", fb, sizeof(fb), g_iniPath);
    for (char* q = fb; *q; ++q) if (*q == ',') *q = '.';
    cNatY = (float)atof(fb);
    GetPrivateProfileStringA("Settings", "MobileWrapPercent", "75", fb, sizeof(fb), g_iniPath);
    for (char* q = fb; *q; ++q) if (*q == ',') *q = '.';
    cMobWrap = (float)atof(fb);
    if (cMobWrap < 0.0f) cMobWrap = 0.0f;
    if (cMobWrap > 100.0f) cMobWrap = 100.0f;
    for (int i = 1; i <= MAX_MONO; i++)
    {
        char key[32];
        sprintf(key, "Monologue%d", i);
        g_text[i][0] = 0;
        GetPrivateProfileStringA("Monologues", key, "", g_text[i], sizeof(g_text[i]), g_iniPath);
    }
}

// ---------------- stream rastreado ----------------
struct Tracked { void* h; int mono; bool shown; bool used; };
static Tracked g_tr[8];
static int g_trNext = 0;
static void* g_activeHandle = NULL;
static bool g_gameOk = false;

static Tracked* FindTracked(void* h)
{
    for (int i = 0; i < 8; i++) if (g_tr[i].used && g_tr[i].h == h) return &g_tr[i];
    return NULL;
}

// "...\AUDIO\MONO_5.WAV" -> 5 ; "MONO10.WAV" -> 10 ; senao 0
static int MonoNumber(const char* path)
{
    if (!path) return 0;
    const char* name = path;
    for (const char* p = path; *p; ++p) if (*p == '\\' || *p == '/') name = p + 1;
    if (_strnicmp(name, "MONO", 4) != 0) return 0;
    const char* p = name + 4;
    if (*p == '_') ++p;
    int n = 0, digits = 0;
    while (*p >= '0' && *p <= '9') { n = n * 10 + (*p - '0'); ++p; ++digits; }
    if (!digits || n < 1 || n > MAX_MONO) return 0;
    if (_strnicmp(p, ".WAV", 4) != 0) return 0;
    return n;
}

// ---------------- funcoes do jogo ----------------
static Fn_v g_origAfterFade = NULL;
static float RdF(DWORD addr) { return *(volatile float*)addr; }

static void HideSubtitle(const char* why)
{
    if (g_showing) Log("legenda removida (%s).", why);
    g_showing = false;
    g_activeHandle = NULL;
}

// Replica o bloco de legendas do CHud::Draw (0x0055AE58..0x0055B118) e imprime pelo alvo atual do call de PrintString.
static void DrawSubtitle()
{
    const int W = *(volatile int*)ADDR_SCREEN_W, H = *(volatile int*)ADDR_SCREEN_H;
    if (W <= 0 || H <= 0 || !g_wtext[0]) return;
    const float fW = (float)W, fH = (float)H;
    const float a = fW * RdF(K_X640);        // largura / 640
    const float b = fH * RdF(K_Y448);        // altura / 448

    // preparo comum aos dois estilos
    ((Fn_v)CF_A)();
    ((Fn_v)CF_B)();
    const unsigned char bg[4] = { 0, 0, 0, 0x80 };
    ((Fn_rgba)CF_BGCOLOR)(bg);
    ((Fn_v)CF_C)();
    ((Fn_v)CF_D)();
    ((Fn_i)CF_SHADOWPOS)(0);
    ((Fn_i)CF_STYLE)(1);
    const unsigned char col[4] = { 0xE1, 0xE1, 0xE1, 0xFF };
    ((Fn_rgba)CF_COLOR)(col);

    float x, y;
    if (*(volatile BYTE*)ADDR_HUDHIDDEN != 0)
    {
        // estilo de cutscene
        ((Fn_f)CF_WRAP)(fW - a * RdF(K_WRAP_A));
        ((Fn_ff)CF_SCALE)(a * RdF(K_SX) * cNatSX, b * RdF(K_SY_A) * cNatSY);
        x = (float)(W >> 1);
        y = (cNatY > 0.0f) ? fH * cNatY / 1080.0f : fH - b * RdF(K_POSY_A);
    }
    else
    {
        // estilo normal do jogo (sombra preta)
        ((Fn_i)CF_SHADOWPOS)(2);
        const unsigned char drop[4] = { 0, 0, 0, 0xFF };
        ((Fn_rgba)CF_DROPCOLOR)(drop);
        ((Fn_ff)CF_SCALE)(a * RdF(K_SX) * cNatSX, b * RdF(K_SY_B) * cNatSY);
        const float k8 = RdF(K_8), k140 = RdF(K_140), k20 = RdF(K_20);
        const float wrap = fW - (k20 + k8 + (k140 + k8)) * a;        // W - 176 * (W/640)
        ((Fn_f)CF_WRAP)(wrap);
        x = wrap * RdF(K_HALF) + (k140 + k8) * a;                    // centro do bloco: W/2 + 60 * (W/640)
        y = fH - (RdF(K_105) + RdF(K_2)) * b;                        // H - 107 * (H/448)
    }

    // Opcao MobileSize: mesmos numeros do MobileSubtitlesVC (aplicados direto aqui, com ou sem aquele mod instalado):
    // centralizado, escala X = 1.25 * m / 1080 e Y = 2.35 * m / 1080 (m = menor lado da tela), base do texto 60 px
    // (a 1080p) acima da borda inferior, impresso com PrintStringFromBottom; quebra de linha em MobileWrapPercent % da largura.
    if (cMobile)
    {
        const float m = (fW < fH) ? fW : fH;
        ((Fn_v)CF_C)();                                                   // centralizado
        if (cMobWrap > 0.0f) ((Fn_f)CF_WRAP)(fW * cMobWrap / 100.0f);
        ((Fn_ff)CF_SCALE)(m * 1.25f / 1080.0f * cMobMul * cMobSX, m * 2.35f / 1080.0f * cMobMul * cMobSY);
        ((Fn_print)ADDR_PRINT_BOTTOM)(fW * 0.5f, fH - m * 60.0f / 1080.0f, g_wtext);
        ((Fn_i)CF_SHADOWPOS)(0);
        return;
    }

    // texto em CHud::m_Message + alvo ATUAL do call de PrintString do CHud::Draw (cadeia com MobileSubtitlesVC etc.)
    wchar_t saved[256];
    memcpy(saved, (const void*)ADDR_HUD_MESSAGE, sizeof(saved));
    memcpy((void*)ADDR_HUD_MESSAGE, g_wtext, sizeof(g_wtext));
    const BYTE* site = (const BYTE*)ADDR_SUBTITLE_CALL;
    DWORD target = ADDR_PRINTSTRING;
    if (site[0] == 0xE8) target = ADDR_SUBTITLE_CALL + 5 + *(const DWORD*)(site + 1);
    __try { ((Fn_print)target)(x, y, (wchar_t*)ADDR_HUD_MESSAGE); }
    __finally { memcpy((void*)ADDR_HUD_MESSAGE, saved, sizeof(saved)); }
    ((Fn_i)CF_SHADOWPOS)(0);
}

// desvio do call 0x005566E0 (depois do fade): chama o original e desenha a legenda
static void __cdecl hkAfterFade(void)
{
    g_origAfterFade();
    // opcao Legendas do menu: vale a cada quadro (se alternar durante o monologo, mostra/esconde na hora)
    static int s_lastOpt = -1;
    int opt = 1;
    __try { opt = *(volatile BYTE*)cOptAddr != 0 ? 1 : 0; } __except (EXCEPTION_EXECUTE_HANDLER) { opt = 1; }
    if (opt != s_lastOpt) { Log("opcao Legendas do menu: %s (byte em 0x%08X)", opt ? "LIGADA" : "DESLIGADA", (unsigned)cOptAddr); s_lastOpt = opt; }
    if (!g_showing) return;
    if (cRespectOpt && !opt) return;      // legendas desligadas no menu: nao desenha (o tempo continua correndo)
    if ((int)(GetTickCount() - g_showUntil) > 0) { HideSubtitle("tempo limite"); return; }
    __try { DrawSubtitle(); }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        static bool once = false;
        if (!once) { once = true; Log("ERRO: excecao ao desenhar a legenda; desligando."); }
        g_showing = false;
    }
}

// ---------------- funcoes originais do Miles ----------------
typedef void* (__stdcall *fnOpen)(void*, const char*, int);
typedef int   (__stdcall *fnStart)(void*);
typedef void  (__stdcall *fnPause)(void*, int);
typedef int   (__stdcall *fnStatus)(void*);
typedef void  (__stdcall *fnClose)(void*);
typedef void  (__stdcall *fnMsPos)(void*, int*, int*);
static fnOpen oOpen; static fnStart oStart; static fnPause oPause; static fnStatus oStatus; static fnClose oClose; static fnMsPos oMsPos;

static void ShowSubtitle(void* h, Tracked* t)
{
    t->shown = true;
    const char* src = g_text[t->mono];
    if (!src[0]) { Log("MONO_%d iniciou, mas Monologue%d esta vazio no .ini (sem legenda).", t->mono, t->mono); return; }
    if (!g_gameOk) { Log("MONO_%d iniciou, mas os desvios de desenho nao estao ativos (sem legenda).", t->mono); return; }

    int total = 0, cur = 0;
    __try { if (oMsPos) oMsPos(h, &total, &cur); } __except (EXCEPTION_EXECUTE_HANDLER) { total = 0; }
    int dur = (total > 0 && total >= cur) ? (total - cur) : cDefaultMs;
    if (dur < 500) dur = cDefaultMs;

    // Converte o texto do .ini em codigos da fonte do jogo (1 byte = 1 caractere, tabela Windows-1252:
    // z-caron=0x9E, til=0x98, s-caron=0x9A, cent=0xA2, barra-quebrada=0xA6, ordinal-fem=0xAA).
    // Aceita .ini em UTF-8 (decodifica e converte para 1252) ou em ANSI (usa os bytes como estao).
    int i = 0;
    {
        wchar_t uw[256];
        int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, src, -1, uw, 256);
        if (n > 0) {
            for (int k = 0; k < n - 1 && i < 255; ++k) {
                wchar_t c = uw[k];
                if (c == 0xFEFF) continue;
                if (c < 0x80 || (c >= 0xA0 && c < 0x100)) { g_wtext[i++] = c; continue; }
                char b = 0; BOOL bad = FALSE;
                int r = WideCharToMultiByte(1252, 0, &c, 1, &b, 1, NULL, &bad);
                g_wtext[i++] = (r == 1 && !bad) ? (wchar_t)(unsigned char)b : (wchar_t)'?';
            }
        } else {
            for (; src[i] && i < 255; ++i) g_wtext[i] = (wchar_t)(unsigned char)src[i];
        }
    }
    g_wtext[i] = 0;

    g_showUntil = GetTickCount() + (DWORD)(dur + cExtraMs + 1500);   // limite de seguranca
    g_activeHandle = h;
    g_showing = true;
    Log("MONO_%d tocando: legenda ligada (audio %d/%d ms): %s", t->mono, cur, total, src);
}

static void OnPlay(void* h)
{
    Tracked* t = FindTracked(h);
    if (!t || t->shown) return;
    ShowSubtitle(h, t);
}

static void* __stdcall hOpen(void* dig, const char* fn, int mem)
{
    void* h = oOpen(dig, fn, mem);
    int n = MonoNumber(fn);
    if (n && h)
    {
        Tracked* t = FindTracked(h);
        if (!t) { t = &g_tr[g_trNext]; g_trNext = (g_trNext + 1) % 8; }
        t->h = h; t->mono = n; t->shown = false; t->used = true;
        Log("stream aberto: %s (MONO_%d, handle %p)", fn, n, h);
    }
    return h;
}
static int __stdcall hStart(void* h)
{
    int r = oStart(h);
    Tracked* t = FindTracked(h);
    if (t) Log("AIL_start_stream em MONO_%d", t->mono);
    OnPlay(h);
    return r;
}
static void __stdcall hPause(void* h, int on)
{
    oPause(h, on);
    if (!on) { Tracked* t = FindTracked(h); if (t) Log("AIL_pause_stream(0) em MONO_%d", t->mono); OnPlay(h); }
}
static int __stdcall hStatus(void* h)
{
    int s = oStatus(h);
    if (h && h == g_activeHandle && (s == 1 || s == 2))      // SMP_FREE / SMP_DONE: a faixa terminou
    {
        Tracked* t = FindTracked(h);
        Log("MONO_%d terminou (status %d).", t ? t->mono : 0, s);
        HideSubtitle("audio terminou");
    }
    return s;
}
static void __stdcall hClose(void* h)
{
    Tracked* t = FindTracked(h);
    if (t)
    {
        Log("stream fechado: MONO_%d", t->mono);
        if (h == g_activeHandle) HideSubtitle("stream fechado");
        t->used = false;
    }
    oClose(h);
}

// ---------------- IAT por nome ----------------
static bool PatchImport(HMODULE exe, const char* dllPrefix, const char* name, void* hook, void** orig)
{
    BYTE* base = (BYTE*)exe;
    IMAGE_DOS_HEADER* dos = (IMAGE_DOS_HEADER*)base;
    IMAGE_NT_HEADERS* nt = (IMAGE_NT_HEADERS*)(base + dos->e_lfanew);
    DWORD rva = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    if (!rva) return false;
    for (IMAGE_IMPORT_DESCRIPTOR* d = (IMAGE_IMPORT_DESCRIPTOR*)(base + rva); d->Name; ++d)
    {
        const char* dll = (const char*)(base + d->Name);
        if (_strnicmp(dll, dllPrefix, strlen(dllPrefix)) != 0) continue;
        DWORD oft = d->OriginalFirstThunk ? d->OriginalFirstThunk : d->FirstThunk;
        IMAGE_THUNK_DATA* names = (IMAGE_THUNK_DATA*)(base + oft);
        IMAGE_THUNK_DATA* iat = (IMAGE_THUNK_DATA*)(base + d->FirstThunk);
        for (; names->u1.AddressOfData; ++names, ++iat)
        {
            if (names->u1.Ordinal & 0x80000000) continue;
            IMAGE_IMPORT_BY_NAME* ibn = (IMAGE_IMPORT_BY_NAME*)(base + names->u1.AddressOfData);
            if (strcmp((const char*)ibn->Name, name) != 0) continue;
            *orig = (void*)iat->u1.Function;
            if (!hook) return true;                 // so leitura
            DWORD old;
            if (!VirtualProtect(&iat->u1.Function, sizeof(void*), PAGE_READWRITE, &old)) return false;
            iat->u1.Function = (DWORD)(DWORD_PTR)hook;
            VirtualProtect(&iat->u1.Function, sizeof(void*), old, &old);
            return true;
        }
    }
    return false;
}

// troca o alvo de um "call rel32" e devolve o alvo anterior (0 = falhou); cadeia com outros mods que ja desviaram o call
static DWORD PatchCall(DWORD site, void* hook, DWORD expectedTarget, const char* what)
{
    BYTE* p = (BYTE*)site;
    if (p[0] != 0xE8) { Log("ERRO: %s: 0x%08X nao e um 'call' (byte 0x%02X).", what, (unsigned)site, p[0]); return 0; }
    DWORD target = site + 5 + *(DWORD*)(p + 1);
    if (target != expectedTarget)
        Log("%s: call em 0x%08X aponta para 0x%08X (esperado 0x%08X): outro mod ja desviou; entrando na cadeia.", what, (unsigned)site, (unsigned)target, (unsigned)expectedTarget);
    DWORD old;
    if (!VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &old)) { Log("ERRO: VirtualProtect falhou em 0x%08X.", (unsigned)site); return 0; }
    *(DWORD*)(p + 1) = (DWORD)(DWORD_PTR)hook - (site + 5);
    VirtualProtect(p, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, 5);
    return target;
}

static bool CheckGame()
{
    HMODULE exe = GetModuleHandleA(NULL);
    IMAGE_DOS_HEADER* dos = (IMAGE_DOS_HEADER*)exe;
    IMAGE_NT_HEADERS* nt = (IMAGE_NT_HEADERS*)((BYTE*)exe + dos->e_lfanew);
    DWORD ep = nt->OptionalHeader.AddressOfEntryPoint;
    bool exeOk = (ep == ENTRY_RVA_VC10);
    Log("exe: EntryPointRVA=0x%X (%s)", (unsigned)ep, exeOk ? "gta-vc.exe 1.0 confere" : "NAO e o gta-vc.exe 1.0");
    if (!exeOk) return false;
    DWORD t = PatchCall(ADDR_HOOK_CALL, (void*)hkAfterFade, ADDR_AFTERFADE, "depois do fade");
    if (!t) return false;
    g_origAfterFade = (Fn_v)t;
    BYTE* sc = (BYTE*)ADDR_SUBTITLE_CALL;
    DWORD st = (sc[0] == 0xE8) ? (ADDR_SUBTITLE_CALL + 5 + *(DWORD*)(sc + 1)) : 0;
    Log("desvio instalado em 0x%08X (original 0x%08X). Alvo atual do PrintString da legenda em 0x%08X: 0x%08X%s.",
        (unsigned)ADDR_HOOK_CALL, (unsigned)t, (unsigned)ADDR_SUBTITLE_CALL, (unsigned)st,
        st == ADDR_PRINTSTRING ? " (original do jogo)" : " (outro mod de legenda na cadeia)");
    return true;
}

static void Init(HMODULE self)
{
    BuildPaths(self);
    g_t0 = GetTickCount();
    ReadConfig();
    if (cLog)
    {
        FILE* f = fopen(g_logPath, "w");
        if (f) fclose(f);
        else { strcpy(g_logPath, g_logFallback); f = fopen(g_logPath, "w"); if (f) fclose(f); }
    }
    SYSTEMTIME st; GetLocalTime(&st);
    Log("=== VCTommyMonologue.asi iniciado em %04d-%02d-%02d %02d:%02d:%02d ===", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    Log("%s", BUILD_TAG);
    Log("log: %s", g_logPath);
    Log("ini: %s", g_iniPath);
    Log("[Settings] Enabled=%d ExtraTimeMs=%d DefaultDurationMs=%d HideWhenAudioEnds=%d", cEnabled, cExtraMs, cDefaultMs, cHideWhenEnds);
    Log("MobileScale X=%.2f Y=%.2f", cMobSX, cMobSY);
    Log("MobileSize=%d MobileSizeMultiplier=%.2f MobileWrapPercent=%.0f", cMobile, cMobMul, cMobWrap);
    int filled = 0;
    for (int i = 1; i <= MAX_MONO; i++) if (g_text[i][0]) { filled++; Log("Monologue%d = %s", i, g_text[i]); }
    Log("%d texto(s) de monologo carregado(s).", filled);
    if (!cEnabled) { Log("Enabled=0: mod desligado."); return; }

    g_gameOk = CheckGame();
    HMODULE exe = GetModuleHandleA(NULL);
    bool a = PatchImport(exe, "mss32", "_AIL_open_stream@12", (void*)hOpen, (void**)&oOpen);
    bool b = PatchImport(exe, "mss32", "_AIL_start_stream@4", (void*)hStart, (void**)&oStart);
    bool c = PatchImport(exe, "mss32", "_AIL_pause_stream@8", (void*)hPause, (void**)&oPause);
    bool d = PatchImport(exe, "mss32", "_AIL_stream_status@4", (void*)hStatus, (void**)&oStatus);
    bool e = PatchImport(exe, "mss32", "_AIL_close_stream@4", (void*)hClose, (void**)&oClose);
    void* msPos = NULL;
    bool f2 = PatchImport(exe, "mss32", "_AIL_stream_ms_position@12", NULL, &msPos);   // hook NULL: so le o endereco original
    oMsPos = (fnMsPos)msPos;
    Log("importacoes do Miles: open=%d start=%d pause=%d status=%d close=%d ms_position=%d", a, b, c, d, e, f2);
    if (!(a && b && c && d && e))
    {
        Log("ERRO: nao foi possivel interceptar todas as funcoes do Miles; o mod pode nao funcionar.");
        return;
    }
    Log("inicializacao concluida.");
}

BOOL APIENTRY DllMain(HMODULE hMod, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(hMod);
        Init(hMod);
    }
    return TRUE;
}
