/*
 * NoteTalk - a Notepad-style workbench for the SoftVoice synthesizer.
 * See README.md for the features and implementation notes.
 */
#define WIN32_LEAN_AND_MEAN
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <mmsystem.h>
#include <process.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "resource.h"
#include "../src/svtts.h"

/* Visual C++ 6 ships headers that predate the Win64 pointer-sized types and
 * a few later constants; supply them when the Platform SDK did not.  (64-bit
 * headers always have them, GetWindowLongPtrA as a function, not a macro.) */
#if !defined(GetWindowLongPtrA) && !defined(_WIN64)
typedef long LONG_PTR;
typedef unsigned long DWORD_PTR;
#define GetWindowLongPtrA GetWindowLongA
#define SetWindowLongPtrA SetWindowLongA
#endif
#ifndef DWLP_USER
#define DWLP_USER DWL_USER
#endif
#ifndef INVALID_FILE_ATTRIBUTES
#define INVALID_FILE_ATTRIBUTES ((DWORD)-1)
#endif

#define APP_NAME        "NoteTalk"
#define REG_KEY         "Software\\SVTTS\\NoteTalk"
#define WM_APP_SPEECHEND (WM_APP + 1)
#define MAX_QUEUED      24          /* wave buffers in flight (~9 s) */
#define SAMPLE_TEXT     "This is a test."
#define MAX_RECENT      8           /* entries in File > Recent Files */
#define RECENT_POS      10          /* position of that submenu in File */

/* ------------------------------------------------------------------ */
/* globals                                                              */

static HINSTANCE g_inst;
static HWND g_hwnd, g_edit, g_toolbar, g_status, g_find;
static HACCEL g_accel;
static HFONT g_font;
static LOGFONTA g_logfont;
static BOOL g_wrap = TRUE;
static BOOL g_phonemes;             /* the document is phonemes, not English */
static BOOL g_showToolbar = TRUE, g_showStatus = TRUE;
static char g_path[MAX_PATH];
static SvVoice *g_voice;            /* current voice settings */
static int g_personality = SV_PERSONALITY_MALE;   /* last personality chosen */
static UINT g_findmsg;
static FINDREPLACEA g_fr;
static char g_findtext[256];
static char g_replacetext[256];
static BOOL g_findIsReplace;            /* g_find is the Replace dialog */
static char g_recent[MAX_RECENT][MAX_PATH]; /* most recent first */
static int g_nrecent;
static HGLOBAL g_devmode, g_devnames;   /* printer chosen in Print / Print Setup */

typedef struct {
    BOOL active;                    /* a narration is in progress */
    BOOL paused;
    HWAVEOUT wo;
    HANDLE thread;
    SvVoice *voice;                 /* private copy for the worker */
    char *text;
    BOOL phonemes;                  /* text is a phoneme string */
    volatile LONG queued;           /* buffers handed to waveOut */
    volatile LONG finished;         /* worker has returned */
    volatile LONG aborting;
    int rc;                         /* sv_speak/sv_narrate result */
    CRITICAL_SECTION lock;
} Player;
static Player g_play;

static void UpdateUI(void);
static void SetStatus(const char *s);

/* ------------------------------------------------------------------ */
/* small helpers                                                        */

static void ErrorBox(const char *fmt, const char *arg)
{
    char buf[MAX_PATH + 256];
    sprintf(buf, fmt, arg ? arg : "");
    MessageBoxA(g_hwnd, buf, APP_NAME, MB_OK | MB_ICONEXCLAMATION);
}

static char *GetEditText(int *len)
{
    int n = GetWindowTextLengthA(g_edit);
    char *s = (char *)malloc((size_t)n + 1);
    if (!s) return NULL;
    GetWindowTextA(g_edit, s, n + 1);
    s[n] = 0;
    if (len) *len = n;
    return s;
}

/* text of the selection, or of the whole document if nothing is selected */
static char *GetSpeechText(void)
{
    DWORD a = 0, b = 0;
    int n;
    char *s = GetEditText(&n);
    if (!s) return NULL;
    SendMessageA(g_edit, EM_GETSEL, (WPARAM)&a, (LPARAM)&b);
    if (b > a && (int)b <= n) {
        memmove(s, s + a, b - a);
        s[b - a] = 0;
    }
    return s;
}

/* the phoneme parser takes no line breaks or tabs: make them spaces */
static void PhonemeSpaces(char *s)
{
    for (; *s; s++)
        if (*s == '\r' || *s == '\n' || *s == '\t') *s = ' ';
}

static const char *BaseName(const char *p)
{
    const char *q = strrchr(p, '\\');
    return q ? q + 1 : p;
}

static void UpdateTitle(void)
{
    char t[MAX_PATH + 32];
    sprintf(t, "%s - %s", g_path[0] ? BaseName(g_path) : "Untitled", APP_NAME);
    SetWindowTextA(g_hwnd, t);
}

/* ------------------------------------------------------------------ */
/* settings                                                             */

static void LoadSettings(void)
{
    HKEY k;
    DWORD sz, type;
    SvVoiceInfo vi;
    DWORD dw;
    if (RegOpenKeyExA(HKEY_CURRENT_USER, REG_KEY, 0, KEY_READ, &k) != ERROR_SUCCESS) return;
    sz = sizeof vi;
    if (RegQueryValueExA(k, "Voice", NULL, &type, (BYTE *)&vi, &sz) == ERROR_SUCCESS &&
        type == REG_BINARY && sz == sizeof vi)
        sv_set_voice_info(g_voice, &vi, sizeof vi);
    sz = sizeof dw;
    if (RegQueryValueExA(k, "Personality", NULL, &type, (BYTE *)&dw, &sz) == ERROR_SUCCESS && dw < SV_PERSONALITY_COUNT)
        g_personality = (int)dw;
    sz = sizeof dw;
    if (RegQueryValueExA(k, "SpeakMode", NULL, &type, (BYTE *)&dw, &sz) == ERROR_SUCCESS)
        sv_set_speaking_mode(g_voice, (int)dw);
    sz = sizeof dw;
    if (RegQueryValueExA(k, "WordWrap", NULL, &type, (BYTE *)&dw, &sz) == ERROR_SUCCESS)
        g_wrap = dw != 0;
    sz = sizeof dw;
    if (RegQueryValueExA(k, "Phonemes", NULL, &type, (BYTE *)&dw, &sz) == ERROR_SUCCESS)
        g_phonemes = dw != 0;
    sz = sizeof dw;
    if (RegQueryValueExA(k, "Toolbar", NULL, &type, (BYTE *)&dw, &sz) == ERROR_SUCCESS)
        g_showToolbar = dw != 0;
    sz = sizeof dw;
    if (RegQueryValueExA(k, "StatusBar", NULL, &type, (BYTE *)&dw, &sz) == ERROR_SUCCESS)
        g_showStatus = dw != 0;
    sz = sizeof g_logfont;
    RegQueryValueExA(k, "Font", NULL, &type, (BYTE *)&g_logfont, &sz);
    RegCloseKey(k);
}

/* ------------------------------------------------------------------ */
/* recent files                                                         */

static void LoadRecent(void)
{
    HKEY k;
    int i;
    g_nrecent = 0;
    if (RegOpenKeyExA(HKEY_CURRENT_USER, REG_KEY "\\Recent", 0, KEY_READ, &k) != ERROR_SUCCESS) return;
    for (i = 0; i < MAX_RECENT; i++) {
        char name[16];
        DWORD sz = MAX_PATH - 1, type;
        char *p = g_recent[g_nrecent];
        sprintf(name, "File%d", i + 1);
        if (RegQueryValueExA(k, name, NULL, &type, (BYTE *)p, &sz) != ERROR_SUCCESS ||
            type != REG_SZ || sz < 2)
            continue;
        p[sz] = 0;
        g_nrecent++;
    }
    RegCloseKey(k);
}

static void SaveRecent(void)
{
    HKEY k;
    int i;
    if (RegCreateKeyExA(HKEY_CURRENT_USER, REG_KEY "\\Recent", 0, NULL, 0, KEY_WRITE, NULL, &k, NULL) != ERROR_SUCCESS)
        return;
    for (i = 0; i < MAX_RECENT; i++) {
        char name[16];
        sprintf(name, "File%d", i + 1);
        if (i < g_nrecent)
            RegSetValueExA(k, name, 0, REG_SZ, (const BYTE *)g_recent[i], (DWORD)strlen(g_recent[i]) + 1);
        else
            RegDeleteValueA(k, name);
    }
    RegCloseKey(k);
}

