/*
 * mode.cpp - one selected text-to-speech mode (CMode).
 *
 * Everything in this file runs on the application's thread (the thread
 * that called ITTSEnum::Select), except where it says otherwise.
 * The worker thread (synth.cpp) fills m_outHead..m_outTail; SendAudioIfCan
 * moves that output into the audio destination:
 *   OUT_PCM    -> IAudioDest::DataSet, as much as the destination takes
 *   OUT_EVENT  -> IAudioDest::BookMark; when the destination plays it, the
 *                 bookmark comes back through CAudioNotify::BookMark and is
 *                 passed on as ITTSBufNotifySink::BookMark / WordPosition
 *   OUT_DONE   -> ITTSBufNotifySink::TextDataDone
 */
#include "svsapi.h"

#ifndef HWND_MESSAGE
#define HWND_MESSAGE ((HWND)-3)
#endif
#ifndef GWL_USERDATA
#define GWL_USERDATA (-21)
#endif

static const char kWndClass[] = "SVTTSSapi4Engine";

int ClampInt(long v, long lo, long hi)
{
    return (int)(v < lo ? lo : v > hi ? hi : v);
}

DWORD VolumeGain(DWORD vol)
{
    DWORD l = LOWORD(vol), r = HIWORD(vol);
    return l > r ? l : r;
}

static LRESULT CALLBACK ModeWndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    CMode *m = (CMode *)GetWindowLong(h, GWL_USERDATA);
    if (m && msg >= WM_SV_DATA && msg <= WM_SV_ASTOP) return m->OnMessage(msg, wp, lp);
    return DefWindowProcA(h, msg, wp, lp);
}

static void RegisterWndClass(void)
{
    WNDCLASSA wc;
    if (GetClassInfoA(g_hInst, kWndClass, &wc)) return;
    memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = ModeWndProc;
    wc.hInstance = g_hInst;
    wc.lpszClassName = kWndClass;
    RegisterClassA(&wc);
}

/* ---------------------------------------------------------------- */
/* construction                                                      */

CMode::CMode(int mode)
{
    m_cRef = 1;
    m_mode = mode;
    ModeInfoFill(mode, &m_info);
    m_centralA.m_pMode = this;
    m_notify.m_pMode = this;
    m_pAudioUnk = NULL;
    m_pAudio = NULL;
    m_pDest = NULL;
    m_passed = FALSE;
    m_bytesPerSample = 2;
    m_hwnd = NULL;
    InitializeCriticalSection(&m_cs);
    SetSettingsDefaults(mode, &m_set);
    m_realtime = 100;
    m_gen = 1;
    m_inHead = m_inTail = NULL;
    m_outHead = m_outTail = NULL;
    m_outBytes = 0;
    m_workerBusy = FALSE;
    m_quit = FALSE;
    m_wvoice = NULL;
    m_evWake = NULL;
    m_thread = NULL;
    m_threadPriority = THREAD_PRIORITY_NORMAL;
    m_sinkFlags = 0xFFFFFFFF;
    m_posted = 0;
    m_nextBufId = 0;
    m_bufs = NULL;
    m_marks = NULL;
    m_nextMarkId = 0;
    m_sinks = NULL;
    m_nextKey = 0;
    m_claimed = m_paused = FALSE;
    m_inSend = m_resend = FALSE;
    m_trash = NULL;
    ObjectCreated();
}

void CMode::SetSettingsDefaults(int p, SvSettingsT *s)
{
    SettingsDefaults(p, s);
}

HRESULT CMode::Init(LPUNKNOWN pAudio)
{
    WAVEFORMATEX wf;
    SDATA sd;
    DWORD tid;
    HRESULT hr;

    m_pAudioUnk = pAudio;
    pAudio->AddRef();
    if (FAILED(pAudio->QueryInterface(IID_IAudio, (void **)&m_pAudio)) ||
        FAILED(pAudio->QueryInterface(IID_IAudioDest, (void **)&m_pDest)))
        return TTSERR_INVALIDINTERFACE;

    /* 16-bit output so that the volume can be scaled without loss;
     * fall back to the synthesizer's native 8-bit format */
    memset(&wf, 0, sizeof wf);
    wf.wFormatTag = WAVE_FORMAT_PCM;
    wf.nChannels = 1;
    wf.nSamplesPerSec = SV_SAMPLE_RATE;
    wf.wBitsPerSample = 16;
    wf.nBlockAlign = 2;
    wf.nAvgBytesPerSec = SV_SAMPLE_RATE * 2;
    sd.pData = &wf;
    sd.dwSize = sizeof wf;
    hr = m_pAudio->WaveFormatSet(sd);
    if (FAILED(hr)) {
        wf.wBitsPerSample = 8;
        wf.nBlockAlign = 1;
        wf.nAvgBytesPerSec = SV_SAMPLE_RATE;
        hr = m_pAudio->WaveFormatSet(sd);
        if (FAILED(hr)) return TTSERR_WAVEFORMATNOTSUPPORTED;
        m_bytesPerSample = 1;
    }

    if (FAILED(m_pAudio->PassNotify((IAudioDestNotifySink *)&m_notify, IID_IAudioDestNotifySink)))
        return E_FAIL;
    m_passed = TRUE;

    RegisterWndClass();
    m_hwnd = CreateWindowA(kWndClass, "", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, g_hInst, NULL);
    if (!m_hwnd)   /* Windows 95/NT4: no message-only windows */
        m_hwnd = CreateWindowA(kWndClass, "", WS_POPUP, 0, 0, 0, 0, NULL, NULL, g_hInst, NULL);
    if (!m_hwnd) return E_FAIL;
    SetWindowLong(m_hwnd, GWL_USERDATA, (LONG)this);

    m_evWake = CreateEventA(NULL, FALSE, FALSE, NULL);
    if (!m_evWake) return E_OUTOFMEMORY;
    m_thread = CreateThread(NULL, 0, WorkerThunk, this, 0, &tid);
    if (!m_thread) return E_OUTOFMEMORY;
    return S_OK;
}

