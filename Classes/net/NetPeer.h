#pragma once

// 联机会话：把「建连 + 收消息」放到后台线程，游戏主线程只调 poll()（非阻塞）
// 和 send()，永远不会被网络卡住。
//
// 状态机：Connecting → Connected → Dead（连接建立后进入 Connected；出错或
// 断开进入 Dead，error() 给出原因）。UI 每帧 poll() 一次即可。
//
// 用法：
//   房主：  NetPeer* peer = NetPeer::host(port);        // 立即返回
//   访客：  NetPeer* peer = NetPeer::join(ip, port);    // 立即返回
//   循环：  std::vector<Message> msgs; peer->poll(msgs);
//           if (peer->connected()) { ... }
//   发送：  peer->send(makeBye());

#include "net/Message.h"
#include "net/Socket.h"

#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace net {

class NetPeer {
public:
    enum class State { Connecting = 0, Connected = 1, Dead = 2 };

    // 房主：立即返回，后台监听并等待访客连入。
    static NetPeer* host(int port);
    // 访客：立即返回，后台连接（5 秒超时）。
    static NetPeer* join(const std::string& host, int port);

    ~NetPeer();

    NetPeer(const NetPeer&) = delete;
    NetPeer& operator=(const NetPeer&) = delete;

    State state() const { return static_cast<State>(_state.load()); }
    bool connected() const { return state() == State::Connected; }
    std::string error() const;

    // 非阻塞：把后台线程收到的消息全部搬进 out，返回条数。
    int poll(std::vector<Message>& out);

    // 发送消息。仅 Connected 后有效；失败会置 Dead 并返回 false。
    bool send(const Message& msg);

private:
    NetPeer(bool asHost, const std::string& host, int port);
    void run();       // 后台线程入口
    void fail(const std::string& what);

    bool _asHost;
    std::string _host;
    int _port;

    Socket _listener;  // 仅房主用：监听 socket（析构时关闭以解阻塞 accept）
    Socket _sock;      // 已建立的连接

    std::atomic<int> _state;
    std::atomic<bool> _stopping;

    mutable std::mutex _errMutex;
    std::string _err;

    std::mutex _inboxMutex;
    std::vector<Message> _inbox;

    std::thread _thread;
};

} // namespace net
