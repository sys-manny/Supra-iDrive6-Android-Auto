// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright (c) 2026 nanaisu - NBT-AAD (https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)
// Host regression: a retry can already be queued while the accept thread
// is processing a join timeout. Exercise recovery synchronously on loopback.
#include "tcp_server.hpp"
#include <assert.h>
#include <arpa/inet.h>
#include <stdio.h>
#include <sys/socket.h>
#include <unistd.h>

namespace nbt {

struct TcpRecoveryTest {
    static void run() {
        TcpServer server;
        int fd = socket(AF_INET, SOCK_STREAM, 0);
        assert(fd >= 0);
        sockaddr_in addr = {};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        assert(bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0);
        socklen_t len = sizeof(addr);
        assert(getsockname(fd, reinterpret_cast<sockaddr*>(&addr), &len) == 0);
        server.port_ = ntohs(addr.sin_port);

        // No accept thread: a forced rebind closes our copy and leaves -1.
        // Keep fd open to model a second reference holding the address busy.
        const char* ip = "127.0.0.1";
        server.server_fd_ = dup(fd);
        assert(server.server_fd_ >= 0);
        server.requestRebind("not listening", ip);
        server.handleRebindRequest();
        assert(server.server_fd_ == -1);
        assert(listen(fd, 2) == 0);

        int client = socket(AF_INET, SOCK_STREAM, 0);
        assert(client >= 0);
        assert(connect(client, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0);
        server.server_fd_ = dup(fd);
        assert(server.server_fd_ >= 0);
        server.requestRebind("join timeout", ip);
        server.handleRebindRequest();
        assert(server.server_fd_ >= 0);
        int peer = accept(server.server_fd_, NULL, NULL);
        assert(peer >= 0);
        close(peer);
        close(client);

        server.requestRebind("address changed", "127.0.0.2");
        server.handleRebindRequest();
        assert(server.server_fd_ == -1);

        server.server_fd_ = dup(fd);
        assert(server.server_fd_ >= 0);
        server.port_ ^= 1;
        server.requestRebind("wrong port", ip);
        server.handleRebindRequest();
        assert(server.server_fd_ == -1);
        server.port_ = ntohs(addr.sin_port);

        server.server_fd_ = dup(fd);
        assert(server.server_fd_ >= 0);
        server.requestRebind("AP came back");
        server.requestRebind("join timeout", ip);
        server.handleRebindRequest();
        assert(server.server_fd_ == -1);

        server.server_fd_ = dup(fd);
        assert(server.server_fd_ >= 0);
        server.sel_errs_ = 1;
        server.requestRebind("socket error", ip);
        server.handleRebindRequest();
        assert(server.server_fd_ == -1);
        close(fd);
    }
};

} // namespace nbt

int main() {
    nbt::TcpRecoveryTest::run();
    printf("test_tcp_recovery OK\n");
    return 0;
}
