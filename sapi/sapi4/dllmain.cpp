/*
 * dllmain.cpp - DLL entry points, class factory, mode enumerator and
 * self-registration (DllRegisterServer / DllUnregisterServer).
 */
#include "svsapi.h"
#include <olectl.h>

STDAPI DllRegisterServer(void);
STDAPI DllUnregisterServer(void);

HINSTANCE g_hInst;
LONG g_cObjects = 0;
LONG g_cLocks = 0;

void ObjectCreated(void)   { InterlockedIncrement(&g_cObjects); }
void ObjectDestroyed(void) { InterlockedDecrement(&g_cObjects); }

BOOL WINAPI DllMain(HINSTANCE hInst, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        g_hInst = hInst;
        DisableThreadLibraryCalls(hInst);
        VoicesInit();
    }
    return TRUE;
}

STDAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, LPVOID *ppv)
{
    CEngineFactory *f;
    HRESULT hr;
    if (!ppv) return E_POINTER;
    *ppv = NULL;
    if (!IsEqualCLSID(rclsid, CLSID_SVTTSEngine)) return CLASS_E_CLASSNOTAVAILABLE;
    f = new CEngineFactory;
    if (!f) return E_OUTOFMEMORY;
    hr = f->QueryInterface(riid, ppv);
    f->Release();
    return hr;
}

STDAPI DllCanUnloadNow(void)
{
    return (g_cObjects == 0 && g_cLocks == 0) ? S_OK : S_FALSE;
}

/* ---------------------------------------------------------------- */
/* registration                                                      */

static const char kEngineKey[] = "SOFTWARE\\Voice\\TextToSpeech\\Engine";

static void ClsidString(char *s)
{
    WCHAR w[64];
    StringFromGUID2(CLSID_SVTTSEngine, w, 64);
    WideCharToMultiByte(CP_ACP, 0, w, -1, s, 64, NULL, NULL);
}

static LONG SetStr(HKEY root, const char *sub, const char *name, const char *val)
{
    HKEY k;
    LONG r = RegCreateKeyExA(root, sub, 0, NULL, 0, KEY_WRITE, NULL, &k, NULL);
    if (r != ERROR_SUCCESS) return r;
    r = RegSetValueExA(k, name, 0, REG_SZ, (const BYTE *)val, lstrlenA(val) + 1);
    RegCloseKey(k);
    return r;
}

/* delete a key and its subkeys (RegDeleteKey on NT does not recurse) */
static void DeleteTree(HKEY root, const char *sub)
{
    HKEY k;
    char name[256];
    DWORD n;
    if (RegOpenKeyExA(root, sub, 0, KEY_ALL_ACCESS, &k) != ERROR_SUCCESS) return;
    for (;;) {
        char path[512];
        n = sizeof name;
        if (RegEnumKeyExA(k, 0, name, &n, NULL, NULL, NULL, NULL) != ERROR_SUCCESS) break;
        wsprintfA(path, "%s\\%s", sub, name);
        DeleteTree(root, path);
    }
    RegCloseKey(k);
    RegDeleteKeyA(root, sub);
}

STDAPI DllRegisterServer(void)
{
    char clsid[64], key[128], path[MAX_PATH];
    LONG r;
    ClsidString(clsid);
    if (!GetModuleFileNameA(g_hInst, path, sizeof path)) return E_FAIL;

    wsprintfA(key, "CLSID\\%s", clsid);
    r = SetStr(HKEY_CLASSES_ROOT, key, NULL, "SVTTS SoftVoice SAPI 4 Engine");
    if (r == ERROR_SUCCESS) {
        wsprintfA(key, "CLSID\\%s\\InprocServer32", clsid);
        r = SetStr(HKEY_CLASSES_ROOT, key, NULL, path);
    }
    if (r == ERROR_SUCCESS)
        r = SetStr(HKEY_CLASSES_ROOT, key, "ThreadingModel", "Apartment");
    if (r == ERROR_SUCCESS)
        r = SetStr(HKEY_LOCAL_MACHINE, kEngineKey, SV_ENGINE_NAME, clsid);
    if (r != ERROR_SUCCESS) {
        DllUnregisterServer();
        return r == ERROR_ACCESS_DENIED ? E_ACCESSDENIED : SELFREG_E_CLASS;
    }
    return S_OK;
}

STDAPI DllUnregisterServer(void)
{
    char clsid[64], key[128];
    HKEY k;
    ClsidString(clsid);
    wsprintfA(key, "CLSID\\%s", clsid);
    DeleteTree(HKEY_CLASSES_ROOT, key);
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, kEngineKey, 0, KEY_ALL_ACCESS, &k) == ERROR_SUCCESS) {
        RegDeleteValueA(k, SV_ENGINE_NAME);
        RegCloseKey(k);
    }
    return S_OK;
}

/* ---------------------------------------------------------------- */
/* class factory                                                     */

STDMETHODIMP CEngineFactory::QueryInterface(REFIID riid, LPVOID *ppv)
{
    *ppv = NULL;
    if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IClassFactory))
        *ppv = (IClassFactory *)this;
    else
        return E_NOINTERFACE;
    AddRef();
    return S_OK;
}

