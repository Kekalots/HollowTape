#pragma once

// 跨平台 TCP 通信底座：Windows 走 WinSock，其余平台走 BSD socket。
// 刻意不 include 任何 cocos 头，只依赖标准库 —— 这样它能像 core/ 一样
// 被一个纯控制台程序编译跑通，网络协议在无引擎环境下就能验证。
//
// 模型：一条阻塞式 TCP 连接（回合制局域网联机，双方各一条连接足矣）。
// send/recv 都会等到完成或出错才返回；配合 NetPeer 的后台接收线程，
// 游戏主线程永远不会被网络卡住。

#include <cstdint>
#include <string>
#include <vector>

namespace net {

class Socket {
public:
    Socket();
    ~Socket();

    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;

    Socket(Socket&& other) noexcept;
    Socket& operator=(Socket&& other) noexcept;

    // 作为客户端连过去。host 接受点分十进制 IP（如 192.168.1.5）或主机名。
    // timeoutMs 超时后返回 false（避免填错 IP 时挂死）。
    bool connect(const std::string& host, int port, std::string& err, int timeoutMs = 5000);

    // 作为房主监听。成功后必须再调用 accept() 把连接接进来。
    bool listen(int port, std::string& err);

    // 阻塞直到有客户端连进来。out 拿到一条新的已连接 socket。
    bool accept(Socket& out, std::string& err);

    // 非阻塞 accept：有连接排队则成功返回 true；暂时没有连接返回 false 且
    // err 为空；真实错误返回 false 且 err 非空。用于「可被安全打断」的监听循环。
    bool acceptNonBlocking(Socket& out, std::string& err);

    // 发满 n 字节 / 收满 n 字节。返回 false 表示连接已断。
    bool sendAll(const void* data, int n);
    bool recvAll(void* data, int n);

    // 长度前缀成帧：先 4 字节大端长度，再 payload。收满一条完整消息才返回。
    // 双方收发必须成对使用 sendMessage / recvMessage，不要混用裸 send/recv。
    bool sendMessage(const void* data, int n);
    bool recvMessage(std::vector<char>& out);

    void close();
    bool isOpen() const { return _open; }

    // 半关闭（双向 shutdown）：能让另一个线程阻塞中的 recv 立即返回 0，
    // 用于后台接收线程的安全退出。调用后连接不再可收发。
    void shutdown();

private:
    // Windows 是 SOCKET（UINT_PTR），POSIX 是 int。统一存成 intptr_t，
    // 收发时再按平台转回各自的类型。
    std::intptr_t _fd;
    bool _open;
};

// 便捷封装：发送一段字符串消息。
bool sendString(Socket& sock, const std::string& text);

// 便捷封装：收一条消息并当作字符串返回。空字符串 + 返回 false 表示断线。
bool recvString(Socket& sock, std::string& out);

// 返回本机第一个非回环 IPv4 地址（如 "192.168.1.20"）；找不到时返回空串。
// 供「创建联机房间」大厅把本机 IP 显示给对手，方便局域网连接。
std::string getLocalIPv4();

} // namespace net
