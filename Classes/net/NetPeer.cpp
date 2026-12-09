#include "net/NetPeer.h"

#include <utility>

namespace net {

NetPeer* NetPeer::host(int port) {
    return new NetPeer(true, "", port);
}

NetPeer* NetPeer::join(const std::string& host, int port) {
    return new NetPeer(false, host, port);
}

NetPeer::NetPeer(bool asHost, const std::string& host, int port)
    : _asHost(asHost),
      _host(host),
      _port(port),
      _state(static_cast<int>(State::Connecting)),
      _stopping(false) {
    _thread = std::thread(&NetPeer::run, this);
}

NetPeer::~NetPeer() {
    // 顺序：先打断后台线程，再 join，最后才允许对象消失。
    // Windows 上 shutdown() 对阻塞中的 recv 不保证立即返回（实测返回 0 之后
    // recv 仍卡住），必须 close 掉句柄才能把 recv 顶出来，所以 close 放在 join 之前。
    // 前提：析构时没有别的线程还在调本对象，否则这里的 close 会与 send 抢 fd。
    _stopping.store(true);
    _listener.close();  // 解阻塞 accept（房主仍在等访客时）
    _sock.shutdown();   // 先让对端看到 FIN，能正常退回
    _sock.close();      // 解阻塞 recv
    if (_thread.joinable()) _thread.join();
    _listener.close();
}

std::string NetPeer::error() const {
    std::lock_guard<std::mutex> lk(_errMutex);
    return _err;
}

void NetPeer::fail(const std::string& what) {
    {
        std::lock_guard<std::mutex> lk(_errMutex);
        if (_err.empty()) _err = what;
    }
    _state.store(static_cast<int>(State::Dead));
    // 注意：这里不 close socket —— 析构才 close，避免与游戏线程的 send 抢 fd。
}

void NetPeer::run() {
    std::string err;
    if (_asHost) {
        if (!_listener.listen(_port, err)) { fail(err); return; }
        // 非阻塞 accept 循环，配合 _stopping 让析构能安全打断「等访客」。
        while (!_stopping.load()) {
            Socket peer;
            std::string aerr;
            if (_listener.acceptNonBlocking(peer, aerr)) {
                _sock = std::move(peer);
                _listener.close();
                break;
            }
            if (!aerr.empty()) { fail(aerr); return; } // 真实错误
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        if (_stopping.load()) return; // 析构打断，静默退出
    } else {
        if (!_sock.connect(_host, _port, err, 5000)) { fail(err); return; }
    }

    _state.store(static_cast<int>(State::Connected));

    // 接收循环：阻塞收消息，推入收件箱；断开则退出。
    for (;;) {
        Message m;
        if (!recvMessage(_sock, m)) break;
        {
            std::lock_guard<std::mutex> lk(_inboxMutex);
            _inbox.push_back(std::move(m));
        }
    }
    fail("连接已断开");
}

int NetPeer::poll(std::vector<Message>& out) {
    out.clear();
    std::lock_guard<std::mutex> lk(_inboxMutex);
    out.swap(_inbox);
    return static_cast<int>(out.size());
}

bool NetPeer::send(const Message& msg) {
    if (state() != State::Connected) return false;
    if (!sendMessage(_sock, msg)) {
        fail("发送失败");
        return false;
    }
    return true;
}

} // namespace net