/* menu label: "&1 path", with '&' doubled and long paths shortened */
static void RecentLabel(char *out, int i, const char *path)
{
    char shown[MAX_PATH + 8];
    const char *s;
    char *o;
    size_t n = strlen(path);
    if (n > 60)
        sprintf(shown, "%.3s...%s", path, path + n - 54);   /* "C:\...tail" */
    else
        strcpy(shown, path);
    o = out + sprintf(out, i < 9 ? "&%d " : "%d ", i + 1);
    for (s = shown; *s; s++) {
        if (*s == '&') *o++ = '&';
        *o++ = *s;
    }
    *o = 0;
}

static void BuildRecentMenu(void)
{
    HMENU sub = GetSubMenu(GetSubMenu(GetMenu(g_hwnd), 0), RECENT_POS);
    int i;
    if (!sub) return;
    while (GetMenuItemCount(sub) > 0) DeleteMenu(sub, 0, MF_BYPOSITION);
    if (!g_nrecent) {
        AppendMenuA(sub, MF_STRING | MF_GRAYED, IDM_MRUEMPTY, "(empty)");
        return;
    }
    for (i = 0; i < g_nrecent; i++) {
        char t[2 * MAX_PATH + 16];
        RecentLabel(t, i, g_recent[i]);
        AppendMenuA(sub, MF_STRING, (UINT_PTR)(IDM_MRU0 + i), t);
    }
    AppendMenuA(sub, MF_SEPARATOR, 0, NULL);
    AppendMenuA(sub, MF_STRING, IDM_MRUCLEAR, "&Clear Recent Files");
}

static void RemoveRecent(int i)
{
    if (i < 0 || i >= g_nrecent) return;
    memmove(g_recent[i], g_recent[i + 1], (size_t)(g_nrecent - i - 1) * MAX_PATH);
    g_nrecent--;
}

/* move (or insert) a file at the top of the list */
static void AddRecent(const char *path)
{
    char full[MAX_PATH];
    int i;
    DWORD n = GetFullPathNameA(path, MAX_PATH, full, NULL);
    if (n == 0 || n >= MAX_PATH) return;
    for (i = 0; i < g_nrecent; i++)
        if (!_stricmp(g_recent[i], full)) { RemoveRecent(i); break; }
    if (g_nrecent == MAX_RECENT) g_nrecent--;
    memmove(g_recent[1], g_recent[0], (size_t)g_nrecent * MAX_PATH);
    strcpy(g_recent[0], full);
    g_nrecent++;
    SaveRecent();
    BuildRecentMenu();
}

static void ClearRecent(void)
{
    g_nrecent = 0;
    SaveRecent();
    BuildRecentMenu();
}

static void SaveSettings(void)
{
    HKEY k;
    SvVoiceInfo vi;
    DWORD dw;
    if (RegCreateKeyExA(HKEY_CURRENT_USER, REG_KEY, 0, NULL, 0, KEY_WRITE, NULL, &k, NULL) != ERROR_SUCCESS)
        return;
    sv_get_voice_info(g_voice, SV_VOICE_CURRENT, &vi, sizeof vi);
    RegSetValueExA(k, "Voice", 0, REG_BINARY, (const BYTE *)&vi, sizeof vi);
    dw = (DWORD)g_personality;
    RegSetValueExA(k, "Personality", 0, REG_DWORD, (const BYTE *)&dw, sizeof dw);
    dw = (DWORD)sv_get_param(g_voice, SV_PARAM_SPEAKMODE);
    RegSetValueExA(k, "SpeakMode", 0, REG_DWORD, (const BYTE *)&dw, sizeof dw);
    dw = g_wrap ? 1 : 0;
    RegSetValueExA(k, "WordWrap", 0, REG_DWORD, (const BYTE *)&dw, sizeof dw);
    dw = g_phonemes ? 1 : 0;
    RegSetValueExA(k, "Phonemes", 0, REG_DWORD, (const BYTE *)&dw, sizeof dw);
    dw = g_showToolbar ? 1 : 0;
    RegSetValueExA(k, "Toolbar", 0, REG_DWORD, (const BYTE *)&dw, sizeof dw);
    dw = g_showStatus ? 1 : 0;
    RegSetValueExA(k, "StatusBar", 0, REG_DWORD, (const BYTE *)&dw, sizeof dw);
    RegSetValueExA(k, "Font", 0, REG_BINARY, (const BYTE *)&g_logfont, sizeof g_logfont);
    RegCloseKey(k);
}

/* ------------------------------------------------------------------ */
/* playback                                                             */

/* engine sink, called on the worker thread */
static void PlaySink(void *user, const unsigned char *pcm, long n)
{
    Player *p = (Player *)user;
    WAVEHDR *h;
    while (!p->aborting && p->queued >= MAX_QUEUED) Sleep(15);
    EnterCriticalSection(&p->lock);
    if (!p->aborting) {
        h = (WAVEHDR *)malloc(sizeof *h + (size_t)n);
        if (h) {
            memset(h, 0, sizeof *h);
            h->lpData = (LPSTR)(h + 1);
            h->dwBufferLength = (DWORD)n;
            memcpy(h->lpData, pcm, (size_t)n);
            if (waveOutPrepareHeader(p->wo, h, sizeof *h) == MMSYSERR_NOERROR) {
                InterlockedIncrement((LONG *)&p->queued);
                if (waveOutWrite(p->wo, h, sizeof *h) != MMSYSERR_NOERROR) {
                    waveOutUnprepareHeader(p->wo, h, sizeof *h);
                    InterlockedDecrement((LONG *)&p->queued);
                    free(h);
                }
            } else
                free(h);
        }
    }
    LeaveCriticalSection(&p->lock);
}

static unsigned __stdcall PlayThread(void *arg)
{
    Player *p = (Player *)arg;
    p->rc = p->phonemes ? sv_narrate(p->voice, p->text, PlaySink, p)
                        : sv_speak(p->voice, p->text, PlaySink, p);
    InterlockedExchange((LONG *)&p->finished, 1);
    PostMessageA(g_hwnd, WM_APP_SPEECHEND, 0, 0);
    return 0;
}

/* release everything once the worker is done and all buffers came back */
static void PlayCheckFinished(void)
{
    Player *p = &g_play;
    int rc;
    if (!p->active || !p->finished || p->queued > 0) return;
    WaitForSingleObject(p->thread, INFINITE);
    rc = p->aborting ? 0 : p->rc;   /* a user stop is not an error */
    CloseHandle(p->thread);
    waveOutClose(p->wo);
    sv_close(p->voice);
    free(p->text);
    p->thread = NULL; p->voice = NULL; p->text = NULL; p->wo = NULL;
    p->active = FALSE;
    p->paused = FALSE;
    SetStatus("Stopped.");
    UpdateUI();
    if (rc > 0) ErrorBox("Speech error: %s", sv_error_text(rc));
}

static void PlayBufferDone(WAVEHDR *h)
{
    waveOutUnprepareHeader(g_play.wo, h, sizeof *h);
    free(h);
    InterlockedDecrement((LONG *)&g_play.queued);
    PlayCheckFinished();
}

/* phonemes: text is a phoneme string (sv_narrate), not English text */
static BOOL PlayStart(const char *text, SvVoice *voice, BOOL phonemes)
{
    Player *p = &g_play;
    WAVEFORMATEX wf;
    MMRESULT r;
    unsigned tid;
    if (p->active) return FALSE;
    memset(&wf, 0, sizeof wf);
    wf.wFormatTag = WAVE_FORMAT_PCM;
    wf.nChannels = 1;
    wf.nSamplesPerSec = SV_SAMPLE_RATE;
    wf.wBitsPerSample = 8;
    wf.nBlockAlign = 1;
    wf.nAvgBytesPerSec = SV_SAMPLE_RATE;
    r = waveOutOpen(&p->wo, WAVE_MAPPER, &wf, (DWORD_PTR)g_hwnd, 0, CALLBACK_WINDOW);
    if (r != MMSYSERR_NOERROR) {
        ErrorBox("Cannot open the wave output device.%s", NULL);
        return FALSE;
    }
    p->voice = sv_clone(voice);
    p->text = (char *)malloc(strlen(text) + 1);
    if (!p->voice || !p->text) {
        waveOutClose(p->wo);
        sv_close(p->voice);
        free(p->text);
        p->voice = NULL; p->text = NULL;
        ErrorBox("Out of memory.%s", NULL);
        return FALSE;
    }
    strcpy(p->text, text);
    if (phonemes) PhonemeSpaces(p->text);
    p->phonemes = phonemes;
    p->queued = 0;
    p->finished = 0;
    p->aborting = 0;
    p->rc = 0;
    p->paused = FALSE;
    p->active = TRUE;
    p->thread = (HANDLE)_beginthreadex(NULL, 0, PlayThread, p, 0, &tid);
    if (!p->thread) {
        waveOutClose(p->wo);
        sv_close(p->voice);
        free(p->text);
        p->voice = NULL; p->text = NULL; p->wo = NULL;
        p->active = FALSE;
        return FALSE;
    }
    SetStatus("Reading...");
    UpdateUI();
    return TRUE;
}