CMode::~CMode()
{
    BufRec *b;
    PendingMark *pm;
    NotifyRec *nr;
    InBuf *ib;

    if (m_thread) {
        EnterCriticalSection(&m_cs);
        m_quit = TRUE;
        m_gen++;
        if (m_wvoice) sv_abort(m_wvoice);
        LeaveCriticalSection(&m_cs);
        SetEvent(m_evWake);
        WaitForSingleObject(m_thread, INFINITE);
        CloseHandle(m_thread);
    }
    if (m_hwnd) {
        SetWindowLong(m_hwnd, GWL_USERDATA, 0);
        DestroyWindow(m_hwnd);
    }
    /* no more audio notifications from here on */
    if (m_pAudio) {
        if (m_passed) m_pAudio->PassNotify(NULL, IID_IAudioDestNotifySink);
        m_passed = FALSE;
        if (m_claimed) {
            m_pAudio->Stop();
            m_pAudio->Flush();
            m_pAudio->UnClaim();
            m_claimed = FALSE;
        }
    }
    while ((ib = m_inHead) != NULL) {
        m_inHead = ib->next;
        free(ib->text); free(ib->byteofs); free(ib);
    }
    FreeItems(m_outHead);
    FreeItems(m_trash);
    while ((pm = m_marks) != NULL) {
        m_marks = pm->next;
        pm->sink->Release();
        delete pm;
    }
    while ((b = m_bufs) != NULL) {
        QWORD q = 0;
        m_bufs = b->next;
        if (b->sink) {
            if (m_pAudio) m_pAudio->TotalGet(&q);
            b->sink->TextDataDone(q, TTSBNS_ABORTED);
            b->sink->Release();
        }
        delete b;
    }
    while ((nr = m_sinks) != NULL) {
        m_sinks = nr->next;
        nr->sink->Release();
        delete nr;
    }
    if (m_pAudio) m_pAudio->Release();
    if (m_pDest) m_pDest->Release();
    if (m_pAudioUnk) m_pAudioUnk->Release();
    if (m_evWake) CloseHandle(m_evWake);
    DeleteCriticalSection(&m_cs);
    ObjectDestroyed();
}

/* ---------------------------------------------------------------- */
/* IUnknown                                                          */

STDMETHODIMP CMode::QueryInterface(REFIID riid, LPVOID *ppv)
{
    if (!ppv) return E_POINTER;
    *ppv = NULL;
    if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITTSCentralW))
        *ppv = (ITTSCentralW *)this;
    else if (IsEqualIID(riid, IID_ITTSCentralA))
        *ppv = (ITTSCentralA *)&m_centralA;
    else if (IsEqualIID(riid, IID_ITTSAttributesW))
        *ppv = (ITTSAttributesW *)this;
    else if (IsEqualIID(riid, IID_ITTSAttributesA))
        *ppv = (ITTSAttributesA *)this;
    else if (IsEqualIID(riid, IID_IAttributesW))
        *ppv = (IAttributesW *)this;
    else if (IsEqualIID(riid, IID_IAttributesA))
        *ppv = (IAttributesA *)this;
    else if (IsEqualIID(riid, IID_ITTSDialogsW))
        *ppv = (ITTSDialogsW *)this;
    else if (IsEqualIID(riid, IID_ITTSDialogsA))
        *ppv = (ITTSDialogsA *)this;
    else
        return E_NOINTERFACE;
    AddRef();
    return S_OK;
}

STDMETHODIMP_(ULONG) CMode::AddRef(void) { return InterlockedIncrement(&m_cRef); }

STDMETHODIMP_(ULONG) CMode::Release(void)
{
    LONG r = InterlockedDecrement(&m_cRef);
    if (!r) delete this;
    return r;
}

/* ---------------------------------------------------------------- */
/* helpers                                                           */

void CMode::FreeItems(OutItem *p)
{
    while (p) {
        OutItem *n = p->next;
        free(p->data);
        free(p);
        p = n;
    }
}

BufRec *CMode::FindBuf(DWORD id)
{
    BufRec *b;
    for (b = m_bufs; b; b = b->next)
        if (b->id == id) return b;
    return NULL;
}

/* any thread */
void CMode::PostData(void)
{
    if (InterlockedExchange(&m_posted, 1) == 0)
        PostMessageA(m_hwnd, WM_SV_DATA, 0, 0);
}

void CMode::NotifyAttrib(DWORD attr)
{
    NotifyRec *n, *next;
    for (n = m_sinks; n; n = next) {
        next = n->next;     /* the sink may unregister itself */
        ((PITTSNOTIFYSINKW)n->sink)->AttribChanged(attr);
    }
}

void CMode::NotifyAudio(BOOL start, QWORD t)
{
    NotifyRec *n, *next;
    for (n = m_sinks; n; n = next) {
        next = n->next;
        if (start) ((PITTSNOTIFYSINKW)n->sink)->AudioStart(t);
        else ((PITTSNOTIFYSINKW)n->sink)->AudioStop(t);
    }
}

