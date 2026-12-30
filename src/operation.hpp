#pragma once
#include "guard.hpp"
#include <cstdio>
#include <string_view>

namespace odg {
template<class Host>
int run(int argc, char **argv, Host &host)
{
    using namespace std::chrono_literals;
    if (argc != 2) return 64;
    const std::string_view mode(argv[1]);
    if (mode == "reopen") return host.reopen() ? 0 : 1;
    if (mode != "guard" && mode != "check" && mode != "wait") return 64;

    Guard guard(mode == "guard");
    bool notified = false;
    for (;;) {
        const Sample s = host.sample();
        if (mode == "check" && s.state != State::absent) {
            std::fputs("Close OBS before installation. Unable to confirm that OBS is closed.\n", stderr);
            return 1;
        }
        const auto step = guard.observe(s, Guard::Clock::now());
        if (step == Step::proceed) {
            std::puts(guard.wasRunning() ? "running" : "off");
            return 0;
        }
        if (step == Step::quit) {
            std::fputs("Requesting a normal OBS quit once. If cancelled, close OBS manually.\n", stderr);
            host.quit(s);
        } else if (!notified && s.state != State::absent) {
            std::fputs(mode == "wait" ? "Waiting for you to close OBS.\n" :
                       "Waiting for OBS outputs to stop or for OBS to close.\n", stderr);
            notified = true;
        }
        host.pause(s.state == State::absent || step == Step::quit ? 1s : 2s);
    }
}
} // namespace odg
