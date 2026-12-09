// NetPeer 自测：非阻塞会话（后台线程 + poll）。不依赖引擎，可单独编译运行。
// 用法：
//   g++ -std=c++11 -pthread -I Classes tests/net_peer_test.cpp \
//       Classes/net/Socket.cpp Classes/net/Message.cpp Classes/net/GameProtocol.cpp \
//       Classes/net/NetPeer.cpp -o /tmp/net_peer_test
//   /tmp/net_peer_test
// 全部 [PASS] 返回 0。

#include "net/GameProtocol.h"
#include "net/NetPeer.h"

#include <cstdio>
#include <string>
#include <thread>
#include <vector>

namespace {

int g_failures = 0;

void check(bool cond, const char* what) {
    if (cond) {
        std::printf("[PASS] %s\n", what);
    } else {
        std::printf("[FAIL] %s\n", what);
        ++g_failures;
    }
}

// 轮询等待条件成立，最多等 timeoutMs。
bool waitFor(bool (*pred)(void*), void* arg, int timeoutMs) {
    const int kStepMs = 10;
    for (int elapsed = 0; elapsed < timeoutMs; elapsed += kStepMs) {
        if (pred(arg)) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(kStepMs));
    }
    return pred(arg);
}

} // namespace

namespace {

struct HostCtx { net::NetPeer* host; };
bool hostConnected(void* p) {
    return static_cast<HostCtx*>(p)->host->connected();
}

struct GuestCtx { net::NetPeer* guest; };
bool guestConnected(void* p) {
    return static_cast<GuestCtx*>(p)->guest->connected();
}

struct GuestDead { net::NetPeer* guest; };
bool guestDead(void* p) {
    return static_cast<GuestDead*>(p)->guest->state() == net::NetPeer::State::Dead;
}

} // namespace

int main() {
    const int kPort = 43212;

    // 1) 房主 + 访客建立连接。
    net::NetPeer* host = net::NetPeer::host(kPort);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    net::NetPeer* guest = net::NetPeer::join("127.0.0.1", kPort);

    HostCtx hc{host};
    GuestCtx gc{guest};
    check(waitFor(&hostConnected, &hc, 2000), "host connected");
    check(waitFor(&guestConnected, &gc, 2000), "guest connected");

    // 2) 双向收发。
    check(host->send(net::makeHello("房主", "测试房")), "host send hello");

    std::vector<net::Message> msgs;
    bool guestGotHello = false;
    for (int i = 0; i < 200 && !guestGotHello; ++i) {
        guest->poll(msgs);
        for (const auto& m : msgs) {
            if (m.type == static_cast<int>(net::MsgType::Hello) && m.strAt(0) == "房主") {
                guestGotHello = true;
            }
        }
        if (!guestGotHello) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    check(guestGotHello, "guest received hello");

    net::Message ack;
    ack.type = static_cast<int>(net::MsgType::HelloAck);
    ack.strs.push_back("访客");
    check(guest->send(ack), "guest send ack");

    bool hostGotAck = false;
    for (int i = 0; i < 200 && !hostGotAck; ++i) {
        host->poll(msgs);
        for (const auto& m : msgs) {
            if (m.type == static_cast<int>(net::MsgType::HelloAck) && m.strAt(0) == "访客") {
                hostGotAck = true;
            }
        }
        if (!hostGotAck) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    check(hostGotAck, "host received ack");

    // 3) 访客主动断开 → host 应进入 Dead 并给出原因。
    delete guest;
    HostCtx hc2{host};
    bool hostDead = false;
    for (int i = 0; i < 300 && !hostDead; ++i) {
        hostDead = (host->state() == net::NetPeer::State::Dead);
        if (!hostDead) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    check(hostDead, "host detects guest disconnect");
    check(!host->error().empty(), "host has error text");

    // 4) 连一个必然失败的端口 → Dead + 错误信息。
    // 等待窗口必须盖住 Socket::connect 的 5s 超时：本机装了 TUN/VPN 类适配器时
    // （本机 IPv4 落在 100.64/10 的 CGNAT 段），loopback 上的拒绝不会立刻回来，
    // 实测要 2s 甚至直接拖满 5s，原先给 3s 会误判成「连接没失败」。
    net::NetPeer* bad = net::NetPeer::join("127.0.0.1", 1);
    GuestDead gd{bad};
    check(waitFor(&guestDead, &gd, 9000), "bad join fails within connect timeout");
    check(!bad->error().empty(), "bad join sets error");
    delete bad;

    delete host;

    // 5) 房主仍在等待访客时销毁，不应挂起（析构要能打断 accept 循环）。
    {
        net::NetPeer* lonelyHost = net::NetPeer::host(43213);
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        delete lonelyHost; // 若卡死，整个测试会超时
        check(true, "host destroyed while waiting (no hang)");
    }

    if (g_failures == 0) {
        std::printf("\nALL NETPEER TESTS PASSED\n");
        return 0;
    }
    std::printf("\n%d NETPEER TEST(S) FAILED\n", g_failures);
    return 1;
}