LRESULT CMode::OnMessage(UINT msg, WPARAM wp, LPARAM lp)
{
    QWORD q = 0;
    (void)lp;
    AddRef();            /* an application callback may release the mode */
    switch (msg) {
    case WM_SV_DATA:
        InterlockedExchange(&m_posted, 0);
        SendAudioIfCan();
        break;
    case WM_SV_ATTRIB:
        if (wp & CHG_PITCH)  NotifyAttrib(TTSNSAC_PITCH);
        if (wp & CHG_SPEED)  NotifyAttrib(TTSNSAC_SPEED);
        if (wp & CHG_VOLUME) NotifyAttrib(TTSNSAC_VOLUME);
        break;
    case WM_SV_ASTART:
        m_pAudio->TotalGet(&q);
        NotifyAudio(TRUE, q);
        break;
    case WM_SV_ASTOP:
        m_pAudio->TotalGet(&q);
        NotifyAudio(FALSE, q);
        break;
    }
    Release();
    return 0;
}

/* ---------------------------------------------------------------- */
/* feeding the audio destination                                     */

void CMode::SendAudioIfCan(void)
{
    if (m_inSend) { m_resend = TRUE; return; }
    m_inSend = TRUE;
    AddRef();
    do {
        m_resend = FALSE;
        for (;;) {
            OutItem *it;
            BufRec *b;
            QWORD q = 0;
            DWORD gen, len = 0, pos = 0;

            if (!m_claimed) break;   /* paused before any audio was claimed */
            EnterCriticalSection(&m_cs);
            it = m_outHead;
            gen = m_gen;
            if (it) { len = it->len; pos = it->pos; }   /* the worker may append */
            LeaveCriticalSection(&m_cs);
            if (!it) break;

            b = FindBuf(it->bufId);
            if (b && !b->started) {
                b->started = TRUE;
                if (b->sink) {
                    m_pAudio->TotalGet(&q);
                    b->sink->TextDataStarted(q);
                }
                continue;            /* the callback may have reset us */
            }

            if (it->type == OUT_PCM) {
                DWORD space = 0, n;
                BOOL eof = FALSE;
                if (FAILED(m_pDest->FreeSpace(&space, &eof)) || eof) break;
                n = len - pos;
                if (n > space) n = space - space % (DWORD)m_bytesPerSample;
                if (!n) {
                    if (len > pos) break;   /* wait for IAudioDestNotifySink::FreeSpace */
                    /* an emptied item the worker could still have appended to */
                    EnterCriticalSection(&m_cs);
                    if (gen == m_gen && m_outHead == it && it->pos >= it->len) {
                        m_outHead = it->next;
                        if (!m_outHead) m_outTail = NULL;
                        it->next = m_trash;
                        m_trash = it;
                    }
                    LeaveCriticalSection(&m_cs);
                    continue;
                }
                if (FAILED(m_pDest->DataSet(it->data + pos, n))) break;
                EnterCriticalSection(&m_cs);
                if (gen == m_gen) {
                    it->pos += n;
                    m_outBytes -= n;
                    if (it->pos >= it->len) {
                        m_outHead = it->next;
                        if (!m_outHead) m_outTail = NULL;
                        it->next = m_trash;
                        m_trash = it;
                    }
                }
                LeaveCriticalSection(&m_cs);
                SetEvent(m_evWake);  /* the worker may be waiting for room */
                continue;
            }

            /* events: take the item off the queue first */
            EnterCriticalSection(&m_cs);
            if (gen == m_gen && m_outHead == it) {
                m_outHead = it->next;
                if (!m_outHead) m_outTail = NULL;
                it->next = m_trash;
                m_trash = it;
            } else it = NULL;
            LeaveCriticalSection(&m_cs);
            if (!it) continue;

            if (it->type == OUT_EVENT) {
                if (b && b->sink) {
                    PendingMark *pm = new PendingMark;
                    if (pm) {
                        pm->id = ++m_nextMarkId;
                        if (!pm->id) pm->id = ++m_nextMarkId;
                        pm->kind = it->kind;
                        pm->value = it->value;
                        pm->sink = b->sink;
                        pm->sink->AddRef();
                        pm->next = m_marks;
                        m_marks = pm;
                        m_pDest->BookMark(pm->id);
                    }
                }
            } else if (it->type == OUT_DONE) {
                if (b) {
                    BufRec **pp;
                    for (pp = &m_bufs; *pp; pp = &(*pp)->next)
                        if (*pp == b) { *pp = b->next; break; }
                    if (b->sink) {
                        m_pAudio->TotalGet(&q);
                        b->sink->TextDataDone(q, 0);
                        b->sink->Release();
                    }
                    delete b;
                }
            }
        }
    } while (m_resend);

    /* everything has been handed to the audio destination: release the
     * device; it closes after playing the rest and reports AudioStop */
    if (m_claimed && !m_paused) {
        BOOL idle;
        EnterCriticalSection(&m_cs);
        idle = !m_outHead && !m_inHead && !m_workerBusy;
        LeaveCriticalSection(&m_cs);
        if (idle && !m_bufs) {
            m_pAudio->UnClaim();
            m_claimed = FALSE;
        }
    }
    m_inSend = FALSE;
    FreeItems(m_trash);
    m_trash = NULL;
    Release();
}