static void PlayStop(void)
{
    Player *p = &g_play;
    if (!p->active) return;
    EnterCriticalSection(&p->lock);
    InterlockedExchange((LONG *)&p->aborting, 1);
    sv_abort(p->voice);
    LeaveCriticalSection(&p->lock);
    waveOutReset(p->wo);          /* all queued buffers come back as MM_WOM_DONE */
    p->paused = FALSE;
    SetStatus("Stopping...");
}

static void PlayPause(void)
{
    Player *p = &g_play;
    if (!p->active || p->aborting) return;
    if (p->paused) {
        waveOutRestart(p->wo);
        p->paused = FALSE;
        SetStatus("Reading...");
    } else {
        waveOutPause(p->wo);
        p->paused = TRUE;
        SetStatus("Paused.");
    }
    UpdateUI();
}

/* stop and wait until the device is closed (used before exit etc.) */
static void PlayStopAndWait(void)
{
    MSG m;
    if (!g_play.active) return;
    PlayStop();
    while (g_play.active) {
        if (PeekMessageA(&m, g_hwnd, MM_WOM_DONE, MM_WOM_DONE, PM_REMOVE))
            PlayBufferDone((WAVEHDR *)m.lParam);
        else if (PeekMessageA(&m, g_hwnd, WM_APP_SPEECHEND, WM_APP_SPEECHEND, PM_REMOVE))
            PlayCheckFinished();
        else
            Sleep(10);
    }
}

static void SpeechPlay(void)
{
    char *s;
    if (g_play.active) {
        if (g_play.paused) PlayPause();
        return;
    }
    s = GetSpeechText();
    if (!s) return;
    if (*s) PlayStart(s, g_voice, g_phonemes);
    free(s);
}

/* ------------------------------------------------------------------ */
/* WAV export                                                           */

typedef struct { FILE *f; unsigned long n; } WavOut;

static void WavSink(void *user, const unsigned char *pcm, long n)
{
    WavOut *w = (WavOut *)user;
    w->n += (unsigned long)fwrite(pcm, 1, (size_t)n, w->f);
}

static void Put32(unsigned char *p, unsigned long v)
{
    p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16); p[3] = (unsigned char)(v >> 24);
}

static void WavHeader(FILE *f, unsigned long n)
{
    unsigned char h[44];
    memcpy(h, "RIFF", 4); Put32(h + 4, 36 + n);
    memcpy(h + 8, "WAVEfmt ", 8); Put32(h + 16, 16);
    h[20] = 1; h[21] = 0; h[22] = 1; h[23] = 0;
    Put32(h + 24, SV_SAMPLE_RATE); Put32(h + 28, SV_SAMPLE_RATE);
    h[32] = 1; h[33] = 0; h[34] = 8; h[35] = 0;
    memcpy(h + 36, "data", 4); Put32(h + 40, n);
    fwrite(h, 1, 44, f);
}

static void ExportWav(void)
{
    OPENFILENAMEA ofn;
    char name[MAX_PATH], *text, *dot;
    WavOut w;
    SvVoice *v;
    HCURSOR old;
    int rc;
    strcpy(name, g_path[0] ? BaseName(g_path) : "speech");
    dot = strrchr(name, '.');
    if (dot) *dot = 0;
    strcat(name, ".wav");
    memset(&ofn, 0, sizeof ofn);
    ofn.lStructSize = sizeof ofn;
    ofn.hwndOwner = g_hwnd;
    ofn.lpstrFilter = "Wave Files (*.wav)\0*.wav\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = name;
    ofn.nMaxFile = sizeof name;
    ofn.lpstrDefExt = "wav";
    ofn.lpstrTitle = "Export WAV";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    if (!GetSaveFileNameA(&ofn)) return;

    text = GetSpeechText();
    if (!text) return;
    if (g_phonemes) PhonemeSpaces(text);
    w.f = fopen(name, "wb");
    if (!w.f) { free(text); ErrorBox("Cannot write to %s.", name); return; }
    w.n = 0;
    WavHeader(w.f, 0);
    v = sv_clone(g_voice);
    old = SetCursor(LoadCursor(NULL, IDC_WAIT));
    SetStatus("Exporting...");
    rc = !v ? SV_ERR_NOMEM
       : g_phonemes ? sv_narrate(v, text, WavSink, &w)
       : sv_speak(v, text, WavSink, &w);
    fseek(w.f, 0, SEEK_SET);
    WavHeader(w.f, w.n);
    if (fclose(w.f) != 0) rc = -1;
    SetCursor(old);
    sv_close(v);
    free(text);
    if (rc > 0) ErrorBox("Speech error: %s", sv_error_text(rc));
    else if (rc < 0) ErrorBox("Cannot write to %s.", name);
    {
        char msg[64];
        sprintf(msg, "Exported %.1f seconds.", (double)w.n / SV_SAMPLE_RATE);
        SetStatus(msg);
    }
}

/* ------------------------------------------------------------------ */
/* files                                                                */

static BOOL SaveFile(const char *path)
{
    int n;
    char *s = GetEditText(&n);
    FILE *f;
    if (!s) return FALSE;
    f = fopen(path, "wb");
    if (!f) { free(s); ErrorBox("Cannot write to %s.", path); return FALSE; }
    if (fwrite(s, 1, (size_t)n, f) != (size_t)n) {
        fclose(f); free(s); ErrorBox("Cannot write to %s.", path); return FALSE;
    }
    fclose(f);
    free(s);
    SendMessageA(g_edit, EM_SETMODIFY, FALSE, 0);
    return TRUE;
}

static BOOL SaveAs(void)
{
    OPENFILENAMEA ofn;
    char name[MAX_PATH];
    strcpy(name, g_path);
    memset(&ofn, 0, sizeof ofn);
    ofn.lStructSize = sizeof ofn;
    ofn.hwndOwner = g_hwnd;
    ofn.lpstrFilter = "Text Files (*.txt)\0*.txt\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = name;
    ofn.nMaxFile = sizeof name;
    ofn.lpstrDefExt = "txt";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    if (!GetSaveFileNameA(&ofn)) return FALSE;
    if (!SaveFile(name)) return FALSE;
    strcpy(g_path, name);
    UpdateTitle();
    AddRecent(name);
    return TRUE;
}

static BOOL Save(void)
{
    if (!g_path[0]) return SaveAs();
    return SaveFile(g_path);
}

/* ask to save changes; FALSE if the user cancelled */
static BOOL QuerySave(void)
{
    char msg[MAX_PATH + 64];
    int r;
    if (!SendMessageA(g_edit, EM_GETMODIFY, 0, 0)) return TRUE;
    sprintf(msg, "Do you want to save changes to %s?", g_path[0] ? g_path : "Untitled");
    r = MessageBoxA(g_hwnd, msg, APP_NAME, MB_YESNOCANCEL | MB_ICONQUESTION);
    if (r == IDCANCEL) return FALSE;
    if (r == IDYES) return Save();
    return TRUE;
}

static BOOL LoadFile(const char *path)
{
    FILE *f = fopen(path, "rb");
    long n, i, k;
    char *raw, *s;
    if (!f) { ErrorBox("Error opening file %s.", path); return FALSE; }
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    raw = (char *)malloc((size_t)n + 1);
    s = (char *)malloc((size_t)n * 2 + 1);
    if (!raw || !s || fread(raw, 1, (size_t)n, f) != (size_t)n) {
        fclose(f); free(raw); free(s);
        ErrorBox("Error reading %s.", path);
        return FALSE;
    }
    fclose(f);
    for (i = k = 0; i < n; i++) {            /* LF -> CRLF for the edit control */
        if (raw[i] == '\n' && (i == 0 || raw[i - 1] != '\r')) s[k++] = '\r';
        s[k++] = raw[i] ? raw[i] : ' ';
    }
    s[k] = 0;
    SetWindowTextA(g_edit, s);
    free(raw);
    free(s);
    SendMessageA(g_edit, EM_SETMODIFY, FALSE, 0);
    strcpy(g_path, path);
    UpdateTitle();
    AddRecent(path);
    return TRUE;
}

static void OpenRecent(int i)
{
    char path[MAX_PATH], msg[MAX_PATH + 96];
    if (i < 0 || i >= g_nrecent) return;
    strcpy(path, g_recent[i]);
    if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES) {
        sprintf(msg, "%s\n\nThis file no longer exists. Remove it from the Recent Files list?", path);
        if (MessageBoxA(g_hwnd, msg, APP_NAME, MB_YESNO | MB_ICONEXCLAMATION) == IDYES) {
            RemoveRecent(i);
            SaveRecent();
            BuildRecentMenu();
        }
        return;
    }
    if (QuerySave()) LoadFile(path);
}

