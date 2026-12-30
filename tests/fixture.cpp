// Separate test executable. No AppKit, production IPC, open or quit capability.
#include "operation.hpp"
#include <cstdlib>
#include <fstream>
#include <string>
#include <thread>

struct Fixture {
    std::string dir;
    void log(std::string event) {
        const auto t = odg::Guard::Clock::now().time_since_epoch();
        std::ofstream(dir + "/events", std::ios::app)
            << std::chrono::duration_cast<std::chrono::milliseconds>(t).count() << " " << event << "\n";
    }
    std::string state() {
        std::string value;
        std::ifstream(dir + "/state") >> value;
        if (value.empty()) std::exit(65);
        return value;
    }
    odg::Sample sample() {
        const auto s = state();
        log(s);
        using odg::State;
        if (s == "off") return {State::absent, 0, 0};
        if (s == "unknown") return {State::unknown, -1, 0};
        if (s == "stale" || s == "multiple") return {State::unknown, 1, 0};
        return {s == "idle" ? State::idle : State::busy, 1, 100};
    }
    void quit(odg::Sample) { log("quit"); }
    bool reopen() {
        if (state() != "off") { log("skip"); return true; }
        log("open");
        return !std::ifstream(dir + "/fail-open").good();
    }
    void pause(std::chrono::milliseconds ms) { std::this_thread::sleep_for(ms); }
};

int main(int argc, char **argv) {
    auto home = std::getenv("HOME");
    if (!home || !std::ifstream(std::string(home) + "/.odg-fixture").good()) return 64;
    Fixture host{home};
    if (argc == 2) host.log(argv[1]);
    if (host.state() == "invalid") return 0; // successful exit with missing response
    return odg::run(argc, argv, host);
}