/* AudioReset: drop all text and audio (app thread) */
void CMode::ResetQueues(void)
{
    InBuf *in;
    OutItem *out;
    BufRec *bufs, *b;
    PendingMark *pm;

    EnterCriticalSection(&m_cs);
    m_gen++;
    in = m_inHead;
    m_inHead = m_inTail = NULL;
    out = m_outHead;
    m_outHead = m_outTail = NULL;
    m_outBytes = 0;
    if (m_wvoice) sv_abort(m_wvoice);
    LeaveCriticalSection(&m_cs);
    SetEvent(m_evWake);

    while (in) {
        InBuf *n = in->next;
        free(in->text); free(in->byteofs); free(in);
        in = n;
    }
    if (m_inSend) {          /* SendAudioIfCan is further up the stack */
        while (out) {
            OutItem *n = out->next;
            out->next = m_trash;
            m_trash = out;
            out = n;
        }
    } else FreeItems(out);

    if (m_claimed) {
        m_pAudio->Stop();
        m_pAudio->Flush();
        m_pAudio->UnClaim();
        m_claimed = FALSE;
    } else {
        m_pAudio->Flush();
    }
    m_paused = FALSE;

    while ((pm = m_marks) != NULL) {
        m_marks = pm->next;
        pm->sink->Release();
        delete pm;
    }
    bufs = m_bufs;
    m_bufs = NULL;
    while ((b = bufs) != NULL) {
        QWORD q = 0;
        bufs = b->next;
        if (b->sink) {
            m_pAudio->TotalGet(&q);
            b->sink->TextDataDone(q, TTSBNS_ABORTED);
            b->sink->Release();
        }
        delete b;
    }
}

/* ---------------------------------------------------------------- */
/* audio destination notifications                                   */

STDMETHODIMP CAudioNotify::QueryInterface(REFIID riid, LPVOID *ppv)
{
    *ppv = NULL;
    if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IAudioDestNotifySink)) {
        *ppv = (IAudioDestNotifySink *)this;
        return S_OK;
    }
    return E_NOINTERFACE;
}

/* lives inside CMode; the mode unregisters it before it goes away */
STDMETHODIMP_(ULONG) CAudioNotify::AddRef(void) { return 1; }
STDMETHODIMP_(ULONG) CAudioNotify::Release(void) { return 1; }

STDMETHODIMP CAudioNotify::AudioStop(WORD reason)
{
    (void)reason;
    PostMessageA(m_pMode->m_hwnd, WM_SV_ASTOP, reason, 0);
    return S_OK;
}

STDMETHODIMP CAudioNotify::AudioStart(void)
{
    PostMessageA(m_pMode->m_hwnd, WM_SV_ASTART, 0, 0);
    return S_OK;
}

STDMETHODIMP CAudioNotify::FreeSpace(DWORD bytes, BOOL eof)
{
    (void)bytes; (void)eof;
    m_pMode->SendAudioIfCan();
    return S_OK;
}

STDMETHODIMP CAudioNotify::BookMark(DWORD id, BOOL flushed)
{
    CMode *m = m_pMode;
    PendingMark **pp, *pm = NULL;
    for (pp = &m->m_marks; *pp; pp = &(*pp)->next)
        if ((*pp)->id == id) {
            pm = *pp;
            *pp = pm->next;
            break;
        }
    if (!pm) return S_OK;
    m->AddRef();
    if (!flushed) {
        QWORD q = 0;
        m->m_pAudio->PosnGet(&q);
        if (pm->kind == EV_WORD) pm->sink->WordPosition(q, pm->value);
        else pm->sink->BookMark(q, pm->value);
    }
    pm->sink->Release();
    delete pm;
    m->Release();
    return S_OK;
}

/* ---------------------------------------------------------------- */
/* ITTSCentralW                                                      */

HRESULT CMode::QueueText(const WCHAR *text, DWORD *byteofs, DWORD flags,
                         VOICECHARSET cs, PITTSBUFNOTIFYSINK sink)
{
    BufRec *b, **pp;
    InBuf *ib;
    size_t n = wcslen(text);

    if (!m_paused && !m_claimed) {
        HRESULT hr = m_pAudio->Claim();
        if (FAILED(hr)) { free(byteofs); return hr; }
        m_claimed = TRUE;
        m_pAudio->Start();
    }
    ib = (InBuf *)calloc(1, sizeof *ib);
    b = new BufRec;
    if (!ib || !b) { free(ib); delete b; free(byteofs); return E_OUTOFMEMORY; }
    ib->text = (WCHAR *)malloc((n + 1) * sizeof(WCHAR));
    if (!ib->text) { free(ib); delete b; free(byteofs); return E_OUTOFMEMORY; }
    memcpy(ib->text, text, (n + 1) * sizeof(WCHAR));
    ib->byteofs = byteofs;
    ib->flags = flags;
    ib->charset = cs;
    ib->id = b->id = ++m_nextBufId;
    b->sink = sink;
    if (sink) sink->AddRef();
    b->started = FALSE;
    b->next = NULL;
    for (pp = &m_bufs; *pp; pp = &(*pp)->next) ;
    *pp = b;

    EnterCriticalSection(&m_cs);
    ib->gen = m_gen;
    if (m_inTail) m_inTail->next = ib; else m_inHead = ib;
    m_inTail = ib;
    LeaveCriticalSection(&m_cs);
    SetEvent(m_evWake);
    return S_OK;
}

