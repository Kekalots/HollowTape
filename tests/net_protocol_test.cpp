// 协议层自测：消息信封序列化 + 游戏消息构造 + loopback 完整握手流程。
// 用法：
//   g++ -std=c++11 -I Classes tests/net_protocol_test.cpp \
//       Classes/net/Socket.cpp Classes/net/Message.cpp Classes/net/GameProtocol.cpp \
//       -o /tmp/net_protocol_test
//   /tmp/net_protocol_test
// 全部 [PASS] 返回 0。

#include "net/GameProtocol.h"
#include "net/Message.h"
#include "net/Socket.h"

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

void roundTripTest() {
    net::Message m = net::makeHello("房主", "深夜合作");
    std::vector<char> buf;
    net::encodeMessage(m, buf);

    net::Message out;
    check(net::decodeMessage(buf.data(), buf.size(), out), "decode hello");
    check(out.type == static_cast<int>(net::MsgType::Hello), "type == Hello");
    check(out.intAt(0) == net::kProtocolVersion, "protocol version");
    check(out.strAt(0) == "房主", "host name (utf8)");
    check(out.strAt(1) == "深夜合作", "room name (utf8)");

    // 带牌组的 AssignRole。
    std::vector<std::string> deck;
    deck.push_back("ye_strike");
    deck.push_back("ye_defend");
    net::Message assign = net::makeAssignRole("ye", deck);
    buf.clear();
    net::encodeMessage(assign, buf);
    net::Message a2;
    check(net::decodeMessage(buf.data(), buf.size(), a2), "decode assign");
    check(a2.strAt(0) == "ye", "role id");
    check(a2.strs.size() == 3, "assign strs = role + 2 deck");
    check(a2.strAt(2) == "ye_defend", "deck[1]");

    // 出牌动作。
    net::Message play = net::makePlayCard(1, 2, -1);
    buf.clear();
    net::encodeMessage(play, buf);
    net::Message p2;
    check(net::decodeMessage(buf.data(), buf.size(), p2), "decode play");
    check(p2.intAt(0) == 1 && p2.intAt(1) == 2 && p2.intAt(2) == -1, "play params");

    // 畸形数据不崩、返回 false。
    const char junk[] = "\x01\x02\x03";
    net::Message bad;
    check(!net::decodeMessage(junk, 3, bad), "malformed rejected");
}

void handshakeTest() {
    const int kPort = 43211;

    std::string hostResult;
    std::thread host([&]() {
        net::Socket listener;
        std::string err;
        if (!listener.listen(kPort, err)) return;
        net::Socket peer;
        if (!listener.accept(peer, err)) return;

        // 1) 发 Hello。
        net::sendMessage(peer, net::makeHello("房主", "测试房"));

        // 2) 收 HelloAck。
        net::Message ack;
        if (!net::recvMessage(peer, ack)) return;

        // 3) 发 AssignRole。
        std::vector<std::string> deck{"ye_strike", "ye_defend"};
        net::sendMessage(peer, net::makeAssignRole("ye", deck));

        // 4) 收 Ready + 发 StartBattle。
        net::Message ready;
        if (!net::recvMessage(peer, ready)) return;
        net::sendMessage(peer, net::makeStartBattle(12345u, "enemy_slime,enemy_slime,enemy_boss"));

        hostResult = ack.strAt(0) + "|" + std::to_string(ready.intAt(0));
        peer.close();
        listener.close();
    });

    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    {
        net::Socket guest;
        std::string err;
        check(guest.connect("127.0.0.1", kPort, err), "handshake connect");

        net::Message hello;
        check(net::recvMessage(guest, hello), "recv hello");
        check(hello.type == static_cast<int>(net::MsgType::Hello), "hello type");

        net::Message ack;
        ack.type = static_cast<int>(net::MsgType::HelloAck);
        ack.strs.push_back("访客");
        check(net::sendMessage(guest, ack), "send HelloAck");

        net::Message assign;
        check(net::recvMessage(guest, assign), "recv assign");
        check(assign.strAt(0) == "ye", "assign role");

        net::Message ready;
        ready.type = static_cast<int>(net::MsgType::Ready);
        ready.ints.push_back(1);
        check(net::sendMessage(guest, ready), "send ready");

        net::Message start;
        check(net::recvMessage(guest, start), "recv start");
        check(start.intAt(0) == 12345, "start seed");
        check(start.strAt(0).find("enemy_boss") != std::string::npos, "start enemy list");
    }

    host.join();
    check(hostResult == "访客|1", "host handshake complete");
}

} // namespace

int main() {
    roundTripTest();
    handshakeTest();

    if (g_failures == 0) {
        std::printf("\nALL PROTOCOL TESTS PASSED\n");
        return 0;
    }
    std::printf("\n%d PROTOCOL TEST(S) FAILED\n", g_failures);
    return 1;
}
