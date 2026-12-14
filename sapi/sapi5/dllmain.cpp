/*
 * dllmain.cpp - DLL entry points, class factory and self-registration
 * (the COM classes and one SAPI 5 voice token per personality).
 */
#include "svsapi5.h"
#include <olectl.h>

STDAPI DllRegisterServer(void);
STDAPI DllUnregisterServer(void);

HINSTANCE g_hInst;
static LONG g_cObjects = 0;
static LONG g_cLocks = 0;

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
    if (IsEqualCLSID(rclsid, CLSID_SVTTS5Engine)) f = new CEngineFactory(FALSE);
    else if (IsEqualCLSID(rclsid, CLSID_SVTTS5SettingsUI)) f = new CEngineFactory(TRUE);
    else return CLASS_E_CLASSNOTAVAILABLE;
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

static const char kTokens[] = "SOFTWARE\\Microsoft\\Speech\\Voices\\Tokens";

static void ClsidString(char *s, REFCLSID c = CLSID_SVTTS5Engine)
{
    WCHAR w[64];
    StringFromGUID2(c, w, 64);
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

static LONG SetDword(HKEY root, const char *sub, const char *name, DWORD val)
{
    HKEY k;
    LONG r = RegCreateKeyExA(root, sub, 0, NULL, 0, KEY_WRITE, NULL, &k, NULL);
    if (r != ERROR_SUCCESS) return r;
    r = RegSetValueExA(k, name, 0, REG_DWORD, (const BYTE *)&val, sizeof val);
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

/* HKCR\CLSID\{clsid}: an in-process server in this DLL */
static LONG RegisterInproc(REFCLSID c, const char *name, const char *path)
{
    char clsid[64], key[128];
    LONG r;
    ClsidString(clsid, c);
    wsprintfA(key, "CLSID\\%s", clsid);
    r = SetStr(HKEY_CLASSES_ROOT, key, NULL, name);
    if (r == ERROR_SUCCESS) {
        wsprintfA(key, "CLSID\\%s\\InprocServer32", clsid);
        r = SetStr(HKEY_CLASSES_ROOT, key, NULL, path);
    }
    if (r == ERROR_SUCCESS)
        r = SetStr(HKEY_CLASSES_ROOT, key, "ThreadingModel", "Both");
    return r;
}

static LONG RegisterToken(int n, const char *clsid, const char *uiclsid)
{
    char key[256], attr[256], ui[256], name[64];
    LONG r;
    VoiceKeyName(n, name, sizeof name);
    wsprintfA(key, "%s\\%s", kTokens, name);
    wsprintfA(attr, "%s\\Attributes", key);
    wsprintfA(ui, "%s\\UI\\EngineProperties", key);
    VoiceDisplayName(n, name, sizeof name);
    r = SetStr(HKEY_LOCAL_MACHINE, key, NULL, name);
    if (r == ERROR_SUCCESS) r = SetStr(HKEY_LOCAL_MACHINE, key, "409", name);
    if (r == ERROR_SUCCESS) r = SetStr(HKEY_LOCAL_MACHINE, key, "CLSID", clsid);
    if (r == ERROR_SUCCESS) r = SetDword(HKEY_LOCAL_MACHINE, key, "Personality", (DWORD)n);
    if (r == ERROR_SUCCESS) r = SetStr(HKEY_LOCAL_MACHINE, attr, "Name", name);
    if (r == ERROR_SUCCESS) r = SetStr(HKEY_LOCAL_MACHINE, attr, "Gender", g_voices[n].gender);
    if (r == ERROR_SUCCESS) r = SetStr(HKEY_LOCAL_MACHINE, attr, "Age", g_voices[n].age);
    if (r == ERROR_SUCCESS) r = SetStr(HKEY_LOCAL_MACHINE, attr, "Language", "409");
    if (r == ERROR_SUCCESS) r = SetStr(HKEY_LOCAL_MACHINE, attr, "Vendor", "SVTTS");
    /* the Speech control panel's "Settings..." button */
    if (r == ERROR_SUCCESS) r = SetStr(HKEY_LOCAL_MACHINE, ui, "CLSID", uiclsid);
    return r;
}

STDAPI DllRegisterServer(void)
{
    char clsid[64], uiclsid[64], path[MAX_PATH];
    LONG r;
    int i;
    ClsidString(clsid);
    ClsidString(uiclsid, CLSID_SVTTS5SettingsUI);
    if (!GetModuleFileNameA(g_hInst, path, sizeof path)) return E_FAIL;

    r = RegisterInproc(CLSID_SVTTS5Engine, "SVTTS SoftVoice SAPI 5 Engine", path);
    if (r == ERROR_SUCCESS)
        r = RegisterInproc(CLSID_SVTTS5SettingsUI, "SVTTS SoftVoice SAPI 5 Settings", path);
    for (i = 0; i < SV_NUM_VOICES && r == ERROR_SUCCESS; i++)
        r = RegisterToken(i, clsid, uiclsid);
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
    ClsidString(clsid, CLSID_SVTTS5SettingsUI);
    wsprintfA(key, "CLSID\\%s", clsid);
    DeleteTree(HKEY_CLASSES_ROOT, key);
    ClsidString(clsid);
    wsprintfA(key, "CLSID\\%s", clsid);
    DeleteTree(HKEY_CLASSES_ROOT, key);

    /* every voice token that uses this engine */
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, kTokens, 0, KEY_READ, &k) == ERROR_SUCCESS) {
        char names[64][256];
        int n = 0, i;
        DWORD idx;
        for (idx = 0; n < 64; idx++) {
            char name[256], val[64], sub[512];
            DWORD len = sizeof name, vlen = sizeof val, type;
            HKEY t;
            if (RegEnumKeyExA(k, idx, name, &len, NULL, NULL, NULL, NULL) != ERROR_SUCCESS) break;
            wsprintfA(sub, "%s\\%s", kTokens, name);
            if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, sub, 0, KEY_READ, &t) != ERROR_SUCCESS) continue;
            if (RegQueryValueExA(t, "CLSID", NULL, &type, (BYTE *)val, &vlen) == ERROR_SUCCESS &&
                type == REG_SZ && !lstrcmpiA(val, clsid))
                lstrcpyA(names[n++], sub);
            RegCloseKey(t);
        }
        RegCloseKey(k);
        for (i = 0; i < n; i++) DeleteTree(HKEY_LOCAL_MACHINE, names[i]);
    }
    return S_OK;
}

/* ---------------------------------------------------------------- */
/* class factory                                                     */

STDMETHODIMP CEngineFactory::QueryInterface(REFIID riid, LPVOID *ppv)
{
    if (!ppv) return E_POINTER;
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
    CEngine *e;
    HRESULT hr;
    if (!ppv) return E_POINTER;
    *ppv = NULL;
    if (outer) return CLASS_E_NOAGGREGATION;
    if (m_ui) {
        CSettingsUI *u = new CSettingsUI;
        if (!u) return E_OUTOFMEMORY;
        hr = u->QueryInterface(riid, ppv);
        u->Release();
        return hr;
    }
    e = new CEngine;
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