STDMETHODIMP CMode::TextData(VOICECHARSET cs, DWORD flags, SDATA d, PVOID sink, IID iid)
{
    WCHAR *t;
    DWORD n, i;
    HRESULT hr;
    if (!d.pData) return E_INVALIDARG;
    if (cs != CHARSET_TEXT && cs != CHARSET_ENGINEPHONETIC) return TTSERR_INVALIDCHAR;
    if (sink && !IsEqualIID(iid, IID_ITTSBufNotifySink)) return TTSERR_INVALIDINTERFACE;
    n = d.dwSize / sizeof(WCHAR);
    for (i = 0; i < n && ((WCHAR *)d.pData)[i]; i++) ;
    t = (WCHAR *)malloc((i + 1) * sizeof(WCHAR));
    if (!t) return E_OUTOFMEMORY;
    memcpy(t, d.pData, i * sizeof(WCHAR));
    t[i] = 0;
    hr = QueueText(t, NULL, flags, cs, (PITTSBUFNOTIFYSINK)sink);
    free(t);
    return hr;
}

STDMETHODIMP CMode::Inject(PCWSTR text)
{
    if (!text) return E_INVALIDARG;
    return InjectTags(text);
}

STDMETHODIMP CMode::ModeGet(PTTSMODEINFOW mi)
{
    int p;
    if (!mi) return E_INVALIDARG;
    EnterCriticalSection(&m_cs);
    p = m_set.personality;
    LeaveCriticalSection(&m_cs);
    if (p != m_mode) ModeInfoFill(p, mi);     /* changed by \Vce\ */
    else *mi = m_info;
    return S_OK;
}

STDMETHODIMP CMode::Phoneme(VOICECHARSET cs, DWORD flags, SDATA d, PSDATA out)
{
    WCHAR *t;
    DWORD n, i;
    HRESULT hr;
    if (!out || !d.pData) return E_INVALIDARG;
    out->pData = NULL;
    out->dwSize = 0;
    if (cs != CHARSET_ENGINEPHONETIC) return TTSERR_NOTSUPPORTED;
    n = d.dwSize / sizeof(WCHAR);
    if (!n) n = 0x7FFFFFFF;
    for (i = 0; i < n && ((WCHAR *)d.pData)[i]; i++) ;
    t = (WCHAR *)malloc((i + 1) * sizeof(WCHAR));
    if (!t) return E_OUTOFMEMORY;
    memcpy(t, d.pData, i * sizeof(WCHAR));
    t[i] = 0;
    hr = PhonemeConvert(flags, t, TRUE, out);
    free(t);
    return hr;
}

HRESULT CMode::PhonemeConvert(DWORD flags, const WCHAR *text, BOOL wide, PSDATA out)
{
    char *tin, *ph;
    const char *s;
    DWORD len;
    tin = SvCleanText(text, (flags & TTSDATAFLAG_TAGGED) != 0);
    if (!tin) return E_OUTOFMEMORY;
    ph = SvTranslate(tin, NULL, NULL, 0, FALSE);
    free(tin);
    if (!ph) return E_OUTOFMEMORY;
    s = ph;
    while (*s == ' ') s++;
    len = lstrlenA(s);
    if (wide) {
        out->dwSize = (len + 1) * sizeof(WCHAR);
        out->pData = CoTaskMemAlloc(out->dwSize);
        if (out->pData) MultiByteToWideChar(CP_ACP, 0, s, -1, (WCHAR *)out->pData, len + 1);
    } else {
        out->dwSize = len + 1;
        out->pData = CoTaskMemAlloc(out->dwSize);
        if (out->pData) memcpy(out->pData, s, len + 1);
    }
    free(ph);
    if (!out->pData) { out->dwSize = 0; return E_OUTOFMEMORY; }
    return S_OK;
}

STDMETHODIMP CMode::PosnGet(PQWORD q)
{
    if (!q) return E_INVALIDARG;
    return m_pAudio->PosnGet(q);
}

STDMETHODIMP CMode::ToFileTime(PQWORD q, FILETIME *ft)
{
    if (!q || !ft) return E_INVALIDARG;
    return m_pAudio->ToFileTime(q, ft);
}

STDMETHODIMP CMode::AudioPause(void)
{
    if (m_paused) return TTSERR_ALREADYPAUSED;
    m_paused = TRUE;
    if (m_claimed) m_pAudio->Stop();
    return S_OK;
}

STDMETHODIMP CMode::AudioResume(void)
{
    BOOL work;
    if (!m_paused) return TTSERR_NOTPAUSED;
    EnterCriticalSection(&m_cs);
    work = m_outHead || m_inHead || m_workerBusy;
    LeaveCriticalSection(&m_cs);
    if (!m_claimed && (work || m_bufs)) {
        HRESULT hr = m_pAudio->Claim();
        if (FAILED(hr)) return hr;
        m_claimed = TRUE;
    }
    m_paused = FALSE;
    if (m_claimed) m_pAudio->Start();
    SendAudioIfCan();
    return S_OK;
}

STDMETHODIMP CMode::AudioReset(void)
{
    AddRef();
    ResetQueues();
    Release();
    return S_OK;
}

STDMETHODIMP CMode::Register(PVOID sink, IID iid, DWORD *key)
{
    NotifyRec *n, **pp;
    if (!sink || !key) return E_INVALIDARG;
    if (!IsEqualIID(iid, IID_ITTSNotifySinkW) && !IsEqualIID(iid, IID_ITTSNotifySinkA) &&
        !IsEqualIID(iid, IID_ITTSNotifySink2W) && !IsEqualIID(iid, IID_ITTSNotifySink2A))
        return TTSERR_INVALIDINTERFACE;
    n = new NotifyRec;
    if (!n) return E_OUTOFMEMORY;
    n->key = ++m_nextKey;
    n->sink = (LPUNKNOWN)sink;
    n->sink->AddRef();
    n->wide = IsEqualIID(iid, IID_ITTSNotifySinkW) || IsEqualIID(iid, IID_ITTSNotifySink2W);
    n->next = NULL;
    for (pp = &m_sinks; *pp; pp = &(*pp)->next) ;
    *pp = n;
    *key = n->key;
    return S_OK;
}

