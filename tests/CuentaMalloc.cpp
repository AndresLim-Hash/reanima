// Memory asked for with malloc, calloc and realloc, seen by the test that wants to know (EXP-19, 27-12-2026): the programs that count
// "no memory taken on the audio thread" replaced operator new only, and JUCE's own buffers (HeapBlock: AudioBuffer, Array, MidiBuffer)
// ask malloc. In those programs CMake renames the three words for all of their files, JUCE's too, to the functions below; the real
// ones are called from here. Windows only: elsewhere RealtimeSanitizer looks (.github/workflows/auditoria.yml).
#undef malloc
#undef calloc
#undef realloc
#include <cstdlib>

void memoryAsked (std::size_t bytes) noexcept;          // the program's own count

void* plainMalloc (std::size_t n) noexcept { return std::malloc (n); }       // not counted: for operator new, which counts by itself

extern "C"
{
void* __cdecl cuentaMalloc (std::size_t n) { memoryAsked (n); return std::malloc (n); }
void* __cdecl cuentaCalloc (std::size_t count, std::size_t n) { memoryAsked (count * n); return std::calloc (count, n); }
void* __cdecl cuentaRealloc (void* p, std::size_t n) { memoryAsked (n); return std::realloc (p, n); }
}
