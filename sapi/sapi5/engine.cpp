/*
 * engine.cpp - the engine object: ISpTTSEngine and ISpObjectWithToken.
 */
#include "svsapi5.h"

CEngine::CEngine() : m_cRef(1), m_pToken(NULL), m_personality(0)
{
    ObjectCreated();
}

CEngine::~CEngine()
{
    if (m_pToken) m_pToken->Release();
    ObjectDestroyed();
}

STDMETHODIMP CEngine::QueryInterface(REFIID riid, LPVOID *ppv)
{
    if (!ppv) return E_POINTER;
    *ppv = NULL;
    if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ISpTTSEngine))
        *ppv = (ISpTTSEngine *)this;
    else if (IsEqualIID(riid, IID_ISpObjectWithToken))
        *ppv = (ISpObjectWithToken *)this;
    else
        return E_NOINTERFACE;
    AddRef();
    return S_OK;
}

STDMETHODIMP_(ULONG) CEngine::AddRef(void) { return InterlockedIncrement(&m_cRef); }

STDMETHODIMP_(ULONG) CEngine::Release(void)
{
    LONG r = InterlockedDecrement(&m_cRef);
    if (!r) delete this;
    return r;
}

/* ---------------------------------------------------------------- */
/* ISpObjectWithToken                                                */

STDMETHODIMP CEngine::SetObjectToken(ISpObjectToken *pToken)
{
    int n;
    if (!pToken) return E_INVALIDARG;
    if (m_pToken) return SPERR_ALREADY_INITIALIZED;
    n = TokenPersonality(pToken);
    m_personality = n < 0 ? 0 : n;
    m_pToken = pToken;
    m_pToken->AddRef();
    return S_OK;
}

STDMETHODIMP CEngine::GetObjectToken(ISpObjectToken **ppToken)
{
    if (!ppToken) return E_POINTER;
    *ppToken = m_pToken;
    if (!m_pToken) return S_FALSE;
    m_pToken->AddRef();
    return S_OK;
}

/* ---------------------------------------------------------------- */
/* ISpTTSEngine                                                      */

/* the synthesizer's own format: 11025 Hz, 16-bit, mono (SAPI converts it
 * to whatever the output needs) */
STDMETHODIMP CEngine::GetOutputFormat(const GUID *pTargetFmtId, const WAVEFORMATEX *pTargetWaveFormatEx,
                                      GUID *pOutputFormatId, WAVEFORMATEX **ppCoMemOutputWaveFormatEx)
{
    WAVEFORMATEX *w;
    (void)pTargetFmtId;
    (void)pTargetWaveFormatEx;
    if (!pOutputFormatId || !ppCoMemOutputWaveFormatEx) return E_POINTER;
    *ppCoMemOutputWaveFormatEx = NULL;
    w = (WAVEFORMATEX *)CoTaskMemAlloc(sizeof *w);
    if (!w) return E_OUTOFMEMORY;
    w->wFormatTag = WAVE_FORMAT_PCM;
    w->nChannels = 1;
    w->nSamplesPerSec = SV_SAMPLE_RATE;
    w->wBitsPerSample = 16;
    w->nBlockAlign = 2;
    w->nAvgBytesPerSec = SV_SAMPLE_RATE * 2;
    w->cbSize = 0;
    *pOutputFormatId = SPDFID_WaveFormatEx;
    *ppCoMemOutputWaveFormatEx = w;
    return S_OK;
}

STDMETHODIMP CEngine::Speak(DWORD dwSpeakFlags, REFGUID rguidFormatId,
                            const WAVEFORMATEX *pWaveFormatEx,
                            const SPVTEXTFRAG *pTextFragList, ISpTTSEngineSite *pOutputSite)
{
    SvDlgSettings set;
    if (!pOutputSite) return E_INVALIDARG;
    if (!IsEqualGUID(rguidFormatId, SPDFID_WaveFormatEx) || !pWaveFormatEx ||
        pWaveFormatEx->wFormatTag != WAVE_FORMAT_PCM || pWaveFormatEx->nChannels != 1 ||
        pWaveFormatEx->wBitsPerSample != 16 || pWaveFormatEx->nSamplesPerSec != SV_SAMPLE_RATE)
        return SPERR_UNSUPPORTED_FORMAT;
    /* read every time: the settings dialog may have changed them */
    LoadVoiceSettings(m_personality, &set);
    return SvSpeak(&set, dwSpeakFlags, pTextFragList, pOutputSite);
}
