// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright (c) 2026 nanaisu - NBT-AAD (https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)
#ifndef TCP_SERVER_HPP
#define TCP_SERVER_HPP

#include <stddef.h>
#include <stdint.h>
#include <pthread.h>
#include <signal.h>

namespace nbt {

typedef void (*ClientConnectedCallback)(int client_socket_fd, void* user_data);

class TcpServer {
public:
    TcpServer(uint16_t port = 5277);
    ~TcpServer();

    bool start();
    void stop();

    void setConnectionCallback(ClientConnectedCallback callback, void* user_data = NULL);
    void notifySessionEnded();
    void markSessionActive() { has_active_client_ = true; }   // re-assert after AASession::start() returned
    // On a join timeout, keep a working listener on the IP offered to the phone. An AP restart
    // (no offered IP) always forces a rebind. The accept thread owns the socket. Pass a literal for why.
    void requestRebind(const char* why, const char* offeredIp = NULL);

private:
    static void* acceptThreadStub(void* arg);
    void acceptLoop();

    static void* connectorThreadStub(void* arg);
    void connectorLoop();

    int tryConnect(const char* ip, uint16_t port, int timeout_ms);

    unsigned aaNets_[4];   // /24 of uap0 / wfd0 (host order), for the accept filter
    int aaNetCount_;
    void refreshAaNets();
    int openListener();                 // socket + SO_REUSEADDR + bind(INADDR_ANY:port_) + listen, -1 on failure
    void rebindNow(const char* why);
    void handleRebindRequest();
#ifdef NBT_HOST_TEST
    friend struct TcpRecoveryTest;
#endif

    uint16_t port_;
    int server_fd_;
    pthread_t accept_thread_;
    pthread_t connector_thread_;
    volatile bool is_running_;
    volatile bool has_active_client_;

    ClientConnectedCallback client_callback_;
    void* client_user_data_;
    pthread_mutex_t rebind_mx_;
    const char* rebind_why_;            // NULL when no request is pending
    uint32_t offered_ip_;               // network order, zero forces a fresh socket
    unsigned sel_errs_;                 // consecutive select()/accept() errors on the listener
    int last_err_;
    unsigned accepts_;
};

} // namespace nbt

#endif // TCP_SERVER_HPP
