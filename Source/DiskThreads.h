#pragma once

#include "JobPool.h"
#include <map>
#include <memory>

// Questions for a disk (is this folder there, what is in it) off the thread of the windows, each disk on a thread of its own: a
// network drive that is switched off takes tens of seconds to answer, and it must hold neither the host's windows nor the questions
// for the other disks (EXP-06, 27-12-2026). Shared by every Reanima in the program, and kept by each one that has opened the
// browser: closing the window does not wait for a drive that does not answer.
class DiskThreads
{
public:
    void ask (const juce::File& where, std::function<void()> question)
    {
        const auto path = where.getFullPathName();
        const bool network = path.startsWith ("\\\\") || path.startsWith ("//");
        const auto disk = (network ? path.substring (2).upToFirstOccurrenceOf (juce::File::getSeparatorString(), false, false)
                                   : path.upToFirstOccurrenceOf (juce::File::getSeparatorString(), false, false)).toLowerCase();
        std::unique_ptr<JobPool>* pool = nullptr;
        {
            const juce::ScopedLock lock (guard);
            pool = &pools[disk];
            if (*pool == nullptr)
                *pool = std::make_unique<JobPool> ("Reanima disco");
        }
        (*pool)->addJob (std::move (question));
    }

private:
    juce::CriticalSection guard;
    std::map<juce::String, std::unique_ptr<JobPool>> pools;
};
