// test_guard.cpp - deterministic tests; no sleeping and no assert().
// Build: c++ -std=c++20 -Wall -Wextra -Wpedantic test_guard.cpp -o test_guard
#include "guard.hpp"

#include <chrono>
#include <cstdint>
#include <iostream>

namespace {

using namespace std::chrono_literals;
using odg::Guard;
using odg::Sample;
using odg::State;
using odg::Step;
using Clock = std::chrono::steady_clock;

int checks = 0;
int failures = 0;

void check(bool ok, const char* expression, int line) {
    ++checks;
    if (!ok) {
        ++failures;
        std::cerr << "test_guard.cpp:" << line << ": FAILED: " << expression << '\n';
    }
}

#define CHECK(...) check(static_cast<bool>(__VA_ARGS__), #__VA_ARGS__, __LINE__)

constexpr Clock::time_point at(std::chrono::milliseconds offset) {
    return Clock::time_point{} + 1000h + offset;
}

constexpr Sample absent() { return {State::absent, 0, 0}; }
constexpr Sample ambiguous() { return {State::unknown, -1, 0}; }
constexpr Sample idle(int pid = 42, std::uint64_t start = 100) {
    return {State::idle, pid, start};
}
constexpr Sample busy(int pid = 42, std::uint64_t start = 100) {
    return {State::busy, pid, start};
}
constexpr Sample unknownOutput(int pid = 42, std::uint64_t start = 100) {
    return {State::unknown, pid, start};
}

void testUnusedGuard() {
    Guard g(true);
    CHECK(!g.wasRunning());
    CHECK(!g.shouldReopen(true, true));
}

void testInitialAbsence() {
    Guard g(true);
    CHECK(g.observe(absent(), at(0ms)) == Step::wait);
    CHECK(g.observe(absent(), at(999ms)) == Step::wait);
    CHECK(g.observe(absent(), at(1000ms)) == Step::proceed);
    CHECK(g.observe(absent(), at(1100ms)) == Step::proceed);
    CHECK(!g.wasRunning());
    CHECK(!g.shouldReopen(true, true));
}

void testIdleQuitAndReopen() {
    Guard g(true);
    CHECK(g.observe(idle(), at(0ms)) == Step::wait);
    CHECK(g.wasRunning());
    CHECK(g.observe(idle(), at(1000ms)) == Step::wait);
    CHECK(g.observe(idle(), at(1999ms)) == Step::wait);
    CHECK(g.observe(idle(), at(2000ms)) == Step::quit);
    CHECK(g.observe(idle(), at(3000ms)) == Step::wait);
    CHECK(!g.shouldReopen(true, true)); // Closure is not confirmed yet.
    CHECK(g.observe(absent(), at(4000ms)) == Step::wait);
    CHECK(g.observe(absent(), at(5000ms)) == Step::proceed);
    CHECK(g.shouldReopen(true, true));
    CHECK(!g.shouldReopen(false, true)); // Failure or non-upgrade operation.
    CHECK(!g.shouldReopen(true, false)); // Already open again.
    CHECK(!g.shouldReopen(false, false));
}

void testInitialPresence() {
    {
        Guard g(true);
        g.observe(busy(), at(0ms));
        CHECK(g.wasRunning());
    }
    {
        Guard g(true);
        g.observe(unknownOutput(), at(0ms));
        CHECK(g.wasRunning());
    }
    {
        Guard g(true);
        g.observe(ambiguous(), at(0ms));
        CHECK(!g.wasRunning());
        g.observe(busy(), at(1000ms)); // No proof at entry.
        CHECK(!g.wasRunning());
    }
    {
        Guard g(true);
        g.observe(ambiguous(), at(0ms));
        g.observe(absent(), at(1000ms));
        g.observe(busy(), at(1500ms));
        CHECK(!g.wasRunning());
    }
}

void testInterruptionsResetIdle() {
    const Sample interruptions[] = {
        busy(), // Also represents a paused recording.
        unknownOutput(),
        ambiguous(),
        idle(42, 0),
    };
    for (const Sample& interruption : interruptions) {
        Guard g(true);
        CHECK(g.observe(idle(), at(0ms)) == Step::wait);
        CHECK(g.observe(interruption, at(1000ms)) == Step::wait);
        CHECK(g.observe(idle(), at(2000ms)) == Step::wait);
        CHECK(g.observe(idle(), at(3999ms)) == Step::wait);
        CHECK(g.observe(idle(), at(4000ms)) == Step::quit);
    }
}

void testPausedRecordingNeverQuits() {
    Guard g(true);
    for (int second = 0; second < 600; ++second) {
        CHECK(g.observe(busy(), at(std::chrono::seconds(second))) == Step::wait);
    }
    CHECK(g.observe(idle(), at(600s)) == Step::wait);
    CHECK(g.observe(idle(), at(602s)) == Step::quit);
}

void testProcessChangeAndPidReuse() {
    const Sample replacements[] = {
        idle(43, 100), // Different PID.
        idle(42, 200), // Same PID, different process.
    };
    for (const Sample& replacement : replacements) {
        Guard g(true);
        CHECK(g.observe(idle(42, 100), at(0ms)) == Step::wait);
        CHECK(g.observe(replacement, at(2000ms)) == Step::wait);
        CHECK(g.observe(replacement, at(3999ms)) == Step::wait);
        CHECK(g.observe(replacement, at(4000ms)) == Step::quit);
    }
}

void testQuitOnlyOnceAcrossProcesses() {
    Guard g(true);
    g.observe(idle(), at(0ms));
    CHECK(g.observe(idle(), at(2s)) == Step::quit);
    CHECK(g.observe(idle(77, 500), at(3s)) == Step::wait);
    CHECK(g.observe(idle(77, 500), at(10s)) == Step::wait);
    CHECK(g.observe(busy(77, 500), at(11s)) == Step::wait);
    CHECK(g.observe(idle(42, 900), at(12s)) == Step::wait);
    CHECK(g.observe(idle(42, 900), at(20s)) == Step::wait);
    CHECK(g.observe(absent(), at(21s)) == Step::wait);
    CHECK(g.observe(absent(), at(22s)) == Step::proceed);
}

void testQuitProhibited() {
    Guard g(false);
    for (int second = 0; second < 100; ++second) {
        CHECK(g.observe(idle(), at(std::chrono::seconds(second))) == Step::wait);
    }
    CHECK(g.observe(absent(), at(100s)) == Step::wait);
    CHECK(g.observe(absent(), at(101s)) == Step::proceed);
    CHECK(g.shouldReopen(true, true));
}

void testManualCloseWhileWaiting() {
    Guard g(true);
    CHECK(g.observe(busy(), at(0ms)) == Step::wait);
    CHECK(g.observe(absent(), at(1000ms)) == Step::wait);
    CHECK(g.observe(absent(), at(2000ms)) == Step::proceed);
    CHECK(g.wasRunning());
    CHECK(g.shouldReopen(true, true));
}

void testAbsenceInterrupted() {
    const Sample interruptions[] = {
        ambiguous(), unknownOutput(), busy(), idle(), {State::absent, -1, 0},
    };
    for (const Sample& interruption : interruptions) {
        Guard g(true);
        g.observe(busy(), at(0ms));
        CHECK(g.observe(absent(), at(1000ms)) == Step::wait);
        CHECK(g.observe(interruption, at(1500ms)) == Step::wait);
        CHECK(g.observe(absent(), at(2000ms)) == Step::wait);
        CHECK(g.observe(absent(), at(2999ms)) == Step::wait);
        CHECK(g.observe(absent(), at(3000ms)) == Step::proceed);
    }
}

void testNoQuitAfterAbsence() {
    {
        Guard g(true);
        g.observe(busy(), at(0s));
        g.observe(absent(), at(1s));
        CHECK(g.observe(idle(50, 300), at(2s)) == Step::wait);
        CHECK(g.observe(idle(50, 300), at(4s)) == Step::wait);
        CHECK(g.observe(idle(50, 300), at(400s)) == Step::wait);
        CHECK(g.observe(absent(), at(401s)) == Step::wait);
        CHECK(g.observe(absent(), at(402s)) == Step::proceed);
    }
    {
        Guard g(true); // Opened after an initially absent sample.
        g.observe(absent(), at(0s));
        CHECK(g.observe(idle(), at(1s)) == Step::wait);
        CHECK(g.observe(idle(), at(10s)) == Step::wait);
        CHECK(g.observe(absent(), at(11s)) == Step::wait);
        CHECK(g.observe(absent(), at(12s)) == Step::proceed);
        CHECK(!g.shouldReopen(true, true));
    }
}

void testReappearanceAfterProceed() {
    Guard g(true);
    g.observe(absent(), at(0s));
    CHECK(g.observe(absent(), at(1s)) == Step::proceed);
    CHECK(g.observe(idle(), at(2s)) == Step::wait);
    CHECK(g.observe(idle(), at(5s)) == Step::wait);
    CHECK(g.observe(absent(), at(6s)) == Step::wait);
    CHECK(g.observe(absent(), at(7s)) == Step::proceed);
}

void testBadSamples() {
    const Sample badSamples[] = {
        {State::idle, 42, 0},
        {State::idle, 0, 100},
        {State::idle, -1, 100},
        {State::absent, 42, 100},
        {State::absent, -1, 0},
        {State::unknown, 0, 0},
        {State::busy, 0, 0},
        {static_cast<State>(99), 42, 100},
    };
    for (const Sample& bad : badSamples) {
        Guard g(true);
        CHECK(g.observe(bad, at(0s)) == Step::wait);
        CHECK(g.observe(bad, at(5s)) == Step::wait);
        CHECK(g.observe(bad, at(500s)) == Step::wait);
        CHECK(g.wasRunning() == (bad.pid > 0));
        CHECK(!g.shouldReopen(true, true));
    }
}

void testLongWaits() {
    {
        Guard g(true);
        g.observe(busy(), at(0h));
        for (int hour = 1; hour <= 10000; ++hour) {
            CHECK(g.observe(busy(), at(std::chrono::hours(hour))) == Step::wait);
        }
        CHECK(g.observe(idle(), at(10001h)) == Step::wait);
        CHECK(g.observe(idle(), at(10001h + 2s)) == Step::quit);
    }
    {
        Guard g(true); // OBS ignores the quit request for a long time.
        g.observe(idle(), at(0s));
        CHECK(g.observe(idle(), at(2s)) == Step::quit);
        for (int hour = 1; hour <= 10000; ++hour) {
            CHECK(g.observe(idle(), at(std::chrono::hours(hour))) == Step::wait);
        }
        CHECK(g.observe(absent(), at(10001h)) == Step::wait);
        CHECK(g.observe(absent(), at(10001h + 1s)) == Step::proceed);
        CHECK(g.shouldReopen(true, true));
    }
}

void testRepeatedTimestamp() {
    Guard g(true);
    CHECK(g.observe(idle(), at(0s)) == Step::wait);
    CHECK(g.observe(idle(), at(0s)) == Step::wait);
    CHECK(g.observe(idle(), at(2s)) == Step::quit);
    CHECK(g.observe(absent(), at(3s)) == Step::wait);
    CHECK(g.observe(absent(), at(3s)) == Step::wait);
    CHECK(g.observe(absent(), at(4s)) == Step::proceed);
}

void testBackwardsClock() {
    {
        Guard g(true);
        g.observe(idle(), at(10s));
        CHECK(g.observe(idle(), at(5s)) == Step::wait);
        CHECK(g.observe(idle(), at(6999ms)) == Step::wait);
        CHECK(g.observe(idle(), at(7s)) == Step::quit);
    }
    {
        Guard g(true);
        g.observe(absent(), at(10s));
        CHECK(g.observe(absent(), at(5s)) == Step::wait);
        CHECK(g.observe(absent(), at(5999ms)) == Step::wait);
        CHECK(g.observe(absent(), at(6s)) == Step::proceed);
    }
    {
        // A step back that stays after the anchor still discards the evidence.
        Guard g(true);
        g.observe(idle(), at(0s));
        g.observe(idle(), at(1900ms));
        CHECK(g.observe(idle(), at(1000ms)) == Step::wait);
        CHECK(g.observe(idle(), at(2999ms)) == Step::wait);
        CHECK(g.observe(idle(), at(3000ms)) == Step::quit);
    }
}

void testClockExtremes() {
    {
        Guard g(true);
        CHECK(g.observe(idle(), Clock::time_point::min()) == Step::wait);
        CHECK(g.observe(idle(), Clock::time_point::max()) == Step::quit);
        CHECK(g.observe(absent(), Clock::time_point::max()) == Step::wait);
        CHECK(g.observe(absent(), Clock::time_point::max()) == Step::wait);
    }
    {
        Guard g(true);
        CHECK(g.observe(absent(), Clock::time_point::min()) == Step::wait);
        CHECK(g.observe(absent(), Clock::time_point::max()) == Step::proceed);
    }
}

} // namespace

int main() {
    testUnusedGuard();
    testInitialAbsence();
    testIdleQuitAndReopen();
    testInitialPresence();
    testInterruptionsResetIdle();
    testPausedRecordingNeverQuits();
    testProcessChangeAndPidReuse();
    testQuitOnlyOnceAcrossProcesses();
    testQuitProhibited();
    testManualCloseWhileWaiting();
    testAbsenceInterrupted();
    testNoQuitAfterAbsence();
    testReappearanceAfterProceed();
    testBadSamples();
    testLongWaits();
    testRepeatedTimestamp();
    testBackwardsClock();
    testClockExtremes();

    if (failures != 0) {
        std::cerr << failures << " of " << checks << " checks failed\n";
        return 1;
    }
    std::cout << "All " << checks << " checks passed\n";
    return 0;
}