STDMETHODIMP_(ULONG) CEngineFactory::AddRef(void) { return InterlockedIncrement(&m_cRef); }

STDMETHODIMP_(ULONG) CEngineFactory::Release(void)
{
    LONG r = InterlockedDecrement(&m_cRef);
    if (!r) delete this;
    return r;
}

STDMETHODIMP CEngineFactory::CreateInstance(LPUNKNOWN outer, REFIID riid, LPVOID *ppv)
{
    CEngineEnum *e;
    HRESULT hr;
    if (!ppv) return E_POINTER;
    *ppv = NULL;
    if (outer) return CLASS_E_NOAGGREGATION;
    e = new CEngineEnum;
    if (!e) return E_OUTOFMEMORY;
    hr = e->QueryInterface(riid, ppv);
    e->Release();
    return hr;
}

STDMETHODIMP CEngineFactory::LockServer(BOOL lock)
{
    if (lock) InterlockedIncrement(&g_cLocks);
    else InterlockedDecrement(&g_cLocks);
    return S_OK;
}

/* ---------------------------------------------------------------- */
/* mode enumerator                                                   */

CEngineEnum::CEngineEnum(DWORD pos) : m_cRef(1), m_pos(pos) { ObjectCreated(); }
CEngineEnum::~CEngineEnum() { ObjectDestroyed(); }

STDMETHODIMP CEngineEnum::QueryInterface(REFIID riid, LPVOID *ppv)
{
    *ppv = NULL;
    if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITTSEnumW))
        *ppv = (ITTSEnumW *)this;
    else if (IsEqualIID(riid, IID_ITTSEnumA))
        *ppv = (ITTSEnumA *)this;
    else
        return E_NOINTERFACE;
    AddRef();
    return S_OK;
}

STDMETHODIMP_(ULONG) CEngineEnum::AddRef(void) { return InterlockedIncrement(&m_cRef); }

STDMETHODIMP_(ULONG) CEngineEnum::Release(void)
{
    LONG r = InterlockedDecrement(&m_cRef);
    if (!r) delete this;
    return r;
}

STDMETHODIMP CEngineEnum::Next(ULONG cel, PTTSMODEINFOW info, ULONG *fetched)
{
    ULONG n = 0;
    if (!info || (cel != 1 && !fetched)) return E_INVALIDARG;
    while (n < cel && m_pos < SV_NUM_MODES)
        ModeInfoFill((int)m_pos++, &info[n++]);
    if (fetched) *fetched = n;
    return n == cel ? S_OK : S_FALSE;
}

STDMETHODIMP CEngineEnum::Next(ULONG cel, PTTSMODEINFOA info, ULONG *fetched)
{
    ULONG n = 0;
    TTSMODEINFOW w;
    if (!info || (cel != 1 && !fetched)) return E_INVALIDARG;
    while (n < cel && m_pos < SV_NUM_MODES) {
        ModeInfoFill((int)m_pos++, &w);
        ModeInfoToA(&w, &info[n++]);
    }
    if (fetched) *fetched = n;
    return n == cel ? S_OK : S_FALSE;
}

STDMETHODIMP CEngineEnum::Skip(ULONG cel)
{
    m_pos += cel;
    if (m_pos > SV_NUM_MODES) { m_pos = SV_NUM_MODES; return S_FALSE; }
    return S_OK;
}

STDMETHODIMP CEngineEnum::Reset(void)
{
    m_pos = 0;
    return S_OK;
}

STDMETHODIMP CEngineEnum::Clone(ITTSEnumW **pp)
{
    CEngineEnum *e;
    if (!pp) return E_INVALIDARG;
    e = new CEngineEnum(m_pos);
    if (!e) return E_OUTOFMEMORY;
    *pp = (ITTSEnumW *)e;
    return S_OK;
}

STDMETHODIMP CEngineEnum::Clone(ITTSEnumA **pp)
{
    CEngineEnum *e;
    if (!pp) return E_INVALIDARG;
    e = new CEngineEnum(m_pos);
    if (!e) return E_OUTOFMEMORY;
    *pp = (ITTSEnumA *)e;
    return S_OK;
}

static HRESULT SelectMode(GUID g, REFIID riid, LPVOID *pp, LPUNKNOWN audio)
{
    CMode *m;
    HRESULT hr;
    int n;
    if (!pp || !audio) return E_INVALIDARG;
    *pp = NULL;
    n = ModeFromGuid(g);
    if (n < 0) return TTSERR_INVALIDMODE;
    m = new CMode(n);
    if (!m) return E_OUTOFMEMORY;
    hr = m->Init(audio);
    if (SUCCEEDED(hr)) hr = m->QueryInterface(riid, pp);
    m->Release();
    return hr;
}

STDMETHODIMP CEngineEnum::Select(GUID g, PITTSCENTRALW *pp, LPUNKNOWN audio)
{
    return SelectMode(g, IID_ITTSCentralW, (LPVOID *)pp, audio);
}

STDMETHODIMP CEngineEnum::Select(GUID g, PITTSCENTRALA *pp, LPUNKNOWN audio)
{
    return SelectMode(g, IID_ITTSCentralA, (LPVOID *)pp, audio);
}
