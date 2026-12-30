#pragma once
#include "status.hpp"
#include <QSocketNotifier>
#include <memory>

namespace odg {
class Responder {
    Socket socket;
    sockaddr_un addr{};
    std::unique_ptr<QSocketNotifier> notifier;
    bool bound = false;

public:
    explicit Responder(bool (*busy)())
    {
        if (socket.fd < 0 || !address(getpid(), addr)) return;
        // Only clean up an abandoned socket for this PID in our own private directory.
        struct stat st{};
        if (lstat(addr.sun_path, &st) == 0 && S_ISSOCK(st.st_mode) && st.st_uid == geteuid())
            unlink(addr.sun_path);
        if (bind(socket.fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr))) return;
        bound = true;
        if (listen(socket.fd, 4)) return;
        notifier = std::make_unique<QSocketNotifier>(socket.fd, QSocketNotifier::Read);
        QObject::connect(notifier.get(), &QSocketNotifier::activated, notifier.get(), [this, busy] {
            int client = accept(socket.fd, nullptr, nullptr);
            if (client < 0) return;
            const int one = 1;
            if (sameUser(client) && !setsockopt(client, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one))) {
                char byte = busy() ? 'B' : 'I';
                send(client, &byte, 1, MSG_DONTWAIT);
            }
            close(client);
        });
    }

    bool ready() const { return bool(notifier); }
    ~Responder() { if (bound) unlink(addr.sun_path); }
};
} // namespace odg
