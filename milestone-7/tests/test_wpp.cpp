// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright (c) 2026 nanaisu - NBT-AAD (https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)
#include "wireless_setup.hpp"
#include <stdio.h>
#include <assert.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/socket.h>
using namespace nbt;

static ApInfo g_ap;
static int g_fd;
static void* phone(void*) {
    // read WifiStartRequest
    uint8_t h[4]; read(g_fd, h, 4);
    int len = (h[0] << 8) | h[1]; int id = (h[2] << 8) | h[3];
    uint8_t b[256]; read(g_fd, b, len);
    assert(id == 1);
    // expect ip string tag 0x0a, port field 2
    assert(b[0] == 0x0a && b[1] == (uint8_t)g_ap.ip.size());
    uint64_t port = 0; assert(wpp::findVarintField(b, len, 2, port) && port == 52770);
    // send WifiStartResponse (7) status=0, then WifiInfoRequest (2)
    std::vector<uint8_t> p; wpp::putString(p, 2, "172.16.224.1"); wpp::putInt(p, 3, 52770); wpp::putInt(p, 4, 0);
    std::vector<uint8_t> f = wpp::frame(7, p); write(g_fd, &f[0], f.size());
    std::vector<uint8_t> e; f = wpp::frame(2, e); write(g_fd, &f[0], f.size());
    read(g_fd, h, 4); len = (h[0] << 8) | h[1]; id = (h[2] << 8) | h[3];
    read(g_fd, b, len);
    assert(id == 3);
    assert(b[0] == 0x0a && memcmp(b + 2, "Toyota51807 CarPlay", 19) == 0);
    uint64_t sec = 0, apt = 0;
    assert(wpp::findVarintField(b, len, 4, sec) && sec == 8);
    assert(wpp::findVarintField(b, len, 5, apt) && apt == 1);
    std::vector<uint8_t> s; wpp::putInt(s, 1, 0);
    f = wpp::frame(6, s); write(g_fd, &f[0], f.size());
    return NULL;
}

// The phone closes its write side after the start response. Leave its read side
// open so the real handshake can write the request (and, in mode 2, AP info).
static WifiStartClose checkClose(const ApInfo& ap, int mode, bool ack, bool askInfo) {
    int sv[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);
    if (ack) {
        std::vector<uint8_t> p;
        wpp::putInt(p, 3, 0);
        std::vector<uint8_t> f = wpp::frame(7, p);
        assert(write(sv[1], &f[0], f.size()) == (ssize_t)f.size());
    }
    if (askInfo) {
        std::vector<uint8_t> f = wpp::frame(2, std::vector<uint8_t>());
        assert(write(sv[1], &f[0], f.size()) == (ssize_t)f.size());
    }
    assert(shutdown(sv[1], SHUT_WR) == 0);
    WifiStartClose closed = kStartAckOnly;
    assert(runWirelessHandshake(sv[0], ap, 52770, 2000, mode, &closed) == ack);
    close(sv[0]);
    close(sv[1]);
    return closed;
}

static void checkJoinWait(const ApInfo& ap) {
    const WifiStartClose legacy = checkClose(ap, 0, true, false);
    const WifiStartClose proactive = checkClose(ap, 2, true, false);
    assert(legacy == kStartAckOnly && proactive == kStartAckWithInfo);
    assert(checkClose(ap, 0, true, true) == kStartAckWithInfo);
    assert(checkClose(ap, 2, false, false) == kNoStartClose);

    typedef WifiJoinWait Join;
    Join join;
    // The first link completes before the close. Only a subsequent completion
    // breaks the wait. The next offer includes AP details and can also be retried.
    join.begin(true, 0, legacy, 1);
    assert(join.poll(1, false, false, false) == Join::Waiting);
    assert(join.poll(2, false, false, false) == Join::Retry);
    join.begin(true, 2, proactive, 2);
    assert(join.poll(3, false, false, false) == Join::Retry);

    // Repeated links must eventually reach ordinary recovery, even if the
    // phone goes back through legacy mode. A real timeout re-arms the policy.
    join.begin(true, 0, legacy, 3);
    assert(join.poll(4, false, false, false) == Join::Waiting);
    assert(join.poll(4, false, false, true) == Join::TimedOut);
    join.begin(true, 2, proactive, 4);
    assert(join.poll(5, false, false, false) == Join::Retry);
    join.begin(true, 2, proactive, 5);
    assert(join.poll(6, false, false, false) == Join::Waiting);
    assert(join.poll(6, true, false, true) == Join::Connected);

    // The final poll still sees an incoming retry. TCP or USB takes precedence.
    join.begin(true, 2, proactive, 6);
    assert(join.poll(7, false, false, true) == Join::Retry);
    join.begin(true, 0, legacy, 7);
    assert(join.poll(8, true, false, false) == Join::Connected);
    join.begin(true, 2, proactive, 8);
    assert(join.poll(9, false, true, false) == Join::Usb);

    // Pinned modes, explicit success, and solicited AP info keep the full wait.
    join.begin(false, 2, proactive, 9);
    assert(join.poll(10, false, false, false) == Join::Waiting);
    join.begin(false, 0, legacy, 10);
    assert(join.poll(11, false, false, false) == Join::Waiting);
    join.begin(true, 2, kNoStartClose, 11);
    assert(join.poll(12, false, false, false) == Join::Waiting);
    join.begin(true, 1, legacy, 12);
    assert(join.poll(13, false, false, false) == Join::Waiting);
    join.begin(true, 0, kStartAckWithInfo, 13);
    assert(join.poll(14, false, false, false) == Join::Waiting);
    assert(join.poll(14, false, false, true) == Join::TimedOut);

    // A session can also start between two attempts, outside the wait loop.
    join.begin(true, 2, proactive, 14);
    assert(join.poll(15, false, false, false) == Join::Retry);
    join.reset();
    join.begin(true, 2, proactive, 15);
    assert(join.poll(16, false, false, false) == Join::Retry);
}

int main() {
    // cfg parser
    FILE* c = fopen("t_iap2_wifi.cfg", "w");
    fputs("[accessory]\nname=x\n[WiFi]\nenable=yes\n;BSSID=48a9d2ba070b\nSSID=Toyota51807 CarPlay\nPassphrase=testpass123\nSecurityType=WPA2\nChannel=1\n[other]\nSSID=no\n", c);
    fclose(c);
    ApInfo ap; assert(loadCarPlayApConfig("t_iap2_wifi.cfg", ap));
    assert(ap.ssid == "Toyota51807 CarPlay" && ap.key == "testpass123" && ap.security == 8);
    ap.ip = "172.16.224.1"; ap.bssid = "48:A9:D2:BA:07:0B"; g_ap = ap;
    // wire sanity vs. documented example: field 3 bssid must use tag 0x1a
    std::vector<uint8_t> r = wpp::buildInfoResponse(ap);
    bool found = false; for (size_t i = 4; i + 1 < r.size(); ++i) if (r[i] == 0x1a && r[i+1] == 17) found = true;
    assert(found);
    int sv[2]; assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);
    g_fd = sv[1];
    pthread_t t; pthread_create(&t, NULL, phone, NULL);
    WifiStartClose closed = kStartAckOnly;
    bool ok = runWirelessHandshake(sv[0], ap, 52770, 2000, 0, &closed);
    pthread_join(t, NULL);
    assert(ok && closed == kNoStartClose);
    close(sv[0]);
    close(sv[1]);
    checkJoinWait(ap);
    printf("test_wpp OK\n");
    return 0;
}