static void OpenFileDlg(void)
{
    OPENFILENAMEA ofn;
    char name[MAX_PATH] = "";
    if (!QuerySave()) return;
    memset(&ofn, 0, sizeof ofn);
    ofn.lStructSize = sizeof ofn;
    ofn.hwndOwner = g_hwnd;
    ofn.lpstrFilter = "Text Files (*.txt)\0*.txt\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = name;
    ofn.nMaxFile = sizeof name;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    if (GetOpenFileNameA(&ofn)) LoadFile(name);
}

/* ------------------------------------------------------------------ */
/* edit control, font, word wrap                                        */

static void ApplyFont(void)
{
    HFONT f = CreateFontIndirectA(&g_logfont);
    if (!f) return;
    SendMessageA(g_edit, WM_SETFONT, (WPARAM)f, TRUE);
    if (g_font) DeleteObject(g_font);
    g_font = f;
}

static void LayoutChildren(void)
{
    RECT rc, r;
    int top = 0, bottom;
    GetClientRect(g_hwnd, &rc);
    bottom = rc.bottom;
    if (g_toolbar && g_showToolbar) {
        SendMessageA(g_toolbar, TB_AUTOSIZE, 0, 0);
        GetWindowRect(g_toolbar, &r);
        top = r.bottom - r.top;
    }
    if (g_status && g_showStatus) {
        SendMessageA(g_status, WM_SIZE, 0, 0);
        GetWindowRect(g_status, &r);
        bottom -= r.bottom - r.top;
    }
    if (g_edit) MoveWindow(g_edit, 0, top, rc.right, bottom - top > 0 ? bottom - top : 0, TRUE);
}

static HWND CreateEdit(void)
{
    DWORD style = WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_NOHIDESEL;
    HWND e;
    if (!g_wrap) style |= WS_HSCROLL | ES_AUTOHSCROLL;
    e = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "", style, 0, 0, 0, 0,
                        g_hwnd, (HMENU)1, g_inst, NULL);
    if (e) SendMessageA(e, EM_SETLIMITTEXT, 0, 0);
    return e;
}

static void ToggleWordWrap(void)
{
    int n;
    char *s = GetEditText(&n);
    DWORD a = 0, b = 0;
    BOOL mod = (BOOL)SendMessageA(g_edit, EM_GETMODIFY, 0, 0);
    HWND old = g_edit;
    if (!s) return;
    SendMessageA(g_edit, EM_GETSEL, (WPARAM)&a, (LPARAM)&b);
    g_wrap = !g_wrap;
    g_edit = CreateEdit();
    if (!g_edit) { g_edit = old; g_wrap = !g_wrap; free(s); return; }
    DestroyWindow(old);
    SendMessageA(g_edit, WM_SETFONT, (WPARAM)g_font, FALSE);
    SetWindowTextA(g_edit, s);
    SendMessageA(g_edit, EM_SETSEL, a, b);
    SendMessageA(g_edit, EM_SCROLLCARET, 0, 0);
    SendMessageA(g_edit, EM_SETMODIFY, mod, 0);
    free(s);
    LayoutChildren();
    SetFocus(g_edit);
}

static void ChooseEditFont(void)
{
    CHOOSEFONTA cf;
    LOGFONTA lf = g_logfont;
    memset(&cf, 0, sizeof cf);
    cf.lStructSize = sizeof cf;
    cf.hwndOwner = g_hwnd;
    cf.lpLogFont = &lf;
    cf.Flags = CF_SCREENFONTS | CF_INITTOLOGFONTSTRUCT;
    if (ChooseFontA(&cf)) {
        g_logfont = lf;
        ApplyFont();
    }
}

/* ------------------------------------------------------------------ */
/* printing                                                             */

/* PrintDlg reuses (and may replace) the printer settings from the last
 * Print or Print Setup, so the two dialogs share them */
static BOOL RunPrintDlg(PRINTDLGA *pd, DWORD flags)
{
    BOOL ok;
    memset(pd, 0, sizeof *pd);
    pd->lStructSize = sizeof *pd;
    pd->hwndOwner = g_hwnd;
    pd->hDevMode = g_devmode;
    pd->hDevNames = g_devnames;
    pd->Flags = flags;
    pd->nCopies = 1;
    ok = PrintDlgA(pd);
    g_devmode = pd->hDevMode;
    g_devnames = pd->hDevNames;
    return ok;
}

static void PrintSetup(void)
{
    PRINTDLGA pd;
    RunPrintDlg(&pd, PD_PRINTSETUP);
}

typedef struct {
    HDC dc;
    HFONT font;
    int left, right, top, bottom;   /* body area, in device units */
    int lineh, y, page;
    BOOL ok;
    const char *title;
} PrintJob;

static void PrintCentered(PrintJob *j, int y, const char *s)
{
    SIZE sz;
    int n = (int)strlen(s);
    GetTextExtentPoint32A(j->dc, s, n, &sz);
    TextOutA(j->dc, j->left + (j->right - j->left - sz.cx) / 2, y, s, n);
}

/* next line position, starting a page with header and footer as needed */
static BOOL PrintNewLine(PrintJob *j)
{
    char foot[32];
    if (!j->ok) return FALSE;
    if (j->page && j->y + j->lineh <= j->bottom) return TRUE;
    if (j->page && EndPage(j->dc) <= 0) return j->ok = FALSE;
    if (StartPage(j->dc) <= 0) return j->ok = FALSE;
    j->page++;
    SelectObject(j->dc, j->font);   /* Windows 9x resets the DC at each page */
    SetBkMode(j->dc, TRANSPARENT);
    PrintCentered(j, j->top - 2 * j->lineh, j->title);
    sprintf(foot, "Page %d", j->page);
    PrintCentered(j, j->bottom + j->lineh, foot);
    j->y = j->top;
    return TRUE;
}

/* print one line of text, word-wrapped to the page width */
static void PrintPara(PrintJob *j, const char *s, int n)
{
    int pos = 0, fit, cut, k;
    SIZE sz;
    do {
        if (!PrintNewLine(j)) return;
        fit = 0;
        GetTextExtentExPointA(j->dc, s + pos, n - pos, j->right - j->left, &fit, NULL, &sz);
        if (fit < n - pos) {                /* wrap at the last space that fits */
            for (k = fit; k > 0 && s[pos + k] != ' '; k--) ;
            cut = k > 0 ? k : (fit > 0 ? fit : 1);
        } else cut = n - pos;
        TextOutA(j->dc, j->left, j->y, s + pos, cut);
        j->y += j->lineh;
        pos += cut;
        while (pos < n && s[pos] == ' ') pos++;    /* no leading spaces after a wrap */
    } while (pos < n);
}

