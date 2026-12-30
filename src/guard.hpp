// guard.hpp - portable OBS upgrade guard state machine (C++20, no OS calls).
//
// Use one Guard per protected operation. The caller samples OBS, passes each
// sample to observe(), and acts on the returned Step:
//   wait    - keep sampling; the guard never times out or fails
//   quit    - request a graceful quit (returned at most once per Guard)
//   proceed - absence is confirmed; the operation may run
#pragma once

#include <chrono>
#include <cstdint>
#include <optional>

namespace odg {

using std::uint64_t;

enum class State { absent, unknown, busy, idle };

struct Sample {
    State state;    // Paused outputs must be reported as busy.
    int pid;        // >0: confirmed running, 0: absent, -1: ambiguous
    uint64_t start; // Process start timestamp; 0 is invalid.
};

enum class Step { wait, quit, proceed };

class Guard {
public:
    using Clock = std::chrono::steady_clock;

    static constexpr std::chrono::seconds idleConfirmation{2};
    static constexpr std::chrono::seconds absenceConfirmation{1};

    explicit Guard(bool allowQuit) : allowQuit_(allowQuit) {}

    Guard(const Guard&) = delete;
    Guard& operator=(const Guard&) = delete;

    Step observe(Sample sample, Clock::time_point now) {
        // Evidence gathered before a backwards clock step cannot be timed.
        if (lastTime_ && now < *lastTime_) {
            resetIdle();
            resetAbsence();
        }
        lastTime_ = now;
        proceeded_ = false;

        const bool running = sample.pid > 0;
        const bool absent = sample.state == State::absent && sample.pid == 0;

        // Only a confirmed process at entry can authorize reopening.
        if (!initialPresence_) {
            initialPresence_ = running;
        }

        if (absent) {
            return observeAbsent(now);
        }
        resetAbsence();

        if (sample.state == State::idle && running && sample.start != 0) {
            return observeIdle(sample, now);
        }

        // Busy, unknown, or contradictory sample.
        resetIdle();
        return Step::wait;
    }

    bool wasRunning() const { return initialPresence_.value_or(false); }

    // Pass upgradeSucceeded = true only for a successful upgrade, never for an
    // install, uninstall, or reinstall.
    bool shouldReopen(bool upgradeSucceeded, bool currentlyAbsent) const {
        return upgradeSucceeded && currentlyAbsent && proceeded_ && wasRunning();
    }

private:
    struct IdleEvidence {
        int pid;
        uint64_t start;
        Clock::time_point since;
    };

    // Overflow-safe form of (now - since >= required).
    static bool elapsed(Clock::time_point since, Clock::time_point now,
                        Clock::duration required) {
        if (since > Clock::time_point::max() - required) {
            return false;
        }
        return now >= since + required;
    }

    Step observeAbsent(Clock::time_point now) {
        resetIdle();
        absenceSeen_ = true; // Permanently disables quit requests.
        if (!absentSince_) {
            absentSince_ = now;
            return Step::wait;
        }
        if (!elapsed(*absentSince_, now, absenceConfirmation)) {
            return Step::wait;
        }
        proceeded_ = true;
        return Step::proceed;
    }

    Step observeIdle(const Sample& sample, Clock::time_point now) {
        // PID and start time together identify a process, so PID reuse is seen
        // as a new process.
        if (!idle_ || idle_->pid != sample.pid || idle_->start != sample.start) {
            idle_ = IdleEvidence{sample.pid, sample.start, now};
            return Step::wait;
        }
        if (!allowQuit_ || quitSent_ || absenceSeen_ ||
            !elapsed(idle_->since, now, idleConfirmation)) {
            return Step::wait;
        }
        quitSent_ = true;
        return Step::quit;
    }

    void resetIdle() { idle_.reset(); }
    void resetAbsence() { absentSince_.reset(); }

    const bool allowQuit_;
    bool quitSent_ = false;
    bool absenceSeen_ = false;
    bool proceeded_ = false;
    std::optional<bool> initialPresence_;
    std::optional<IdleEvidence> idle_;
    std::optional<Clock::time_point> absentSince_;
    std::optional<Clock::time_point> lastTime_;
};

} // namespace odg
