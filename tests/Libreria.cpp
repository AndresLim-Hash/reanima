// Libreria.cpp: does the published Reanima work with an older Visual C++ library than the one it was built with?
//   cargador <folder with msvcp140.dll and vcruntime140*.dll, or -> <Reanima.vst3 file>
// It loads those libraries first, as a host that brings its own does, then the plugin, and makes one. Built with /MT: it needs none of them
// itself, so only the plugin can fail because of them. Not a part of any target: cl /MT /EHsc Libreria.cpp
#include <windows.h>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <string>
struct Info { char cid[16]; int32_t cardinality; char category[32]; char name[64]; };
struct Factory
{
    virtual int32_t __stdcall query (const char*, void**) = 0; virtual uint32_t __stdcall addRef() = 0; virtual uint32_t __stdcall release() = 0;
    virtual int32_t __stdcall factoryInfo (void*) = 0; virtual int32_t __stdcall countClasses() = 0; virtual int32_t __stdcall classInfo (int32_t, Info*) = 0;
    virtual int32_t __stdcall createInstance (const char* cid, const char* iid, void** obj) = 0;
};
struct Object { virtual int32_t __stdcall query (const char*, void**) = 0; virtual uint32_t __stdcall addRef() = 0; virtual uint32_t __stdcall release() = 0; };
static LONG WINAPI died (EXCEPTION_POINTERS* e)
{
    char where[MAX_PATH] = "?"; HMODULE m = nullptr; GetModuleHandleExA (6, (LPCSTR) e->ExceptionRecord->ExceptionAddress, &m); if (m) GetModuleFileNameA (m, where, MAX_PATH);
    const char* s = strrchr (where, '\\'); std::printf ("SE CIERRA: %08lx en %s+%llx\n", e->ExceptionRecord->ExceptionCode, s ? s + 1 : where, (unsigned long long) ((char*) e->ExceptionRecord->ExceptionAddress - (char*) m)); std::fflush (stdout); TerminateProcess (GetCurrentProcess(), 99); return 0;
}
int main (int n, char** a)
{
    if (n < 3) return 2;
    SetUnhandledExceptionFilter (died); OleInitialize (nullptr);
    if (std::string (a[1]) != "-") for (const char* f : { "vcruntime140.dll", "vcruntime140_1.dll", "msvcp140.dll" }) if (LoadLibraryA ((std::string (a[1]) + "\\" + f).c_str()) == nullptr) std::printf ("no carga %s: %lu\n", f, GetLastError());
    const HMODULE h = LoadLibraryA (a[2]); if (h == nullptr) { std::printf ("EL PLUGIN NO CARGA: error %lu\n", GetLastError()); return 3; }
    char used[MAX_PATH] = "ninguna"; if (const HMODULE m = GetModuleHandleA ("msvcp140.dll")) GetModuleFileNameA (m, used, MAX_PATH); std::printf ("msvcp140 en uso: %s\n", used); std::fflush (stdout);
    if (auto init = (bool (*)()) GetProcAddress (h, "InitDll")) init();
    auto* f = ((Factory* (__stdcall*)()) GetProcAddress (h, "GetPluginFactory"))(); const unsigned char component[16] = { 0x31, 0xFF, 0x31, 0xE8, 0xD5, 0xF2, 0x01, 0x43, 0x92, 0x8E, 0xBB, 0xEE, 0x25, 0x69, 0x78, 0x02 };
    for (int i = 0; i < f->countClasses(); ++i)
    {
        Info c {}; f->classInfo (i, &c); if (strcmp (c.category, "Audio Module Class") != 0) continue;
        std::printf ("creando %s\n", c.name); std::fflush (stdout); Object* made = nullptr; const int r = f->createInstance (c.cid, (const char*) component, (void**) &made); std::printf ("creado: %s\n", r == 0 && made ? "si" : "NO");
        for (const DWORD t0 = GetTickCount(); GetTickCount() - t0 < 3000;) { MSG m; while (PeekMessageA (&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageA (&m); Sleep (5); }
        if (made) made->release(); std::printf ("quitado\n");
    }
    std::printf ("BIEN\n"); std::fflush (stdout); TerminateProcess (GetCurrentProcess(), 0);
}