static void PrintText(HDC dc, const char *text)
{
    PrintJob j;
    DOCINFOA di;
    LOGFONTA lf = g_logfont;
    TEXTMETRICA tm;
    HDC sdc;
    HFONT old;
    char *buf;
    const char *p = text, *e;
    int dpix = GetDeviceCaps(dc, LOGPIXELSX), dpiy = GetDeviceCaps(dc, LOGPIXELSY);
    int offx = GetDeviceCaps(dc, PHYSICALOFFSETX), offy = GetDeviceCaps(dc, PHYSICALOFFSETY);
    int pw = GetDeviceCaps(dc, PHYSICALWIDTH), ph = GetDeviceCaps(dc, PHYSICALHEIGHT);
    int n;

    memset(&j, 0, sizeof j);
    j.dc = dc;
    j.ok = TRUE;
    j.title = g_path[0] ? BaseName(g_path) : "Untitled";

    /* the edit font, scaled from screen to printer resolution */
    sdc = GetDC(NULL);
    lf.lfHeight = MulDiv(lf.lfHeight, dpiy, GetDeviceCaps(sdc, LOGPIXELSY));
    lf.lfWidth = MulDiv(lf.lfWidth, dpix, GetDeviceCaps(sdc, LOGPIXELSX));
    ReleaseDC(NULL, sdc);
    j.font = CreateFontIndirectA(&lf);
    if (!j.font) { ErrorBox("Cannot create the printer font.", NULL); return; }
    old = (HFONT)SelectObject(dc, j.font);
    GetTextMetricsA(dc, &tm);
    j.lineh = tm.tmHeight + tm.tmExternalLeading;

    /* margins from the paper edge; header and footer sit in them */
    if (pw <= 0) pw = GetDeviceCaps(dc, HORZRES) + 2 * offx;
    if (ph <= 0) ph = GetDeviceCaps(dc, VERTRES) + 2 * offy;
    j.left = dpix * 3 / 4 - offx;
    j.right = pw - dpix * 3 / 4 - offx;
    j.top = dpiy * 3 / 4 - offy + 2 * j.lineh;
    j.bottom = ph - dpiy * 3 / 4 - offy - 2 * j.lineh;
    if (j.left < 0) j.left = 0;
    if (j.right > GetDeviceCaps(dc, HORZRES)) j.right = GetDeviceCaps(dc, HORZRES);
    if (j.top < 2 * j.lineh) j.top = 2 * j.lineh;
    if (j.bottom > GetDeviceCaps(dc, VERTRES) - 2 * j.lineh)
        j.bottom = GetDeviceCaps(dc, VERTRES) - 2 * j.lineh;
    if (j.right - j.left < tm.tmMaxCharWidth || j.bottom - j.top < j.lineh) {
        SelectObject(dc, old);
        DeleteObject(j.font);
        ErrorBox("The page is too small for the font.", NULL);
        return;
    }

    /* room for the longest line with its tabs expanded */
    buf = (char *)malloc(strlen(text) * 8 + 1);
    if (!buf) { SelectObject(dc, old); DeleteObject(j.font); return; }

    memset(&di, 0, sizeof di);
    di.cbSize = sizeof di;
    di.lpszDocName = j.title;
    if (StartDocA(dc, &di) <= 0) {
        free(buf); SelectObject(dc, old); DeleteObject(j.font);
        ErrorBox("Cannot start printing.", NULL);
        return;
    }
    for (;;) {
        for (e = p; *e && *e != '\n'; e++) ;
        for (n = 0; p < e; p++) {           /* expand tabs to 8 columns */
            if (*p == '\r') continue;
            if (*p == '\t') { do buf[n++] = ' '; while (n % 8); }
            else buf[n++] = *p;
        }
        if (n) PrintPara(&j, buf, n);
        else if (PrintNewLine(&j)) j.y += j.lineh;      /* blank line */
        if (!j.ok || !*e || !e[1]) break;
        p = e + 1;
    }
    if (j.ok && j.page && EndPage(dc) <= 0) j.ok = FALSE;
    if (j.ok) EndDoc(dc); else AbortDoc(dc);
    free(buf);
    SelectObject(dc, old);
    DeleteObject(j.font);
    if (!j.ok) ErrorBox("Printing failed.", NULL);
}

static void PrintDoc(void)
{
    PRINTDLGA pd;
    DWORD a = 0, b = 0;
    char *text;
    HCURSOR cur;
    SendMessageA(g_edit, EM_GETSEL, (WPARAM)&a, (LPARAM)&b);
    if (!RunPrintDlg(&pd, PD_RETURNDC | PD_NOPAGENUMS | PD_USEDEVMODECOPIESANDCOLLATE |
                          (b > a ? 0 : PD_NOSELECTION)))
        return;
    text = (pd.Flags & PD_SELECTION) ? GetSpeechText() : GetEditText(NULL);
    if (text && pd.hDC) {
        char prev[128];
        prev[0] = 0;
        if (g_status && LOWORD(SendMessageA(g_status, SB_GETTEXTLENGTHA, 0, 0)) < sizeof prev)
            SendMessageA(g_status, SB_GETTEXTA, 0, (LPARAM)prev);
        cur = SetCursor(LoadCursor(NULL, IDC_WAIT));
        SetStatus("Printing...");
        PrintText(pd.hDC, text);
        SetStatus(prev);
        SetCursor(cur);
    }
    free(text);
    if (pd.hDC) DeleteDC(pd.hDC);
}

/* ------------------------------------------------------------------ */
/* find                                                                 */

/* search from the selection; returns TRUE and selects the match */
static BOOL SearchText(BOOL quiet)
{
    int n, flen = (int)strlen(g_findtext), i, start;
    DWORD a = 0, b = 0;
    BOOL mc = (g_fr.Flags & FR_MATCHCASE) != 0;
    BOOL down = g_findIsReplace || (g_fr.Flags & FR_DOWN) != 0;  /* Replace always searches down */
    char *s;
    s = GetEditText(&n);
    if (!s) return FALSE;
    SendMessageA(g_edit, EM_GETSEL, (WPARAM)&a, (LPARAM)&b);
    start = down ? (int)b : (int)a - 1;
    for (i = start; down ? i <= n - flen : i >= 0; i += down ? 1 : -1) {
        if (i < 0 || i > n - flen) continue;
        if (mc ? !strncmp(s + i, g_findtext, (size_t)flen)
               : !_strnicmp(s + i, g_findtext, (size_t)flen)) {
            SendMessageA(g_edit, EM_SETSEL, i, i + flen);
            SendMessageA(g_edit, EM_SCROLLCARET, 0, 0);
            free(s);
            return TRUE;
        }
    }
    free(s);
    if (!quiet) ErrorBox("Cannot find \"%s\".", g_findtext);
    return FALSE;
}

static void FindNext(void)
{
    if (!g_findtext[0]) { SendMessageA(g_hwnd, WM_COMMAND, IDM_FIND, 0); return; }
    SearchText(FALSE);
}

/* is the selection exactly the search text? */
static BOOL SelectionMatches(void)
{
    DWORD a = 0, b = 0;
    int n, flen = (int)strlen(g_findtext);
    BOOL r = FALSE;
    char *s;
    SendMessageA(g_edit, EM_GETSEL, (WPARAM)&a, (LPARAM)&b);
    if ((int)(b - a) != flen || !flen) return FALSE;
    s = GetEditText(&n);
    if (!s) return FALSE;
    if ((int)b <= n)
        r = (g_fr.Flags & FR_MATCHCASE) ? !strncmp(s + a, g_findtext, (size_t)flen)
                                        : !_strnicmp(s + a, g_findtext, (size_t)flen);
    free(s);
    return r;
}

/* Replace: replace the current match (if selected), then find the next */
static void ReplaceOne(void)
{
    if (!g_findtext[0]) return;
    if (SelectionMatches())
        SendMessageA(g_edit, EM_REPLACESEL, TRUE, (LPARAM)g_replacetext);
    SearchText(FALSE);
}

/* Replace All: one undoable replacement of the whole text */
static void ReplaceAll(void)
{
    int n, flen = (int)strlen(g_findtext), rlen = (int)strlen(g_replacetext), i, count = 0;
    BOOL mc = (g_fr.Flags & FR_MATCHCASE) != 0;
    char *s, *out, *o;
    char msg[64];
    if (!flen) return;
    s = GetEditText(&n);
    if (!s) return;
    for (i = 0; i <= n - flen; i++)
        if (mc ? !strncmp(s + i, g_findtext, (size_t)flen) : !_strnicmp(s + i, g_findtext, (size_t)flen)) {
            count++;
            i += flen - 1;
        }
    if (!count) {
        free(s);
        ErrorBox("Cannot find \"%s\".", g_findtext);
        return;
    }
    out = (char *)malloc((size_t)n + (size_t)count * (size_t)(rlen > flen ? rlen - flen : 0) + 1);
    if (!out) { free(s); return; }
    for (i = 0, o = out; i < n; ) {
        if (i <= n - flen && (mc ? !strncmp(s + i, g_findtext, (size_t)flen)
                                 : !_strnicmp(s + i, g_findtext, (size_t)flen))) {
            memcpy(o, g_replacetext, (size_t)rlen);
            o += rlen;
            i += flen;
        } else
            *o++ = s[i++];
    }
    *o = 0;
    SendMessageA(g_edit, EM_SETSEL, 0, -1);
    SendMessageA(g_edit, EM_REPLACESEL, TRUE, (LPARAM)out);
    SendMessageA(g_edit, EM_SETSEL, 0, 0);
    SendMessageA(g_edit, EM_SCROLLCARET, 0, 0);
    free(out);
    free(s);
    sprintf(msg, "Replaced %d occurrence%s.", count, count == 1 ? "" : "s");
    SetStatus(msg);
}

/* open the Find or the Replace dialog (only one at a time) */
static void ShowFindReplace(BOOL replace)
{
    DWORD flags = FR_DOWN;
    if (g_find) {
        if (g_findIsReplace == replace) { SetFocus(g_find); return; }
        flags = g_fr.Flags & (FR_MATCHCASE | FR_DOWN);
        DestroyWindow(g_find);
        g_find = NULL;
    }
    memset(&g_fr, 0, sizeof g_fr);
    g_fr.lStructSize = sizeof g_fr;
    g_fr.hwndOwner = g_hwnd;
    g_fr.lpstrFindWhat = g_findtext;
    g_fr.wFindWhatLen = sizeof g_findtext;
    g_fr.Flags = flags;
    g_findIsReplace = replace;
    if (replace) {
        g_fr.lpstrReplaceWith = g_replacetext;
        g_fr.wReplaceWithLen = sizeof g_replacetext;
        g_find = ReplaceTextA(&g_fr);
    } else
        g_find = FindTextA(&g_fr);
}

