#pragma once
#include "guard.hpp"
#include <cstdio>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

namespace odg {
struct Socket {
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    Socket() {
        if (fd >= 0 && (fcntl(fd, F_SETFD, FD_CLOEXEC) || fcntl(fd, F_SETFL, O_NONBLOCK))) {
            close(fd);
            fd = -1;
        }
    }
    ~Socket() { if (fd >= 0) close(fd); }
    Socket(const Socket &) = delete;
    Socket &operator=(const Socket &) = delete;
};

inline bool address(int pid, sockaddr_un &addr)
{
    char dir[sizeof(addr.sun_path)];
    const auto n = confstr(_CS_DARWIN_USER_TEMP_DIR, dir, sizeof(dir));
    struct stat st{};
    if (!n || n > sizeof(dir) || lstat(dir, &st) || !S_ISDIR(st.st_mode) ||
        st.st_uid != geteuid() || (st.st_mode & 0022))
        return false;
    addr.sun_family = AF_UNIX;
    addr.sun_len = sizeof(addr);
    const int size = snprintf(addr.sun_path, sizeof(addr.sun_path), "%sodg-%d.sock", dir, pid);
    return size > 0 && size < int(sizeof(addr.sun_path));
}

inline bool sameUser(int fd)
{
    uid_t user;
    gid_t group;
    return getpeereid(fd, &user, &group) == 0 && user == geteuid();
}

// A new connection for each sample. No cached response or shared state file.
inline State query(int pid)
{
    Socket sock;
    sockaddr_un addr{};
    if (sock.fd < 0 || !address(pid, addr) ||
        connect(sock.fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)))
        return State::unknown;
    const auto start = Guard::Clock::now();
    pollfd p{sock.fd, POLLIN, 0};
    pid_t peer = 0;
    socklen_t len = sizeof(peer);
    char response;
    if (!sameUser(sock.fd) || getsockopt(sock.fd, SOL_LOCAL, LOCAL_PEERPID, &peer, &len) ||
        peer != pid || poll(&p, 1, 600) != 1 || read(sock.fd, &response, 1) != 1 ||
        Guard::Clock::now() - start > std::chrono::milliseconds(600))
        return State::unknown;
    return response == 'I' ? State::idle : response == 'B' ? State::busy : State::unknown;
}
} // namespace odg