STDMETHODIMP CMode::UnRegister(DWORD key)
{
    NotifyRec **pp, *n;
    for (pp = &m_sinks; *pp; pp = &(*pp)->next)
        if ((*pp)->key == key) {
            n = *pp;
            *pp = n->next;
            n->sink->Release();
            delete n;
            return S_OK;
        }
    return TTSERR_INVALIDKEY;
}

/* ---------------------------------------------------------------- */
/* ITTSCentralA                                                      */

STDMETHODIMP CCentralA::QueryInterface(REFIID riid, LPVOID *ppv) { return m_pMode->QueryInterface(riid, ppv); }
STDMETHODIMP_(ULONG) CCentralA::AddRef(void) { return m_pMode->AddRef(); }
STDMETHODIMP_(ULONG) CCentralA::Release(void) { return m_pMode->Release(); }

/* ANSI -> Unicode, remembering the byte offset of every character */
static WCHAR *AnsiToWide(const char *s, DWORD max, DWORD **pofs)
{
    DWORD n, i, k = 0;
    WCHAR *w;
    DWORD *ofs;
    for (n = 0; n < max && s[n]; n++) ;
    w = (WCHAR *)malloc((n + 1) * sizeof(WCHAR));
    ofs = (DWORD *)malloc((n + 1) * sizeof(DWORD));
    if (!w || !ofs) { free(w); free(ofs); return NULL; }
    for (i = 0; i < n; ) {
        int len = IsDBCSLeadByte((BYTE)s[i]) && i + 1 < n ? 2 : 1;
        if (MultiByteToWideChar(CP_ACP, 0, s + i, len, w + k, 1) != 1) w[k] = L'?';
        ofs[k++] = i;
        i += len;
    }
    w[k] = 0;
    ofs[k] = n;
    if (pofs) *pofs = ofs; else free(ofs);
    return w;
}

STDMETHODIMP CCentralA::Inject(PCSTR text)
{
    WCHAR *w;
    HRESULT hr;
    if (!text) return E_INVALIDARG;
    w = AnsiToWide(text, 0x7FFFFFFF, NULL);
    if (!w) return E_OUTOFMEMORY;
    hr = m_pMode->InjectTags(w);
    free(w);
    return hr;
}

STDMETHODIMP CCentralA::ModeGet(PTTSMODEINFOA mi)
{
    TTSMODEINFOW w;
    HRESULT hr;
    if (!mi) return E_INVALIDARG;
    hr = m_pMode->ModeGet(&w);
    if (SUCCEEDED(hr)) ModeInfoToA(&w, mi);
    return hr;
}

STDMETHODIMP CCentralA::Phoneme(VOICECHARSET cs, DWORD flags, SDATA d, PSDATA out)
{
    WCHAR *w;
    HRESULT hr;
    if (!out || !d.pData) return E_INVALIDARG;
    out->pData = NULL;
    out->dwSize = 0;
    if (cs != CHARSET_ENGINEPHONETIC) return TTSERR_NOTSUPPORTED;
    w = AnsiToWide((const char *)d.pData, d.dwSize ? d.dwSize : 0x7FFFFFFF, NULL);
    if (!w) return E_OUTOFMEMORY;
    hr = m_pMode->PhonemeConvert(flags, w, FALSE, out);
    free(w);
    return hr;
}

STDMETHODIMP CCentralA::PosnGet(PQWORD q) { return m_pMode->PosnGet(q); }

STDMETHODIMP CCentralA::TextData(VOICECHARSET cs, DWORD flags, SDATA d, PVOID sink, IID iid)
{
    WCHAR *w;
    DWORD *ofs = NULL;
    HRESULT hr;
    if (!d.pData) return E_INVALIDARG;
    if (cs != CHARSET_TEXT && cs != CHARSET_ENGINEPHONETIC) return TTSERR_INVALIDCHAR;
    if (sink && !IsEqualIID(iid, IID_ITTSBufNotifySink)) return TTSERR_INVALIDINTERFACE;
    w = AnsiToWide((const char *)d.pData, d.dwSize, &ofs);
    if (!w) return E_OUTOFMEMORY;
    hr = m_pMode->QueueText(w, ofs, flags, cs, (PITTSBUFNOTIFYSINK)sink);   /* takes ofs */
    free(w);
    return hr;
}

STDMETHODIMP CCentralA::ToFileTime(PQWORD q, FILETIME *ft) { return m_pMode->ToFileTime(q, ft); }
STDMETHODIMP CCentralA::AudioPause(void) { return m_pMode->AudioPause(); }
STDMETHODIMP CCentralA::AudioResume(void) { return m_pMode->AudioResume(); }
STDMETHODIMP CCentralA::AudioReset(void) { return m_pMode->AudioReset(); }
STDMETHODIMP CCentralA::Register(PVOID s, IID iid, DWORD *k) { return m_pMode->Register(s, iid, k); }
STDMETHODIMP CCentralA::UnRegister(DWORD k) { return m_pMode->UnRegister(k); }