/* ------------------------------------------------------------------ */
/* view                                                                 */

static void ApplyBars(void)
{
    if (g_toolbar) ShowWindow(g_toolbar, g_showToolbar ? SW_SHOW : SW_HIDE);
    if (g_status) ShowWindow(g_status, g_showStatus ? SW_SHOW : SW_HIDE);
    LayoutChildren();
}

/* ------------------------------------------------------------------ */
/* status bar, toolbar, menus                                           */

static void SetStatus(const char *s)
{
    if (g_status) SendMessageA(g_status, SB_SETTEXTA, 0, (LPARAM)s);
}

static void ShowVoiceInStatus(void)
{
    char buf[64];
    sprintf(buf, "Voice: %s%s", sv_personality_name(g_personality),
            g_phonemes ? "    Phoneme input" : "");
    if (g_status) SendMessageA(g_status, SB_SETTEXTA, 1, (LPARAM)buf);
}

static const struct { int cmd; int image; const char *tip; } k_buttons[] = {
    {IDM_NEW, 0, "New"}, {IDM_OPEN, 1, "Open"}, {IDM_SAVE, 2, "Save"},
    {0, -1, NULL}, {IDM_EXPORTWAV, 3, "Export WAV"},
    {0, -1, NULL}, {IDM_PLAY, 4, "Play"}, {IDM_PAUSE, 5, "Pause"}, {IDM_STOP, 6, "Stop"},
    {0, -1, NULL}, {IDM_SETTINGS, 7, "Speech settings"}
};
#define NBUTTONS (sizeof k_buttons / sizeof k_buttons[0])

static HWND CreateToolbar(HWND parent)
{
    TBBUTTON b[NBUTTONS];
    HIMAGELIST il;
    HBITMAP bmp;
    HWND tb;
    unsigned i;
    tb = CreateWindowExA(0, TOOLBARCLASSNAMEA, NULL,
                         WS_CHILD | WS_VISIBLE | TBSTYLE_FLAT | TBSTYLE_TOOLTIPS | CCS_TOP,
                         0, 0, 0, 0, parent, (HMENU)2, g_inst, NULL);
    if (!tb) return NULL;
    SendMessageA(tb, TB_BUTTONSTRUCTSIZE, sizeof(TBBUTTON), 0);
    il = ImageList_Create(16, 16, ILC_COLOR24 | ILC_MASK, 8, 0);
    bmp = (HBITMAP)LoadImageA(g_inst, MAKEINTRESOURCEA(IDB_TOOLBAR), IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION);
    if (il && bmp) ImageList_AddMasked(il, bmp, RGB(255, 0, 255));   /* magenta = transparent */
    if (bmp) DeleteObject(bmp);
    SendMessageA(tb, TB_SETIMAGELIST, 0, (LPARAM)il);
    memset(b, 0, sizeof b);
    for (i = 0; i < NBUTTONS; i++) {
        b[i].iBitmap = k_buttons[i].image < 0 ? 6 : k_buttons[i].image;
        b[i].idCommand = k_buttons[i].cmd;
        b[i].fsState = TBSTATE_ENABLED;
        b[i].fsStyle = k_buttons[i].cmd ? TBSTYLE_BUTTON : TBSTYLE_SEP;
    }
    SendMessageA(tb, TB_ADDBUTTONSA, NBUTTONS, (LPARAM)b);
    SendMessageA(tb, TB_AUTOSIZE, 0, 0);
    return tb;
}

static void EnableCmd(int cmd, BOOL on)
{
    HMENU m = GetMenu(g_hwnd);
    EnableMenuItem(m, (UINT)cmd, MF_BYCOMMAND | (on ? MF_ENABLED : MF_GRAYED));
    if (g_toolbar) SendMessageA(g_toolbar, TB_ENABLEBUTTON, (WPARAM)cmd, MAKELPARAM(on, 0));
}

static void UpdateUI(void)
{
    HMENU m = GetMenu(g_hwnd);
    MENUITEMINFOA mi;
    int i;
    EnableCmd(IDM_PLAY, !g_play.active || g_play.paused);
    EnableCmd(IDM_EXPORTWAV, !g_play.active);
    EnableCmd(IDM_PAUSE, g_play.active && !g_play.aborting);
    EnableCmd(IDM_STOP, g_play.active && !g_play.aborting);
    memset(&mi, 0, sizeof mi);
    mi.cbSize = sizeof mi;
    mi.fMask = MIIM_TYPE;           /* MIIM_STRING is not in VC6's headers */
    mi.fType = MFT_STRING;
    mi.dwTypeData = (LPSTR)(g_play.paused ? "&Resume\tF6" : "P&ause\tF6");
    SetMenuItemInfoA(m, IDM_PAUSE, FALSE, &mi);
    for (i = 0; i < SV_PERSONALITY_COUNT; i++)
        CheckMenuItem(m, (UINT)(IDM_VOICE0 + i), MF_BYCOMMAND | (i == g_personality ? MF_CHECKED : MF_UNCHECKED));
    CheckMenuItem(m, IDM_PHONEMES, MF_BYCOMMAND | (g_phonemes ? MF_CHECKED : MF_UNCHECKED));
    CheckMenuItem(m, IDM_WORDWRAP, MF_BYCOMMAND | (g_wrap ? MF_CHECKED : MF_UNCHECKED));
    CheckMenuItem(m, IDM_TOOLBAR, MF_BYCOMMAND | (g_showToolbar ? MF_CHECKED : MF_UNCHECKED));
    CheckMenuItem(m, IDM_STATUSBAR, MF_BYCOMMAND | (g_showStatus ? MF_CHECKED : MF_UNCHECKED));
    if (g_toolbar)
        SendMessageA(g_toolbar, TB_CHECKBUTTON, IDM_PAUSE, MAKELPARAM(g_play.paused, 0));
    ShowVoiceInStatus();
}

static void BuildVoiceMenu(void)
{
    HMENU speech = GetSubMenu(GetMenu(g_hwnd), 3), voices;
    int i;
    voices = GetSubMenu(speech, 4);
    if (!voices) return;
    while (GetMenuItemCount(voices) > 0) DeleteMenu(voices, 0, MF_BYPOSITION);
    for (i = 0; i < SV_PERSONALITY_COUNT; i++) {
        char t[48];
        sprintf(t, "%s%d  %s", i < 10 ? "&" : "", i, sv_personality_name(i));
        AppendMenuA(voices, MF_STRING | ((i % 10 == 0 && i) ? MF_MENUBARBREAK : 0),
                    (UINT_PTR)(IDM_VOICE0 + i), t);
    }
}

static void InitEditMenu(HMENU m)
{
    DWORD a = 0, b = 0;
    BOOL sel;
    SendMessageA(g_edit, EM_GETSEL, (WPARAM)&a, (LPARAM)&b);
    sel = b > a;
    EnableMenuItem(m, IDM_UNDO, MF_BYCOMMAND | (SendMessageA(g_edit, EM_CANUNDO, 0, 0) ? MF_ENABLED : MF_GRAYED));
    EnableMenuItem(m, IDM_CUT, MF_BYCOMMAND | (sel ? MF_ENABLED : MF_GRAYED));
    EnableMenuItem(m, IDM_COPY, MF_BYCOMMAND | (sel ? MF_ENABLED : MF_GRAYED));
    EnableMenuItem(m, IDM_DELETE, MF_BYCOMMAND | (sel ? MF_ENABLED : MF_GRAYED));
    EnableMenuItem(m, IDM_PASTE, MF_BYCOMMAND | (IsClipboardFormatAvailable(CF_TEXT) ? MF_ENABLED : MF_GRAYED));
}

/* ------------------------------------------------------------------ */
/* settings dialog                                                      */

/* combo item i is value i */
#define NITEMS(a) ((int)(sizeof (a) / sizeof (a)[0]))
/* compile-time check (C89): a negative array size if the labels don't fit */
#define LABELS_FOR(a, last) typedef char a##_check[NITEMS(a) == (last) + 1 ? 1 : -1]
static const char *const k_gender[] = { "Male", "Female", "Child", "Big Male" };
static const char *const k_glottal[] = {
    "Default", "Male", "Female", "Child", "High", "Mellow", "Impulse", "Odd", "Colossus" };
