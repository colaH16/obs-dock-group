#import <AppKit/AppKit.h>

#include "operation.hpp"
#include "status.hpp"

#include <sys/proc.h>
#include <sys/sysctl.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <thread>
#include <vector>

namespace {

NSString* const kBundleID = @"com.obsproject.obs-studio";
constexpr char kProcessName[] = "OBS";

struct Process {
    int pid;
    uint64_t start;
};

// Returns false unless the process table snapshot is trustworthy.
bool scanProcesses(std::vector<Process>& found) {
    found.clear();
    int mib[] = {CTL_KERN, KERN_PROC, KERN_PROC_UID, static_cast<int>(geteuid())};
    constexpr u_int mibCount = sizeof(mib) / sizeof(mib[0]);

    for (int attempt = 0; attempt < 5; ++attempt) {
        size_t bytes = 0;
        if (sysctl(mib, mibCount, nullptr, &bytes, nullptr, 0) != 0) return false;

        std::vector<kinfo_proc> table(bytes / sizeof(kinfo_proc) + 32);
        bytes = table.size() * sizeof(kinfo_proc);
        if (sysctl(mib, mibCount, table.data(), &bytes, nullptr, 0) != 0) {
            if (errno == ENOMEM || errno == EINTR) continue;
            return false;
        }
        if (bytes % sizeof(kinfo_proc) != 0) return false;
        table.resize(bytes / sizeof(kinfo_proc));

        bool sawSelf = false;
        const pid_t self = getpid();
        for (const kinfo_proc& entry : table) {
            const extern_proc& p = entry.kp_proc;
            if (p.p_pid == self) sawSelf = true;
            if (p.p_stat == SZOMB) continue;
            if (std::strncmp(p.p_comm, kProcessName, sizeof(p.p_comm)) != 0) continue;
            const timeval tv = p.p_starttime;
            found.push_back({p.p_pid, static_cast<uint64_t>(tv.tv_sec) * 1000000u +
                                          static_cast<uint64_t>(tv.tv_usec)});
        }
        return sawSelf;  // A snapshot missing this process is not definitive.
    }
    return false;
}

enum class Presence { none, single, ambiguous };

struct Observation {
    Presence presence = Presence::ambiguous;
    int pid = -1;
    uint64_t start = 0;
    NSRunningApplication* app = nil;

    bool matches(int otherPid, uint64_t otherStart) const {
        return presence == Presence::single && pid == otherPid && start == otherStart;
    }
};

Observation observe() {
    Observation result;
    std::vector<Process> processes;
    if (!scanProcesses(processes)) return result;

    NSRunningApplication* match = nil;
    size_t appCount = 0;
    for (NSRunningApplication* app in
         [NSRunningApplication runningApplicationsWithBundleIdentifier:kBundleID]) {
        if (app.terminated) continue;
        for (const auto &p : processes)
            if (app.processIdentifier == p.pid && p.pid > 0) result.pid = p.pid;
        match = app;
        ++appCount;
    }

    if (processes.empty() && appCount == 0) {
        result.presence = Presence::none;
        result.pid = 0;
        return result;
    }
    if (processes.size() != 1 || appCount != 1) return result;

    const Process process = processes.front();
    if (process.pid <= 0 || process.start == 0 ||
        match.processIdentifier != process.pid) {
        return result;
    }

    result.presence = Presence::single;
    result.pid = process.pid;
    result.start = process.start;
    result.app = match;
    return result;
}

class Host {
public:
    odg::Sample sample() {
        @autoreleasepool {
            const Observation entry = observe();
            if (entry.presence == Presence::none) return {odg::State::absent, 0, 0};
            if (entry.presence != Presence::single) return {odg::State::unknown, entry.pid, 0};

            odg::State state = odg::query(entry.pid);
            if (state == odg::State::idle) {
                if (!observe().matches(entry.pid, entry.start)) state = odg::State::unknown;
            } else if (state != odg::State::busy) {
                state = odg::State::unknown;  // A live process is never "absent".
            }
            return {state, entry.pid, entry.start};
        }
    }

    void quit(odg::Sample s) {
        @autoreleasepool {
            if (quitRequested_ || s.state != odg::State::idle || s.pid <= 0 || s.start == 0)
                return;
            const Observation now = observe();
            if (!now.matches(s.pid, s.start)) return;
            quitRequested_ = true;
            [now.app terminate];
        }
    }

    bool reopen() {
        @autoreleasepool {
            const Observation now = observe();
            if (now.presence == Presence::single) return true;
            if (now.presence != Presence::none || openAttempted_) return false;
            openAttempted_ = true;

            NSTask* task = [[NSTask alloc] init];
            task.executableURL = [NSURL fileURLWithPath:@"/usr/bin/open"];
            task.arguments = @[ @"-b", kBundleID ];
            task.standardInput = [NSFileHandle fileHandleWithNullDevice];
            task.standardOutput = [NSFileHandle fileHandleWithNullDevice];
            task.standardError = [NSFileHandle fileHandleWithNullDevice];

            NSError* error = nil;
            if (![task launchAndReturnError:&error]) return false;

            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
            while (task.running) {
                if (std::chrono::steady_clock::now() >= deadline) return false;
                pause(std::chrono::milliseconds(50));
            }
            return task.terminationReason == NSTaskTerminationReasonExit &&
                   task.terminationStatus == 0;
        }
    }

    void pause(std::chrono::milliseconds ms) {
        using Clock = std::chrono::steady_clock;
        using Seconds = std::chrono::duration<double>;
        const auto deadline = Clock::now() + std::max(ms, std::chrono::milliseconds::zero());

        for (;;) {
            @autoreleasepool {
                const double remaining =
                    std::max(0.0, Seconds(deadline - Clock::now()).count());
                const CFRunLoopRunResult result =
                    CFRunLoopRunInMode(kCFRunLoopDefaultMode, remaining, false);
                const auto now = Clock::now();
                if (now >= deadline) return;
                // With no sources the run loop returns at once; avoid spinning.
                if (result == kCFRunLoopRunFinished) {
                    std::this_thread::sleep_for(std::min<Clock::duration>(
                        deadline - now, std::chrono::milliseconds(10)));
                }
            }
        }
    }

private:
    bool quitRequested_ = false;
    bool openAttempted_ = false;
};

}  // namespace

int main(int argc, char** argv) {
    @autoreleasepool {
        Host host;
        return odg::run(argc, argv, host);
    }
}