/* ---------------------------------------------------------------- */
/* ITTSAttributes                                                    */

void CMode::GetSettings(SvSettingsT *s)
{
    EnterCriticalSection(&m_cs);
    *s = m_set;
    LeaveCriticalSection(&m_cs);
}

STDMETHODIMP CMode::PitchGet(WORD *p)
{
    if (!p) return E_INVALIDARG;
    EnterCriticalSection(&m_cs);
    *p = (WORD)m_set.pitch;
    LeaveCriticalSection(&m_cs);
    return S_OK;
}

STDMETHODIMP CMode::PitchSet(WORD p)
{
    EnterCriticalSection(&m_cs);
    m_set.pitch = ClampInt(p, 10, 2000);
    LeaveCriticalSection(&m_cs);
    NotifyAttrib(TTSNSAC_PITCH);
    return S_OK;
}

STDMETHODIMP CMode::RealTimeGet(DWORD *p)
{
    if (!p) return E_INVALIDARG;
    *p = m_realtime;
    return S_OK;
}

STDMETHODIMP CMode::RealTimeSet(DWORD v)
{
    m_realtime = v;
    NotifyAttrib(TTSNSAC_REALTIME);
    return S_OK;
}

STDMETHODIMP CMode::SpeedGet(DWORD *p)
{
    if (!p) return E_INVALIDARG;
    EnterCriticalSection(&m_cs);
    *p = (DWORD)m_set.rate;
    LeaveCriticalSection(&m_cs);
    return S_OK;
}

STDMETHODIMP CMode::SpeedSet(DWORD v)
{
    EnterCriticalSection(&m_cs);
    m_set.rate = ClampInt(v > 0x7FFFFFFF ? 0x7FFFFFFF : (long)v, 20, 500);
    LeaveCriticalSection(&m_cs);
    NotifyAttrib(TTSNSAC_SPEED);
    return S_OK;
}

STDMETHODIMP CMode::VolumeGet(DWORD *p)
{
    if (!p) return E_INVALIDARG;
    EnterCriticalSection(&m_cs);
    *p = m_set.volume;
    LeaveCriticalSection(&m_cs);
    return S_OK;
}

STDMETHODIMP CMode::VolumeSet(DWORD v)
{
    EnterCriticalSection(&m_cs);
    m_set.volume = v;              /* takes effect with the next sentence */
    LeaveCriticalSection(&m_cs);
    NotifyAttrib(TTSNSAC_VOLUME);
    return S_OK;
}

/* ---------------------------------------------------------------- */
/* IAttributes                                                       */

#define REL_ONE 0x10000UL

static DWORD RelGet(long v, long def)
{
    if (def <= 0) return REL_ONE;
    return (DWORD)((double)v * REL_ONE / def + 0.5);
}

static long RelSet(DWORD rel, long def)
{
    return (long)((double)rel * def / REL_ONE + 0.5);
}

/* pitch range: the synthesizer's range is a percentage of its normal
 * contour; SAPI's is in Hz.  100% is taken as half the base pitch. */
static long RangeHz(const SvSettingsT *s) { return (long)s->f0range * s->pitch / 200; }

STDMETHODIMP CMode::DWORDGet(DWORD attr, DWORD *p)
{
    SvSettingsT s;
    const SvModeDesc *d;
    if (!p) return E_INVALIDARG;
    GetSettings(&s);
    d = &g_modes[s.personality];
    switch (attr) {
    case TTSATTR_PITCH:                *p = s.pitch; break;
    case TTSATTR_SPEED:                *p = s.rate; break;
    case TTSATTR_VOLUME:               *p = s.volume; break;
    case TTSATTR_REALTIME:             *p = m_realtime; break;
    case TTSATTR_PITCHDEFAULT:         *p = d->pitch; break;
    case TTSATTR_PITCHMAX:             *p = 2000; break;
    case TTSATTR_PITCHMIN:             *p = 10; break;
    case TTSATTR_PITCHRELATIVE:        *p = RelGet(s.pitch, d->pitch); break;
    case TTSATTR_PITCHRELATIVEMAX:     *p = RelGet(2000, d->pitch); break;
    case TTSATTR_PITCHRELATIVEMIN:     *p = RelGet(10, d->pitch); break;
    case TTSATTR_SPEEDDEFAULT:         *p = d->rate; break;
    case TTSATTR_SPEEDMAX:             *p = 500; break;
    case TTSATTR_SPEEDMIN:             *p = 20; break;
    case TTSATTR_SPEEDRELATIVE:        *p = RelGet(s.rate, d->rate); break;
    case TTSATTR_SPEEDRELATIVEMAX:     *p = RelGet(500, d->rate); break;
    case TTSATTR_SPEEDRELATIVEMIN:     *p = RelGet(20, d->rate); break;
    case TTSATTR_VOLUMEDEFAULT:        *p = 0xFFFFFFFF; break;
    case TTSATTR_PITCHRANGE:           *p = RangeHz(&s); break;
    case TTSATTR_PITCHRANGEDEFAULT:    *p = (DWORD)d->f0range * s.pitch / 200; break;
    case TTSATTR_PITCHRANGEMAX:        *p = (DWORD)500 * s.pitch / 200; break;
    case TTSATTR_PITCHRANGEMIN:        *p = 0; break;
    case TTSATTR_PITCHRANGERELATIVE:   *p = RelGet(s.f0range, d->f0range); break;
    case TTSATTR_PITCHRANGERELATIVEMAX:*p = RelGet(500, d->f0range); break;
    case TTSATTR_PITCHRANGERELATIVEMIN:*p = 0; break;
    case TTSATTR_THREADPRIORITY:       *p = (DWORD)m_threadPriority; break;
    case TTSATTR_SINKFLAGS:            *p = m_sinkFlags; break;
    default: return TTSERR_NOTSUPPORTED;
    }
    return S_OK;
}