static const char *const k_voicing[] = { "Normal", "Breathy", "Whispered" };
static const char *const k_contour[] = { "Normal 1", "Normal 2", "Monotone", "Sung", "Random" };
static const char *const k_speak[] = { "Natural", "Word at a time", "Spell" };
LABELS_FOR(k_gender, SV_GENDER_GIANT);
LABELS_FOR(k_glottal, SV_GLOTTAL_COLOSSUS);
LABELS_FOR(k_voicing, SV_VOICING_WHISPERED);
LABELS_FOR(k_contour, SV_F0STYLE_RANDOM);
LABELS_FOR(k_speak, SV_SPEAK_SPELL);    /* SV_SPEAK_NONE left out: it sounds natural */

static const struct { int edit, ud; SvParam p; int lo, hi; const char *name; } k_numeric[] = {
    {IDC_RATE, IDC_RATE_UD, SV_PARAM_RATE, 20, 500, "Rate"},
    {IDC_PITCH, IDC_PITCH_UD, SV_PARAM_PITCH, 10, 2000, "Pitch"},
    {IDC_RANGE, IDC_RANGE_UD, SV_PARAM_F0RANGE, 0, 500, "Pitch range"},
    {IDC_PERTURB, IDC_PERTURB_UD, SV_PARAM_PERTURB, 0, 500, "Pitch perturbation"},
    {IDC_VFACTOR, IDC_VFACTOR_UD, SV_PARAM_VFACTOR, 10, 500, "Vowel length"},
    {IDC_AVBIAS, IDC_AVBIAS_UD, SV_PARAM_AVBIAS, -50, 50, "Voicing bias"},
    {IDC_AHBIAS, IDC_AHBIAS_UD, SV_PARAM_AHBIAS, -50, 50, "Aspiration bias"},
    {IDC_AFBIAS, IDC_AFBIAS_UD, SV_PARAM_AFBIAS, -50, 50, "Frication bias"}
};
#define NNUMERIC (sizeof k_numeric / sizeof k_numeric[0])

static const struct { int id; SvParam p; const char *const *items; int n; } k_combos[] = {
    {IDC_GENDER, SV_PARAM_GENDER, k_gender, NITEMS(k_gender)},
    {IDC_GLOTTAL, SV_PARAM_GLOTTAL, k_glottal, NITEMS(k_glottal)},
    {IDC_VOICING, SV_PARAM_VOICING, k_voicing, NITEMS(k_voicing)},
    {IDC_CONTOUR, SV_PARAM_F0STYLE, k_contour, NITEMS(k_contour)},
    {IDC_SPEAKMODE, SV_PARAM_SPEAKMODE, k_speak, NITEMS(k_speak)}
};
#define NCOMBOS (sizeof k_combos / sizeof k_combos[0])

typedef struct { SvVoice *v; int personality; } DlgState;

static void DlgShowVoice(HWND dlg, DlgState *st)
{
    unsigned i;
    SendDlgItemMessageA(dlg, IDC_PERSONALITY, CB_SETCURSEL, (WPARAM)st->personality, 0);
    for (i = 0; i < NCOMBOS; i++)
        SendDlgItemMessageA(dlg, k_combos[i].id, CB_SETCURSEL,
                            (WPARAM)sv_get_param(st->v, k_combos[i].p), 0);
    for (i = 0; i < NNUMERIC; i++)
        SetDlgItemInt(dlg, k_numeric[i].edit, (UINT)sv_get_param(st->v, k_numeric[i].p), TRUE);
}

/* read the controls into st->v; FALSE (and focus on the field) if invalid */
static BOOL DlgReadVoice(HWND dlg, DlgState *st)
{
    unsigned i;
    for (i = 0; i < NCOMBOS; i++) {
        LRESULT k = SendDlgItemMessageA(dlg, k_combos[i].id, CB_GETCURSEL, 0, 0);
        if (k != CB_ERR) sv_set_param(st->v, k_combos[i].p, (int)k);
    }
    for (i = 0; i < NNUMERIC; i++) {
        BOOL ok;
        int val = (int)GetDlgItemInt(dlg, k_numeric[i].edit, &ok, TRUE);
        if (!ok || val < k_numeric[i].lo || val > k_numeric[i].hi ||
            sv_set_param(st->v, k_numeric[i].p, val) != SV_OK) {
            char msg[128];
            sprintf(msg, "%s must be between %d and %d.", k_numeric[i].name,
                    k_numeric[i].lo, k_numeric[i].hi);
            MessageBoxA(dlg, msg, "Speech Settings", MB_OK | MB_ICONEXCLAMATION);
            SetFocus(GetDlgItem(dlg, k_numeric[i].edit));
            SendDlgItemMessageA(dlg, k_numeric[i].edit, EM_SETSEL, 0, -1);
            return FALSE;
        }
    }
    return TRUE;
}

static INT_PTR CALLBACK SettingsProc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    DlgState *st = (DlgState *)GetWindowLongPtrA(dlg, DWLP_USER);
    unsigned i;
    int k;
    switch (msg) {
    case WM_INITDIALOG:
        st = (DlgState *)lp;
        SetWindowLongPtrA(dlg, DWLP_USER, (LONG_PTR)st);
        for (k = 0; k < SV_PERSONALITY_COUNT; k++)
            SendDlgItemMessageA(dlg, IDC_PERSONALITY, CB_ADDSTRING, 0, (LPARAM)sv_personality_name(k));
        for (i = 0; i < NCOMBOS; i++)
            for (k = 0; k < k_combos[i].n; k++)
                SendDlgItemMessageA(dlg, k_combos[i].id, CB_ADDSTRING, 0, (LPARAM)k_combos[i].items[k]);
        for (i = 0; i < NNUMERIC; i++)
            SendDlgItemMessageA(dlg, k_numeric[i].ud, UDM_SETRANGE32,
                                (WPARAM)k_numeric[i].lo, (LPARAM)k_numeric[i].hi);
        SetDlgItemTextA(dlg, IDC_TESTTEXT, SAMPLE_TEXT);
        DlgShowVoice(dlg, st);
        return TRUE;

    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_PERSONALITY:
            if (HIWORD(wp) == CBN_SELCHANGE) {
                k = (int)SendDlgItemMessageA(dlg, IDC_PERSONALITY, CB_GETCURSEL, 0, 0);
                if (k >= 0 && k < SV_PERSONALITY_COUNT) {
                    st->personality = k;
                    sv_set_personality(st->v, k);
                    DlgShowVoice(dlg, st);
                }
            }
            return TRUE;
        case IDC_DEFAULTS:
            sv_set_personality(st->v, st->personality);
            sv_set_speaking_mode(st->v, SV_SPEAK_NATURAL);
            DlgShowVoice(dlg, st);
            return TRUE;
        case IDC_TEST:
            if (DlgReadVoice(dlg, st)) {
                char text[512];
                GetDlgItemTextA(dlg, IDC_TESTTEXT, text, sizeof text);
                PlayStopAndWait();
                if (text[0]) PlayStart(text, st->v, FALSE);
            }
            return TRUE;
        case IDC_STOPTEST:
            PlayStop();
            return TRUE;
        case IDOK:
            if (!DlgReadVoice(dlg, st)) return TRUE;
            EndDialog(dlg, IDOK);
            return TRUE;
        case IDCANCEL:
            EndDialog(dlg, IDCANCEL);
            return TRUE;
        }
        break;
    }
    return FALSE;
}

static void ShowSettings(void)
{
    DlgState st;
    st.v = sv_clone(g_voice);
    st.personality = g_personality;
    if (!st.v) return;
    if (DialogBoxParamA(g_inst, MAKEINTRESOURCEA(IDD_SETTINGS), g_hwnd, SettingsProc, (LPARAM)&st) == IDOK) {
        SvVoice *old = g_voice;
        g_voice = st.v;
        sv_close(old);
        g_personality = st.personality;
        SaveSettings();
        UpdateUI();
    } else
        sv_close(st.v);
}

/* ------------------------------------------------------------------ */
/* main window                                                          */

