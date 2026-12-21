#pragma once

#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>
#include <array>
#include <atomic>
#include <map>
#include <memory>
#include <vector>

// The error log (11-12-2026): what goes wrong while Reanima is used, written to Reanima_Error_Log.txt so that it can be
// looked into afterwards, with what was going on just before.
//
//  - note(): something that happened (a roll of the dice, a preset, a load), kept in a ring of the last ones in memory.
//    Any thread, the audio one too: no lock, no allocation; only texts written in the code.
//  - Operation: what the message thread is doing now; one that lasts too long is an incident.
//  - incident(): something wrong. Not from the audio thread, which only raises the counters of its Telemetry.
//  - Monitor: one thread for all the instances of the process, at low priority. It watches that the message thread
//    answers, reads the counters, and is the only one that writes the file.
//
// A crash leaves nothing written by the process itself: while it runs it keeps a small file of its session, taken away
// when it ends well; one found with its process gone says that session ended badly, and what it had done last.
// Nothing of the user's goes in: no audio, no folders, no names of files.
namespace Diagnostics
{
void note (const char* what, int value = -1) noexcept;

enum class Severity { Info, Warning, Serious };     // Serious: the dot on "?" lights
void incident (const juce::String& code, const juce::String& module, const juce::String& what, Severity severity = Severity::Warning);

// The calling thread's CPU time in seconds (not the wall clock): what it worked, not what it waited. -1 if unknown.
double threadCpuSeconds() noexcept;

// What the message thread is doing (static texts only). On any other thread it does nothing.
class Operation
{
public:
    explicit Operation (const char* name) noexcept;
    ~Operation();
private:
    const char* name;
    double began = 0.0;
    bool counted = false;
    JUCE_DECLARE_NON_COPYABLE (Operation)
};

// One per instance: raised by the audio thread, read by the monitor.
struct Telemetry
{
    // 21-12-2026: a late block is Reanima's (lateBlocks: its own work took most of the time) or the system's
    // (waitedBlocks: the thread was kept waiting; its own work was short). Only the first is CPU_AUDIO.
    std::atomic<int> blocks { 0 }, lateBlocks { 0 }, waitedBlocks { 0 };   // since the monitor's last look
    std::atomic<float> worst { 0.0f };                   // the longest of Reanima's, as a share of the time it had (1: all of it)
    std::atomic<float> worstWaited { 0.0f };             // the longest kept waiting (wall clock)
    std::atomic<float> worstOwnWaited { 0.0f };          // and Reanima's own work in those
    std::atomic<int> badSamples { 0 };                   // blocks silenced for holding a value that is no number
    std::atomic<double> rate { 0.0 };
    std::atomic<int> blockSize { 0 };
    std::atomic<bool> offline { false };
    // cpuSeconds: the audio thread's own CPU time in the block (threadCpuSeconds() before and after); < 0 if unknown
    void blockDone (double seconds, double cpuSeconds, int samples, double sampleRate, bool isOffline) noexcept;

    void setState (const juce::String& s) { const juce::ScopedLock sl (lock); state = s; }
    juce::String getState() const { const juce::ScopedLock sl (lock); return state; }
private:
    juce::CriticalSection lock;
    juce::String state;         // the modules on, in words
};

class Monitor : private juce::Thread
{
public:
    Monitor();
    ~Monitor() override;
    void add (std::shared_ptr<Telemetry> t, const juce::String& format);
    void remove (const std::shared_ptr<Telemetry>& t);
    void beat() noexcept;               // the message thread is alive
    void flush();                       // tests: what is waiting, written now

private:
    void run() override;
    void look();
    void watchWindow (double now);
    void write (const juce::String& code, const juce::String& module, const juce::String& what, Severity severity);
    void keepSession (double now);
    void readOldSessions();
    juce::File sessionFile() const;

    juce::CriticalSection lock;
    std::vector<std::shared_ptr<Telemetry>> instances;
    juce::String formatName;
    std::atomic<double> lastBeat { 0.0 };
    double lastLook = 0.0, blockedSince = 0.0, lastSession = 0.0, lastAudioReport = 0.0;
    int lateSeen = 0;
    float worstSeen = 0.0f, worstWaitedSeen = 0.0f, worstOwnWaitedSeen = 0.0f;
    int waitedSeen = 0;
    unsigned sessionSeen = 0;
    struct Written { double when = 0.0; int more = 0; };
    std::map<juce::String, Written> written;
};

juce::File folder();
juce::File logFile();
void openLog();                         // opened with the system's editor (made, saying there is nothing yet, if there is none)
void openFolder();
bool unseen() noexcept;                 // something serious since the log was last opened (or Reanima)
void seen() noexcept;

void setFolderForTests (const juce::File& f);
bool enabledForTests() noexcept;
juce::String contextText();             // the last notes, newest last
} // namespace Diagnostics