STDMETHODIMP CMode::DWORDSet(DWORD attr, DWORD v)
{
    const SvModeDesc *d;
    DWORD chg = 0;
    long lv = v > 0x7FFFFFFF ? 0x7FFFFFFF : (long)v;
    switch (attr) {
    case TTSATTR_PITCH:    return PitchSet((WORD)ClampInt(lv, 0, 0xFFFF));
    case TTSATTR_SPEED:    return SpeedSet(v);
    case TTSATTR_VOLUME:   return VolumeSet(v);
    case TTSATTR_REALTIME: return RealTimeSet(v);
    case TTSATTR_THREADPRIORITY:
        m_threadPriority = (int)v;
        SetThreadPriority(m_thread, (int)v);
        return S_OK;
    case TTSATTR_SINKFLAGS:
        m_sinkFlags = v;
        return S_OK;
    }
    EnterCriticalSection(&m_cs);
    d = &g_modes[m_set.personality];
    switch (attr) {
    case TTSATTR_PITCHRELATIVE:
        m_set.pitch = ClampInt(RelSet(v, d->pitch), 10, 2000); chg = CHG_PITCH; break;
    case TTSATTR_SPEEDRELATIVE:
        m_set.rate = ClampInt(RelSet(v, d->rate), 20, 500); chg = CHG_SPEED; break;
    case TTSATTR_PITCHRANGE:
        m_set.f0range = ClampInt(m_set.pitch ? lv * 200 / m_set.pitch : 100, 0, 500); chg = CHG_OTHER; break;
    case TTSATTR_PITCHRANGERELATIVE:
        m_set.f0range = ClampInt(RelSet(v, d->f0range), 0, 500); chg = CHG_OTHER; break;
    }
    LeaveCriticalSection(&m_cs);
    if (!chg) return TTSERR_NOTSUPPORTED;
    if (chg & CHG_PITCH) NotifyAttrib(TTSNSAC_PITCH);
    if (chg & CHG_SPEED) NotifyAttrib(TTSNSAC_SPEED);
    return S_OK;
}

STDMETHODIMP CMode::StringGet(DWORD, PWSTR, DWORD, DWORD *) { return TTSERR_NOTSUPPORTED; }
STDMETHODIMP CMode::StringGet(DWORD, PSTR, DWORD, DWORD *)  { return TTSERR_NOTSUPPORTED; }
STDMETHODIMP CMode::StringSet(DWORD, PCWSTR) { return TTSERR_NOTSUPPORTED; }
STDMETHODIMP CMode::StringSet(DWORD, PCSTR)  { return TTSERR_NOTSUPPORTED; }
STDMETHODIMP CMode::MemoryGet(DWORD, PVOID *, DWORD *) { return TTSERR_NOTSUPPORTED; }
STDMETHODIMP CMode::MemorySet(DWORD, PVOID, DWORD) { return TTSERR_NOTSUPPORTED; }

/* ---------------------------------------------------------------- */
/* ITTSDialogs                                                       */

static HRESULT Box(HWND parent, const char *title, const char *text)
{
    if (parent && !IsWindow(parent)) return TTSERR_INVALIDWINDOW;
    MessageBoxA(parent, text, title, MB_OK | MB_ICONINFORMATION);
    return S_OK;
}

static char *TitleA(PCWSTR t, char *buf, int n, const char *def)
{
    if (!t) return (char *)def;
    WideCharToMultiByte(CP_ACP, 0, t, -1, buf, n, NULL, NULL);
    buf[n - 1] = 0;
    return buf;
}

static const char kAbout[] =
    "SVTTS SAPI 4 engine\r\n\r\n"
    "A reimplementation of the SoftVoice text-to-speech synthesizer "
    "(SoftVoice, Inc. 1993-95).";

static const char kLexicon[] =
    "This engine does not have a user lexicon.";

STDMETHODIMP CMode::AboutDlg(HWND h, PCWSTR t)
{
    char b[256];
    return Box(h, TitleA(t, b, sizeof b, "About SVTTS"), kAbout);
}
STDMETHODIMP CMode::AboutDlg(HWND h, PCSTR t) { return Box(h, t ? t : "About SVTTS", kAbout); }

STDMETHODIMP CMode::LexiconDlg(HWND h, PCWSTR t)
{
    char b[256];
    return Box(h, TitleA(t, b, sizeof b, "SVTTS Lexicon"), kLexicon);
}
STDMETHODIMP CMode::LexiconDlg(HWND h, PCSTR t) { return Box(h, t ? t : "SVTTS Lexicon", kLexicon); }

STDMETHODIMP CMode::GeneralDlg(HWND h, PCWSTR t)
{
    char b[256];
    return GeneralDialog(h, TitleA(t, b, sizeof b, NULL));
}
STDMETHODIMP CMode::GeneralDlg(HWND h, PCSTR t) { return GeneralDialog(h, t); }

STDMETHODIMP CMode::TranslateDlg(HWND, PCWSTR) { return TTSERR_NOTSUPPORTED; }
STDMETHODIMP CMode::TranslateDlg(HWND, PCSTR)  { return TTSERR_NOTSUPPORTED; }