static void OnCommand(int id)
{
    switch (id) {
    case IDM_NEW:
        if (QuerySave()) {
            SetWindowTextA(g_edit, "");
            SendMessageA(g_edit, EM_SETMODIFY, FALSE, 0);
            g_path[0] = 0;
            UpdateTitle();
        }
        break;
    case IDM_OPEN:      OpenFileDlg(); break;
    case IDM_SAVE:      Save(); break;
    case IDM_SAVEAS:    SaveAs(); break;
    case IDM_PRINT:     PrintDoc(); break;
    case IDM_PRINTSETUP: PrintSetup(); break;
    case IDM_EXPORTWAV: if (!g_play.active) ExportWav(); break;
    case IDM_EXIT:      SendMessageA(g_hwnd, WM_CLOSE, 0, 0); break;
    case IDM_UNDO:      SendMessageA(g_edit, WM_UNDO, 0, 0); break;
    case IDM_CUT:       SendMessageA(g_edit, WM_CUT, 0, 0); break;
    case IDM_COPY:      SendMessageA(g_edit, WM_COPY, 0, 0); break;
    case IDM_PASTE:     SendMessageA(g_edit, WM_PASTE, 0, 0); break;
    case IDM_DELETE:    SendMessageA(g_edit, WM_CLEAR, 0, 0); break;
    case IDM_SELECTALL: SendMessageA(g_edit, EM_SETSEL, 0, -1); break;
    case IDM_FIND:      ShowFindReplace(FALSE); break;
    case IDM_FINDNEXT:  FindNext(); break;
    case IDM_REPLACE:   ShowFindReplace(TRUE); break;
    case IDM_TOOLBAR:   g_showToolbar = !g_showToolbar; ApplyBars(); SaveSettings(); UpdateUI(); break;
    case IDM_STATUSBAR: g_showStatus = !g_showStatus; ApplyBars(); SaveSettings(); UpdateUI(); break;
    case IDM_WORDWRAP:  ToggleWordWrap(); SaveSettings(); UpdateUI(); break;
    case IDM_FONT:      ChooseEditFont(); SaveSettings(); break;
    case IDM_PLAY:      SpeechPlay(); break;
    case IDM_PAUSE:     PlayPause(); break;
    case IDM_STOP:      PlayStop(); UpdateUI(); break;
    case IDM_SETTINGS:  ShowSettings(); break;
    case IDM_PHONEMES:  g_phonemes = !g_phonemes; SaveSettings(); UpdateUI(); break;
    case IDM_ABOUT:
        MessageBoxA(g_hwnd,
            "NoteTalk 1.0\n\n"
            "A workbench for the SoftVoice speech synthesizer,\n"
            "running on a portable C89 reimplementation of the\n"
            "original SVTTS / SVTRAN engine.",
            "About NoteTalk", MB_OK | MB_ICONINFORMATION);
        break;
    case IDM_MRUCLEAR:  ClearRecent(); break;
    default:
        if (id >= IDM_MRU0 && id < IDM_MRU0 + MAX_RECENT)
            OpenRecent(id - IDM_MRU0);
        else if (id >= IDM_VOICE0 && id < IDM_VOICE0 + 20) {
            g_personality = id - IDM_VOICE0;
            sv_set_personality(g_voice, g_personality);
            SaveSettings();
            UpdateUI();
        }
        break;
    }
}

static LRESULT CALLBACK MainProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == g_findmsg && g_findmsg) {
        FINDREPLACEA *fr = (FINDREPLACEA *)lp;
        if (fr->Flags & FR_DIALOGTERM) g_find = NULL;
        else if (fr->Flags & FR_REPLACEALL) ReplaceAll();
        else if (fr->Flags & FR_REPLACE) ReplaceOne();
        else if (fr->Flags & FR_FINDNEXT) FindNext();
        return 0;
    }
    switch (msg) {
    case WM_CREATE: {
        int parts[2];
        g_hwnd = hwnd;
        g_toolbar = CreateToolbar(hwnd);
        g_status = CreateWindowExA(0, STATUSCLASSNAMEA, NULL, WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP,
                                   0, 0, 0, 0, hwnd, (HMENU)3, g_inst, NULL);
        parts[0] = 260; parts[1] = -1;
        SendMessageA(g_status, SB_SETPARTS, 2, (LPARAM)parts);
        g_edit = CreateEdit();
        if (!g_edit) return -1;
        ApplyFont();
        ApplyBars();
        BuildVoiceMenu();
        BuildRecentMenu();
        SetStatus("Ready.");
        UpdateUI();
        UpdateTitle();
        DragAcceptFiles(hwnd, TRUE);
        return 0;
    }
    case WM_SIZE:
        LayoutChildren();
        return 0;
    case WM_SETFOCUS:
        SetFocus(g_edit);
        return 0;
    case WM_INITMENUPOPUP:
        if (LOWORD(lp) == 1) InitEditMenu((HMENU)wp);
        return 0;
    case WM_COMMAND:
        if ((HWND)lp == g_edit) return 0;   /* EN_* notifications */
        OnCommand(LOWORD(wp));
        return 0;
    case WM_NOTIFY: {
        NMHDR *h = (NMHDR *)lp;
        if (h->code == TTN_GETDISPINFOA) {
            NMTTDISPINFOA *di = (NMTTDISPINFOA *)lp;
            unsigned i;
            for (i = 0; i < NBUTTONS; i++)
                if ((UINT_PTR)k_buttons[i].cmd == h->idFrom && k_buttons[i].tip)
                    di->lpszText = (LPSTR)k_buttons[i].tip;
        }
        return 0;
    }
    case WM_DROPFILES: {
        char name[MAX_PATH];
        if (DragQueryFileA((HDROP)wp, 0, name, sizeof name) && QuerySave()) LoadFile(name);
        DragFinish((HDROP)wp);
        return 0;
    }
    case MM_WOM_DONE:
        PlayBufferDone((WAVEHDR *)lp);
        return 0;
    case WM_APP_SPEECHEND:
        PlayCheckFinished();
        return 0;
    case WM_CLOSE:
        if (!QuerySave()) return 0;
        PlayStopAndWait();
        SaveSettings();
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        if (g_font) DeleteObject(g_font);
        if (g_devmode) GlobalFree(g_devmode);
        if (g_devnames) GlobalFree(g_devnames);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

int WINAPI WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmd, int show)
{
    WNDCLASSEXA wc;
    INITCOMMONCONTROLSEX icc;
    MSG m;
    HWND hwnd;
    HDC dc;
    (void)prev;
    g_inst = inst;
    icc.dwSize = sizeof icc;
    icc.dwICC = ICC_BAR_CLASSES | ICC_UPDOWN_CLASS;
    InitCommonControlsEx(&icc);
    InitializeCriticalSection(&g_play.lock);
    g_findmsg = RegisterWindowMessageA(FINDMSGSTRINGA);

    g_voice = sv_open();
    if (!g_voice) return 1;
    memset(&g_logfont, 0, sizeof g_logfont);
    dc = GetDC(NULL);
    g_logfont.lfHeight = -MulDiv(10, GetDeviceCaps(dc, LOGPIXELSY), 72);
    ReleaseDC(NULL, dc);
    g_logfont.lfWeight = FW_NORMAL;
    g_logfont.lfCharSet = DEFAULT_CHARSET;
    strcpy(g_logfont.lfFaceName, "Lucida Console");
    LoadSettings();
    LoadRecent();

    memset(&wc, 0, sizeof wc);
    wc.cbSize = sizeof wc;
    wc.lpfnWndProc = MainProc;
    wc.hInstance = inst;
    wc.hIcon = LoadIconA(inst, MAKEINTRESOURCEA(IDI_APP));
    wc.hIconSm = (HICON)LoadImageA(inst, MAKEINTRESOURCEA(IDI_APP), IMAGE_ICON, 16, 16, 0);
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_3DFACE + 1);
    wc.lpszMenuName = MAKEINTRESOURCEA(IDR_MAINMENU);
    wc.lpszClassName = "SVNoteTalk";
    if (!RegisterClassExA(&wc)) return 1;
    hwnd = CreateWindowExA(WS_EX_ACCEPTFILES, "SVNoteTalk", APP_NAME, WS_OVERLAPPEDWINDOW,
                           CW_USEDEFAULT, CW_USEDEFAULT, 760, 520, NULL, NULL, inst, NULL);
    if (!hwnd) return 1;
    g_accel = LoadAcceleratorsA(inst, MAKEINTRESOURCEA(IDR_ACCEL));
    if (cmd && *cmd) {                       /* file given on the command line */
        char path[MAX_PATH];
        size_t n;
        strncpy(path, cmd[0] == '"' ? cmd + 1 : cmd, sizeof path - 1);
        path[sizeof path - 1] = 0;
        n = strlen(path);
        while (n && (path[n - 1] == ' ' || path[n - 1] == '\t')) path[--n] = 0;
        if (n && path[n - 1] == '"') path[n - 1] = 0;
        LoadFile(path);
    }
    SendMessageA(g_edit, EM_SETMODIFY, FALSE, 0);
    ShowWindow(hwnd, show);
    UpdateWindow(hwnd);

    while (GetMessageA(&m, NULL, 0, 0) > 0) {
        if (g_find && IsDialogMessageA(g_find, &m)) continue;
        if (TranslateAcceleratorA(hwnd, g_accel, &m)) continue;
        TranslateMessage(&m);
        DispatchMessageA(&m);
    }
    sv_close(g_voice);
    DeleteCriticalSection(&g_play.lock);
    return (int)m.wParam;
}
