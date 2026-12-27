#pragma once

#include <juce_core/juce_core.h>
#include <deque>
#include <functional>

// One thread that does jobs in the order they come (23-12-2026, in place of juce::ThreadPool). A juce::ThreadPool gives its
// threads half a second to end when it is destroyed, and then kills them. Ours run at low priority: on a busy computer
// that can take longer, and a thread killed while Windows was ending it leaves the lock every new thread needs taken for
// good (the audit hung there, and a host closing a project would). This one is always waited for.
class JobPool final : private juce::Thread
{
public:
    explicit JobPool (const juce::String& name, Priority priority = Priority::normal) : juce::Thread (name), wanted (priority) {}

    ~JobPool() override
    {
        clear();
        stopThread();           // (without a time: it waits)
    }

    void addJob (std::function<void()> job)
    {
        {
            const juce::ScopedLock lock (guard);
            jobs.push_back (std::move (job));
        }
        if (! isThreadRunning())
            startThread (wanted);
        notify();
    }

    // The jobs not started are dropped.
    void clear()
    {
        std::deque<std::function<void()>> dropped;
        const juce::ScopedLock lock (guard);
        dropped.swap (jobs);
    }

    // The jobs not started are dropped, and the one running is waited for (whoever asks has told it to give up).
    void finish()
    {
        clear();
        while (busy())
            juce::Thread::sleep (1);
    }

private:
    bool busy()
    {
        const juce::ScopedLock lock (guard);
        return running;
    }

    void run() override
    {
        while (! threadShouldExit())
        {
            std::function<void()> job;
            {
                const juce::ScopedLock lock (guard);
                if (! jobs.empty())
                {
                    job = std::move (jobs.front());
                    jobs.pop_front();
                    running = true;
                }
            }
            if (job == nullptr)
            {
                wait (-1);
                continue;
            }
            // 27-12-2026: a job that fails (no memory left, a damaged file) is over like any other. Nothing caught it: the thread
            // was gone with `running` still set, finish() waited for ever, and so did the host taking the plugin out. What a job
            // has to put back when it fails it puts back itself (juce::ScopeGuard); a load says so (runLoad).
            try { job(); }
            catch (...) {}
            job = nullptr;      // (what it holds goes before it counts as done)
            const juce::ScopedLock lock (guard);
            running = false;
        }
    }

    juce::CriticalSection guard;
    std::deque<std::function<void()>> jobs;
    bool running = false;
    const Priority wanted;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (JobPool)
};
