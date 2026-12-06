// 网络层 loopback 自测：不依赖 cocos 引擎，可单独编译运行。
// 用法：
//   g++ -std=c++11 -I Classes tests/net_test.cpp Classes/net/Socket.cpp -o /tmp/net_test
//   /tmp/net_test
// 全部打印 [PASS] 并返回 0 即为通过。
//
// 覆盖：host 监听 + guest 连接、双向收发、长度前缀成帧、字符串收发、
//       多消息顺序、半关闭后的 recv 返回 false。

#include "net/Socket.h"

#include <cassert>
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

} // namespace

int main() {
    const int kPort = 43210;

    // 房主在后台线程监听并接受连接。
    std::vector<std::string> hostRecv;
    std::string hostErr;
    bool hostOk = false;

    std::thread host([&]() {
        net::Socket listener;
        if (!listener.listen(kPort, hostErr)) return;

        net::Socket peer;
        if (!listener.accept(peer, hostErr)) return;

        // 房主先发一条问候。
        if (!net::sendString(peer, "hello-from-host")) return;

        // 收两条回话，验证成帧顺序。
        std::string a, b;
        if (!net::recvString(peer, a)) return;
        if (!net::recvString(peer, b)) return;
        hostRecv.push_back(a);
        hostRecv.push_back(b);

        // 对方关闭后，再收应返回 false（半关闭检测）。
        std::string tail;
        bool closed = !net::recvString(peer, tail);

        hostOk = (a == "pong-1" && b == "pong-2" && closed);
        peer.close();
        listener.close();
    });

    // 给监听线程一点时间先起来。
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    {
        net::Socket client;
        std::string err;
        check(client.connect("127.0.0.1", kPort, err), "guest connect");

        std::string greeting;
        check(net::recvString(client, greeting), "guest recv greeting");
        check(greeting == "hello-from-host", "greeting content");

        check(net::sendString(client, "pong-1"), "guest send 1");
        check(net::sendString(client, "pong-2"), "guest send 2");
    }

    host.join();
    check(hostOk, "host received both replies + half-close detected");

    // 连接一个不存在的端口应失败。
    {
        net::Socket bad;
        std::string err;
        check(!bad.connect("127.0.0.1", 1, err), "connect refused fails");
        check(!err.empty(), "connect refused sets err");
    }

    // 本机 IP 探测：任何有网络栈的机器都应返回非空（至少 127.0.0.1）。
    {
        std::string ip = net::getLocalIPv4();
        check(!ip.empty(), "getLocalIPv4 returns non-empty");
        if (!ip.empty()) {
            std::printf("  [INFO] local IPv4 = %s\n", ip.c_str());
        }
    }

    if (g_failures == 0) {
        std::printf("\nALL NET TESTS PASSED\n");
        return 0;
    }
    std::printf("\n%d NET TEST(S) FAILED\n", g_failures);
    return 1;
}
