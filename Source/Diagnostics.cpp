#include "Diagnostics.h"
#include "Dice.h"
#include <juce_audio_processors/juce_audio_processors.h>

#if JUCE_WINDOWS
 #define WIN32_LEAN_AND_MEAN
 #define NOMINMAX
 #include <windows.h>
 #if defined (_M_X64) || defined (_M_IX86)
  #include <intrin.h>
 #endif
#else
 #include <time.h>
 #include <signal.h>
 #include <unistd.h>
 #include <errno.h>
#endif

#ifndef JucePlugin_VersionString
 #define JucePlugin_VersionString "pruebas"
#endif

namespace Diagnostics
{
namespace
{
constexpr double windowBlockedMs = 2000.0;      // the window without answering, to be told
constexpr double slowOperationMs = 700.0;
constexpr juce::int64 maxLogBytes = 1024 * 1024;
constexpr int keptLogs = 3;                     // old logs kept beside it
constexpr double repeatMs = 60000.0;            // the same incident again within this: counted, not written

juce::String u8 (const char* t) { return juce::String::fromUTF8 (t); }
double nowMs() noexcept { return juce::Time::getMillisecondCounterHiRes(); }

// Windows counts a thread's work in cycles of the time-stamp counter: its rate, measured once by the monitor.
std::atomic<double> cyclesPerSecond { 0.0 };
void measureCycles() noexcept
{
   #if JUCE_WINDOWS && (defined (_M_X64) || defined (_M_IX86))
    if (cyclesPerSecond.load() > 0.0)
        return;
    LARGE_INTEGER f, q0, q1;
    QueryPerformanceFrequency (&f);
    QueryPerformanceCounter (&q0);
    const auto c0 = __rdtsc();
    Sleep (60);
    QueryPerformanceCounter (&q1);
    const auto c1 = __rdtsc();
    const double s = (double) (q1.QuadPart - q0.QuadPart) / (double) f.QuadPart;
    if (s > 0.0 && c1 > c0)
        cyclesPerSecond.store ((double) (c1 - c0) / s);
   #endif
}

// The last things that happened. Each slot is taken by its number, so any thread may write without waiting.
struct Event { std::atomic<const char*> what { nullptr }; std::atomic<int> value { -1 }; std::atomic<double> when { 0.0 }; };
constexpr unsigned ringSize = 128;
std::array<Event, ringSize> ring;
std::atomic<unsigned> ringNext { 0 };

// What the message thread is doing now: the outermost first.
constexpr int maxDepth = 8;
std::array<std::atomic<const char*>, maxDepth> doing {};
std::atomic<int> depth { 0 };

struct Waiting { juce::String code, module, what; Severity severity; juce::Time when; };
juce::CriticalSection& waitingLock() { static juce::CriticalSection l; return l; }
std::vector<Waiting>& waiting() { static std::vector<Waiting> w; return w; }
std::atomic<int> monitors { 0 };
std::atomic<bool> dot { false };
std::atomic<bool> blockTold { false };          // the block under way was told by the monitor

juce::File& testFolder() { static juce::File f; return f; }
juce::InterProcessLock& fileLock() { static juce::InterProcessLock l ("ReanimaRegistro"); return l; }

int processId() noexcept
{
   #if JUCE_WINDOWS
    return (int) GetCurrentProcessId();
   #else
    return (int) getpid();
   #endif
}

bool processAlive (int id) noexcept
{
   #if JUCE_WINDOWS
    const auto h = OpenProcess (PROCESS_QUERY_LIMITED_INFORMATION, FALSE, (DWORD) id);
    if (h == nullptr)
        return GetLastError() == ERROR_ACCESS_DENIED;
    DWORD code = 0;
    const bool alive = GetExitCodeProcess (h, &code) && code == STILL_ACTIVE;
    CloseHandle (h);
    return alive;
   #else
    return kill ((pid_t) id, 0) == 0 || errno == EPERM;
   #endif
}

juce::String stamp (const juce::Time& t) { return t.formatted ("%d-%m-%Y %H:%M:%S"); }

juce::String doingText()
{
    juce::StringArray names;
    for (int i = 0; i < juce::jlimit (0, maxDepth, depth.load()); ++i)
        if (const auto* n = doing[(size_t) i].load())
            names.add (u8 (n));
    return names.joinIntoString (u8 (" → "));
}

void appendText (const juce::File& file, const juce::String& text)
{
    juce::FileOutputStream out (file);
    if (out.openedOk())
    {
        out.setPosition (out.getFile().getSize());
        if (out.getPosition() == 0)
            out.write ("\xef\xbb\xbf", 3);
        out << text.replace ("\r\n", "\n").replace ("\n", "\r\n");
        out.flush();
    }
}

void rotate (const juce::File& file)
{
    if (file.getSize() < maxLogBytes)
        return;
    const auto old = [&file] (int i) { return file.getSiblingFile (file.getFileNameWithoutExtension() + "_" + juce::String (i) + ".txt"); };
    old (keptLogs).deleteFile();
    for (int i = keptLogs - 1; i >= 1; --i)
        old (i).moveFileTo (old (i + 1));
    file.moveFileTo (old (1));
}

juce::String firstLines()
{
    return u8 ("REANIMA · Registro de errores\n"
               "Cada incidencia lleva su fecha, qué pasó y qué estaba haciendo Reanima justo antes. La más reciente, al final.\n"
               "Puedes borrar este archivo cuando quieras. No contiene audio ni nombres de tus archivos.\n\n");
}
}

juce::File folder()
{
    return testFolder() != juce::File() ? testFolder() : Dice::defaultStoreFolder().getChildFile ("Registro");
}
juce::File logFile() { return folder().getChildFile ("Reanima_Error_Log.txt"); }
void setFolderForTests (const juce::File& f) { testFolder() = f; }
bool enabledForTests() noexcept { return testFolder() != juce::File(); }

void note (const char* what, int value) noexcept
{
    auto& e = ring[ringNext.fetch_add (1, std::memory_order_relaxed) % ringSize];
    e.what.store (nullptr, std::memory_order_relaxed);
    e.value.store (value, std::memory_order_relaxed);
    e.when.store (nowMs(), std::memory_order_relaxed);
    e.what.store (what, std::memory_order_release);
}

juce::String contextText()
{
    juce::String text;
    const unsigned end = ringNext.load();
    const double now = nowMs();
    for (unsigned i = end - std::min (end, 25u); i != end; ++i)
    {
        const auto& e = ring[i % ringSize];
        const auto* what = e.what.load (std::memory_order_acquire);
        if (what == nullptr)
            continue;
        text << "    hace " << juce::String ((now - e.when.load()) / 1000.0, 1).paddedLeft (' ', 7) << " s   " << u8 (what);
        if (const int v = e.value.load(); v >= 0)
            text << " (" << v << ")";
        text << "\n";
    }
    return text;
}

void incident (const juce::String& code, const juce::String& module, const juce::String& what, Severity severity)
{
    if (monitors.load() == 0)
        return;
    const juce::ScopedLock sl (waitingLock());
    if (waiting().size() < 64)
        waiting().push_back ({ code, module, what, severity, juce::Time::getCurrentTime() });
}

Operation::Operation (const char* n) noexcept : name (n)
{
    if (monitors.load (std::memory_order_relaxed) == 0)
        return;
    const auto* mm = juce::MessageManager::getInstanceWithoutCreating();
    if (mm == nullptr || ! mm->isThisTheMessageThread())
        return;
    counted = true;
    began = nowMs();
    const int d = depth.fetch_add (1);
    if (d < maxDepth)
        doing[(size_t) d].store (name);
}

Operation::~Operation()
{
    if (! counted)
        return;
    const int d = depth.fetch_sub (1) - 1;
    if (d >= 0 && d < maxDepth)
        doing[(size_t) d].store (nullptr);
    const double ms = nowMs() - began;
    if (ms > slowOperationMs && d == 0 && ! blockTold.load())
        incident (u8 ("OPERACION_LENTA"), u8 (name), u8 ("Tardó ") + juce::String (ms / 1000.0, 2) + u8 (" s en el hilo de la ventana (lo normal son milésimas)."));
}

double threadCpuSeconds() noexcept
{
   #if JUCE_WINDOWS
    const double rate = cyclesPerSecond.load (std::memory_order_relaxed);
    ULONG64 cycles = 0;
    if (rate <= 0.0 || ! QueryThreadCycleTime (GetCurrentThread(), &cycles))
        return -1.0;
    return (double) cycles / rate;
   #elif defined (CLOCK_THREAD_CPUTIME_ID)
    timespec t {};
    if (clock_gettime (CLOCK_THREAD_CPUTIME_ID, &t) != 0)
        return -1.0;
    return (double) t.tv_sec + (double) t.tv_nsec * 1.0e-9;
   #else
    return -1.0;
   #endif
}

void Telemetry::blockDone (double seconds, double cpuSeconds, int samples, double sampleRate, bool isOffline) noexcept
{
    if (samples <= 0 || sampleRate <= 0.0)
        return;
    const float share = (float) (seconds * sampleRate / samples);
    blocks.fetch_add (1, std::memory_order_relaxed);
    if (isOffline || share <= 1.0f)
    {
        rate.store (sampleRate, std::memory_order_relaxed);
        blockSize.store (samples, std::memory_order_relaxed);
        offline.store (isOffline, std::memory_order_relaxed);
        return;
    }
    // late: Reanima's when its own work took most of the time (or it is unknown), the system's when it was kept waiting
    const float own = cpuSeconds >= 0.0 ? (float) (cpuSeconds * sampleRate / samples) : share;
    if (own > 0.8f)
    {
        lateBlocks.fetch_add (1, std::memory_order_relaxed);
        if (share > worst.load (std::memory_order_relaxed))
            worst.store (share, std::memory_order_relaxed);
    }
    else
    {
        waitedBlocks.fetch_add (1, std::memory_order_relaxed);
        if (share > worstWaited.load (std::memory_order_relaxed))
            worstWaited.store (share, std::memory_order_relaxed);
        if (own > worstOwnWaited.load (std::memory_order_relaxed))
            worstOwnWaited.store (own, std::memory_order_relaxed);
    }
    rate.store (sampleRate, std::memory_order_relaxed);
    blockSize.store (samples, std::memory_order_relaxed);
    offline.store (isOffline, std::memory_order_relaxed);
}

//==============================================================================
Monitor::Monitor() : juce::Thread ("Reanima registro")
{
    ++monitors;
    startThread (juce::Thread::Priority::low);
}

Monitor::~Monitor()
{
    signalThreadShouldExit();
    notify();
    stopThread();           // waited for, never killed (see JobPool.h)
    --monitors;
    try { sessionFile().deleteFile(); } catch (...) {}
}

void Monitor::add (std::shared_ptr<Telemetry> t, const juce::String& format)
{
    const juce::ScopedLock sl (lock);
    instances.push_back (std::move (t));
    formatName = format;
}

void Monitor::remove (const std::shared_ptr<Telemetry>& t)
{
    const juce::ScopedLock sl (lock);
    instances.erase (std::remove (instances.begin(), instances.end(), t), instances.end());
    if (instances.empty())
        lastBeat = 0.0;         // no window to watch
}

void Monitor::beat() noexcept { lastBeat.store (nowMs(), std::memory_order_relaxed); }

void Monitor::run()
{
    try { readOldSessions(); } catch (...) {}
    measureCycles();
    while (! threadShouldExit())
    {
        try { look(); } catch (...) {}
        wait (250);
    }
    try { flush(); } catch (...) {}
}

void Monitor::look()
{
    const double now = nowMs();
    // this thread itself did not run for a while: the computer slept, and nobody answered anybody
    const bool slept = lastLook > 0.0 && now - lastLook > 5000.0;
    lastLook = now;
    if (slept)
    {
        lastBeat = lastBeat.load() > 0.0 ? now : 0.0;
        blockedSince = 0.0;
    }
    watchWindow (now);

    std::vector<std::shared_ptr<Telemetry>> all;
    {
        const juce::ScopedLock sl (lock);
        all = instances;
    }
    int late = 0, waited = 0, bad = 0;
    float worst = 0.0f, worstW = 0.0f, worstOwnW = 0.0f;
    for (auto& t : all)
    {
        late += t->lateBlocks.exchange (0);
        waited += t->waitedBlocks.exchange (0);
        bad += t->badSamples.exchange (0);
        worst = std::max (worst, t->worst.exchange (0.0f));
        worstW = std::max (worstW, t->worstWaited.exchange (0.0f));
        worstOwnW = std::max (worstOwnW, t->worstOwnWaited.exchange (0.0f));
        t->blocks = 0;
    }
    // a block late now and then is the system's; several in a few seconds are heard as cuts
    lateSeen += late;
    waitedSeen += waited;
    worstSeen = std::max (worstSeen, worst);
    worstWaitedSeen = std::max (worstWaitedSeen, worstW);
    worstOwnWaitedSeen = std::max (worstOwnWaitedSeen, worstOwnW);
    if (now - lastAudioReport > 5000.0)
    {
        if (lateSeen >= 5)
            incident (u8 ("CPU_AUDIO"), "Audio", juce::String (lateSeen) + u8 (" bloques de audio no llegaron a tiempo en 5 s por el trabajo de Reanima (el peor tardó ")
                                                + juce::String (juce::roundToInt (worstSeen * 100.0f)) + u8 (" % de lo que tenía). Puede oírse como cortes. "
                                                "Baja Voces, quita efectos o sube el buffer del DAW."));
        // 21-12-2026: kept waiting by the system (another program, the DAW, a tiny buffer): told, but not as Reanima's fault
        if (waitedSeen >= 5)
            incident (u8 ("AUDIO_EN_ESPERA"), "Audio", juce::String (waitedSeen) + u8 (" bloques de audio llegaron tarde en 5 s porque el sistema tuvo esperando a Reanima "
                                                "(el peor tardó ") + juce::String (juce::roundToInt (worstWaitedSeen * 100.0f))
                                                + u8 (" % de su tiempo, y el trabajo de Reanima en ellos no pasó del ")
                                                + juce::String (juce::roundToInt (worstOwnWaitedSeen * 100.0f))
                                                + u8 (" %). Suele ser otro programa ocupando el ordenador o un buffer muy pequeño: si oyes cortes, sube el buffer del DAW."),
                      Severity::Info);
        lateSeen = 0;
        waitedSeen = 0;
        worstSeen = worstWaitedSeen = worstOwnWaitedSeen = 0.0f;
        lastAudioReport = now;
    }
    if (bad > 0)
        incident (u8 ("SENAL_INVALIDA"), "Audio", juce::String (bad) + u8 (" bloques de audio contenían valores no válidos y se silenciaron."), Severity::Serious);
    flush();
    keepSession (now);
}

// The message thread beats ten times a second while it is free. Without a beat for a while it is held by something.
void Monitor::watchWindow (double now)
{
    const double beatAt = lastBeat.load (std::memory_order_relaxed);
    if (beatAt <= 0.0)
        return;
    const double silent = now - beatAt;
    if (blockedSince <= 0.0)
    {
        if (silent < windowBlockedMs)
            return;
        blockedSince = beatAt;
        blockTold = true;
        const auto what = doingText();
        write (u8 ("VENTANA_BLOQUEADA"), what.isNotEmpty() ? what : u8 ("Desconocido"),
               u8 ("La ventana lleva ") + juce::String (silent / 1000.0, 1) + u8 (" s sin responder.\n")
                   + (what.isNotEmpty() ? u8 ("Reanima estaba haciendo: ") + what
                                        : u8 ("Reanima no tenía ninguna operación en marcha: puede estar ocupado Live (abrir un proyecto, exportar) u otro plugin.")),
               what.isNotEmpty() ? Severity::Serious : Severity::Info);
    }
    else if (silent < 1000.0)
    {
        write (u8 ("VENTANA_RECUPERADA"), {}, u8 ("La ventana vuelve a responder. Estuvo parada ") + juce::String ((beatAt - blockedSince) / 1000.0, 1) + " s.", Severity::Info);
        blockedSince = 0.0;
        blockTold = false;
    }
}

void Monitor::flush()
{
    std::vector<Waiting> list;
    {
        const juce::ScopedLock sl (waitingLock());
        list.swap (waiting());
    }
    for (const auto& w : list)
        write (w.code, w.module, w.what, w.severity);
}

void Monitor::write (const juce::String& code, const juce::String& module, const juce::String& what, Severity severity)
{
    if (severity == Severity::Serious)
        dot = true;
    const double now = nowMs();
    auto& before = written[code + "|" + module];
    if (before.when > 0.0 && now - before.when < repeatMs && code != "VENTANA_RECUPERADA" && code != "VENTANA_BLOQUEADA")
    {
        ++before.more;
        return;
    }
    juce::String rate, states;
    {
        const juce::ScopedLock sl (lock);
        int k = 0;
        for (const auto& t : instances)
        {
            if (t->rate.load() > 0.0)
                rate = juce::String (juce::roundToInt (t->rate.load())) + " Hz, bloques de " + juce::String (t->blockSize.load()) + (t->offline.load() ? " (exportando)" : "");
            if (++k <= 8)
                states << "    " << k << ": " << t->getState() << "\n";
        }
    }
    juce::PluginHostType host;
    juce::String t;
    t << "==============================================================================\n"
      << stamp (juce::Time::getCurrentTime()) << "   " << code << (severity == Severity::Serious ? "   [GRAVE]" : severity == Severity::Info ? "   [informativo]" : "") << "\n"
      << "Reanima " << JucePlugin_VersionString << " (" << formatName << ")  |  " << host.getHostDescription() << "  |  " << juce::SystemStats::getOperatingSystemName()
      << (rate.isNotEmpty() ? "  |  " + rate : juce::String()) << "\n";
    if (module.isNotEmpty())
        t << u8 ("Sección: ") << module << "\n";
    t << what << "\n";
    if (before.more > 0)
        t << u8 ("(Desde la última vez que se anotó, se repitió ") << before.more << " veces.)\n";
    if (states.isNotEmpty())
        t << "Reanimas abiertos:\n" << states;
    if (const auto context = contextText(); context.isNotEmpty() && code != "VENTANA_RECUPERADA")
        t << u8 ("Lo último que se hizo:\n") << context;
    t << "\n";
    before = { now, 0 };

    const auto file = logFile();
    if (! file.getParentDirectory().createDirectory())
        return;
    if (! fileLock().enter (1000))
        return;
    rotate (file);
    if (! file.existsAsFile())
        appendText (file, firstLines());
    appendText (file, t);
    fileLock().exit();
}

//==============================================================================
juce::File Monitor::sessionFile() const { return folder().getChildFile ("sesion_" + juce::String (processId()) + ".txt"); }

void Monitor::keepSession (double now)
{
    const unsigned seenNow = ringNext.load();
    if (now - lastSession < 2000.0 || (seenNow == sessionSeen && lastSession > 0.0))
        return;
    lastSession = now;
    sessionSeen = seenNow;
    if (folder().createDirectory())
        sessionFile().replaceWithText (u8 ("Reanima ") + JucePlugin_VersionString + " en " + juce::PluginHostType().getHostDescription() + "\n"
                                       + u8 ("Última anotación: ") + stamp (juce::Time::getCurrentTime()) + "\n"
                                       + u8 ("Lo último que se hizo entonces:\n") + contextText());
}

// Sessions whose process is gone without having taken its file away.
void Monitor::readOldSessions()
{
    for (const auto& f : folder().findChildFiles (juce::File::findFiles, false, "sesion_*.txt"))
    {
        const int id = f.getFileNameWithoutExtension().fromFirstOccurrenceOf ("_", false, false).getIntValue();
        if (id == processId() ? f.getLastModificationTime() > juce::Time::getCurrentTime() - juce::RelativeTime::seconds (5) : processAlive (id))
            continue;
        const auto text = f.loadFileAsString();
        // of two Reanimas starting at once, the one that takes the file away tells it
        if (f.deleteFile())
            write ("CIERRE_INESPERADO", {}, u8 ("Una sesión anterior se cerró de golpe, sin cerrar Reanima (un fallo de Live, de Reanima o de otro plugin, "
                                                "o el programa cerrado a la fuerza).\n") + text.trimEnd()
                                            + u8 ("\nSi fue Live, su propio informe está en Ableton > Live Reports."), Severity::Serious);
    }
}

//==============================================================================
void openLog()
{
    seen();
    const auto file = logFile();
    if (! file.existsAsFile() && file.getParentDirectory().createDirectory())
        appendText (file, firstLines() + u8 ("Todavía no hay ninguna incidencia.\n\n"));
    if (! file.startAsProcess())
        openFolder();
}

void openFolder()
{
    seen();
    folder().createDirectory();
    if (logFile().existsAsFile())
        logFile().revealToUser();
    else
        folder().revealToUser();
}

bool unseen() noexcept { return dot.load(); }
void seen() noexcept { dot = false; }
} // namespace Diagnostics
