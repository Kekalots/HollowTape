#include "net/Socket.h"

#include <cstring>

#ifdef _WIN32
    #include <winsock2.h>
    #include <ws2tcpip.h>
    #pragma comment(lib, "ws2_32.lib")
#else
    #include <sys/socket.h>
    #include <netinet/in.h>
    #include <netinet/tcp.h>
    #include <arpa/inet.h>
    #include <netdb.h>
    #include <unistd.h>
    #include <fcntl.h>
    #include <cerrno>
#endif

namespace net {

namespace {

// Windows 需要在用 socket 前先 WSAStartup。用一个「首次构造即有副作用」的
// 静态对象，保证进程里第一次碰 socket 之前已经初始化好。
#ifdef _WIN32
struct WinSockInit {
    WinSockInit() {
        WSADATA data;
        WSAStartup(MAKEWORD(2, 2), &data);
    }
    ~WinSockInit() {
        WSACleanup();
    }
};
static WinSockInit g_winsock;
#endif

// 把点分十进制字符串填进 sockaddr_in。成功返回 true。
bool parseIpv4(const std::string& host, sockaddr_in& addr) {
    addr.sin_family = AF_INET;
    return inet_pton(AF_INET, host.c_str(), &addr.sin_addr) == 1;
}

// 设置非阻塞模式（connect 超时实现要用）。
bool setNonBlocking(std::intptr_t fd, bool on) {
#ifdef _WIN32
    u_long mode = on ? 1 : 0;
    return ::ioctlsocket(static_cast<SOCKET>(fd), FIONBIO, &mode) == 0;
#else
    int flags = ::fcntl(static_cast<int>(fd), F_GETFL, 0);
    if (flags < 0) return false;
    if (on) flags |= O_NONBLOCK;
    else flags &= ~O_NONBLOCK;
    return ::fcntl(static_cast<int>(fd), F_SETFL, flags) == 0;
#endif
}

// 帧头和负载分两次写入。小包不等待前一段的 ACK，避免每次访客确认额外等待。
void enableNoDelay(std::intptr_t fd) {
    const int on = 1;
#ifdef _WIN32
    ::setsockopt(static_cast<SOCKET>(fd), IPPROTO_TCP, TCP_NODELAY,
                 reinterpret_cast<const char*>(&on), sizeof(on));
#else
    ::setsockopt(static_cast<int>(fd), IPPROTO_TCP, TCP_NODELAY, &on, sizeof(on));
#endif
}

// connect 返回「进行中」的判定（非阻塞 socket 的正常表现）。
bool isConnectInProgress() {
#ifdef _WIN32
    return WSAGetLastError() == WSAEWOULDBLOCK;
#else
    return errno == EINPROGRESS;
#endif
}

} // namespace

Socket::Socket() : _fd(-1), _open(false) {}

Socket::~Socket() {
    close();
}

void Socket::close() {
    if (!_open) return;
#ifdef _WIN32
    ::closesocket(static_cast<SOCKET>(_fd));
#else
    ::close(static_cast<int>(_fd));
#endif
    _fd = -1;
    _open = false;
}

Socket::Socket(Socket&& other) noexcept : _fd(other._fd), _open(other._open) {
    other._fd = -1;
    other._open = false;
}

Socket& Socket::operator=(Socket&& other) noexcept {
    if (this != &other) {
        close();
        _fd = other._fd;
        _open = other._open;
        other._fd = -1;
        other._open = false;
    }
    return *this;
}

void Socket::shutdown() {
    if (!_open) return;
#ifdef _WIN32
    ::shutdown(static_cast<SOCKET>(_fd), SD_BOTH);
#else
    ::shutdown(static_cast<int>(_fd), SHUT_RDWR);
#endif
}

bool Socket::connect(const std::string& host, int port, std::string& err, int timeoutMs) {
    close();
#ifdef _WIN32
    SOCKET fd = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (fd == INVALID_SOCKET) { err = "socket() failed"; return false; }
#else
    int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) { err = "socket() failed"; return false; }
#endif
    std::intptr_t raw = static_cast<std::intptr_t>(fd);

    sockaddr_in addr;
    std::memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<unsigned short>(port));

    if (!parseIpv4(host, addr)) {
        // 不是点分十进制就按主机名解析（局域网里一般直接填 IP，这步是兜底）。
        addrinfo hints;
        std::memset(&hints, 0, sizeof(hints));
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_STREAM;
        addrinfo* res = nullptr;
        if (getaddrinfo(host.c_str(), nullptr, &hints, &res) != 0 || !res) {
#ifdef _WIN32
            ::closesocket(fd);
#else
            ::close(fd);
#endif
            err = "无法解析主机名: " + host;
            return false;
        }
        addr = *reinterpret_cast<sockaddr_in*>(res->ai_addr);
        freeaddrinfo(res);
    }

    // 非阻塞 connect + select 超时，避免填错 IP 时挂死。
    setNonBlocking(raw, true);
    int rc;
#ifdef _WIN32
    rc = ::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
#else
    rc = ::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
#endif

    if (rc != 0) {
        if (!isConnectInProgress()) {
            setNonBlocking(raw, false);
#ifdef _WIN32
            ::closesocket(fd);
#else
            ::close(fd);
#endif
            err = "connect() 失败（目标不可达）";
            return false;
        }
        // 等待可写 = 连接完成或失败。
        fd_set wfds;
        FD_ZERO(&wfds);
#ifdef _WIN32
        FD_SET(fd, &wfds);
#else
        FD_SET(static_cast<int>(fd), &wfds);
#endif
        timeval tv;
        tv.tv_sec = timeoutMs / 1000;
        tv.tv_usec = (timeoutMs % 1000) * 1000;
        int sel = ::select(
#ifdef _WIN32
            0,
#else
            static_cast<int>(fd) + 1,
#endif
            nullptr, &wfds, nullptr, &tv);
        if (sel <= 0) {
            setNonBlocking(raw, false);
#ifdef _WIN32
            ::closesocket(fd);
#else
            ::close(fd);
#endif
            err = "连接超时";
            return false;
        }
        // 读 SO_ERROR 确认真实结果。
        int soErr = 0;
#ifdef _WIN32
        int soLen = sizeof(soErr);
        ::getsockopt(fd, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&soErr), &soLen);
#else
        socklen_t soLen = sizeof(soErr);
        ::getsockopt(fd, SOL_SOCKET, SO_ERROR, &soErr, &soLen);
#endif
        if (soErr != 0) {
            setNonBlocking(raw, false);
#ifdef _WIN32
            ::closesocket(fd);
#else
            ::close(fd);
#endif
            err = "连接被拒绝";
            return false;
        }
    }

    setNonBlocking(raw, false);
    enableNoDelay(raw);
    _fd = raw;
    _open = true;
    return true;
}

bool Socket::listen(int port, std::string& err) {
    close();
#ifdef _WIN32
    SOCKET fd = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (fd == INVALID_SOCKET) { err = "socket() failed"; return false; }
#else
    int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) { err = "socket() failed"; return false; }
#endif

    // 允许端口被占用后快速重启复用。
    int yes = 1;
#ifdef _WIN32
    ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&yes), sizeof(yes));
#else
    ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
#endif

    sockaddr_in addr;
    std::memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(static_cast<unsigned short>(port));

#ifdef _WIN32
    if (::bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == SOCKET_ERROR) {
        ::closesocket(fd);
        err = "bind() 失败（端口可能被占用）";
        return false;
    }
    if (::listen(fd, 1) == SOCKET_ERROR) {
        ::closesocket(fd);
        err = "listen() 失败";
        return false;
    }
#else
    if (::bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        ::close(fd);
        err = "bind() 失败（端口可能被占用）";
        return false;
    }
    if (::listen(fd, 1) != 0) {
        ::close(fd);
        err = "listen() 失败";
        return false;
    }
#endif

    _fd = static_cast<std::intptr_t>(fd);
    _open = true;
    return true;
}

bool Socket::accept(Socket& out, std::string& err) {
    if (!_open) { err = "尚未监听"; return false; }
#ifdef _WIN32
    SOCKET client = ::accept(static_cast<SOCKET>(_fd), nullptr, nullptr);
    if (client == INVALID_SOCKET) { err = "accept() 失败"; return false; }
#else
    int client = ::accept(static_cast<int>(_fd), nullptr, nullptr);
    if (client < 0) { err = "accept() 失败"; return false; }
#endif
    out.close();
    out._fd = static_cast<std::intptr_t>(client);
    enableNoDelay(out._fd);
    out._open = true;
    return true;
}

bool Socket::acceptNonBlocking(Socket& out, std::string& err) {
    err.clear();
    if (!_open) { err = "尚未监听"; return false; }

    // 先用 select 判断有没有连接排队，避免阻塞。
    fd_set rfds;
    FD_ZERO(&rfds);
#ifdef _WIN32
    FD_SET(static_cast<SOCKET>(_fd), &rfds);
    timeval tv;
    tv.tv_sec = 0;
    tv.tv_usec = 0;
    int sel = ::select(0, &rfds, nullptr, nullptr, &tv);
#else
    FD_SET(static_cast<int>(_fd), &rfds);
    timeval tv;
    tv.tv_sec = 0;
    tv.tv_usec = 0;
    int sel = ::select(static_cast<int>(_fd) + 1, &rfds, nullptr, nullptr, &tv);
#endif
    if (sel <= 0) return false; // 没连接（err 留空表示「暂时没有」）
    return accept(out, err);
}

bool Socket::sendAll(const void* data, int n) {
    if (!_open || n <= 0) return false;
    const char* p = static_cast<const char*>(data);
    int sent = 0;
    while (sent < n) {
#ifdef _WIN32
        int r = ::send(static_cast<SOCKET>(_fd), p + sent, n - sent, 0);
        if (r == SOCKET_ERROR || r == 0) return false;
#else
        ssize_t r = ::send(static_cast<int>(_fd), p + sent, static_cast<size_t>(n - sent), 0);
        if (r <= 0) return false;
#endif
        sent += static_cast<int>(r);
    }
    return true;
}

bool Socket::recvAll(void* data, int n) {
    if (!_open || n <= 0) return false;
    char* p = static_cast<char*>(data);
    int got = 0;
    while (got < n) {
#ifdef _WIN32
        int r = ::recv(static_cast<SOCKET>(_fd), p + got, n - got, 0);
        if (r == SOCKET_ERROR || r == 0) return false;
#else
        ssize_t r = ::recv(static_cast<int>(_fd), p + got, static_cast<size_t>(n - got), 0);
        if (r <= 0) return false;
#endif
        got += static_cast<int>(r);
    }
    return true;
}

bool Socket::sendMessage(const void* data, int n) {
    if (n < 0) return false;
    // 4 字节大端长度 + payload。
    std::uint32_t len = static_cast<std::uint32_t>(n);
    unsigned char hdr[4];
    hdr[0] = static_cast<unsigned char>((len >> 24) & 0xFF);
    hdr[1] = static_cast<unsigned char>((len >> 16) & 0xFF);
    hdr[2] = static_cast<unsigned char>((len >> 8) & 0xFF);
    hdr[3] = static_cast<unsigned char>(len & 0xFF);
    if (!sendAll(hdr, 4)) return false;
    if (n > 0 && !sendAll(data, n)) return false;
    return true;
}

bool Socket::recvMessage(std::vector<char>& out) {
    unsigned char hdr[4];
    if (!recvAll(hdr, 4)) return false;
    std::uint32_t len = (static_cast<std::uint32_t>(hdr[0]) << 24) |
                        (static_cast<std::uint32_t>(hdr[1]) << 16) |
                        (static_cast<std::uint32_t>(hdr[2]) << 8) |
                        static_cast<std::uint32_t>(hdr[3]);
    // 防御：拒绝离谱的超长消息，避免恶意/错误数据撑爆内存。
    if (len > (1u << 24)) return false; // 16 MiB 上限
    out.resize(len);
    if (len > 0 && !recvAll(out.data(), static_cast<int>(len))) return false;
    return true;
}

bool sendString(Socket& sock, const std::string& text) {
    return sock.sendMessage(text.data(), static_cast<int>(text.size()));
}

bool recvString(Socket& sock, std::string& out) {
    std::vector<char> buf;
    if (!sock.recvMessage(buf)) return false;
    out.assign(buf.begin(), buf.end());
    return true;
}

std::string getLocalIPv4() {
    char hostname[256] = {0};
    if (gethostname(hostname, sizeof(hostname)) != 0) {
        return std::string();
    }
    addrinfo hints;
    std::memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* res = nullptr;
    if (getaddrinfo(hostname, nullptr, &hints, &res) != 0) {
        return std::string();
    }
    std::string ip;
    for (addrinfo* p = res; p != nullptr; p = p->ai_next) {
        if (p->ai_family == AF_INET && p->ai_addr != nullptr) {
            char buf[INET_ADDRSTRLEN] = {0};
            const sockaddr_in* sin = reinterpret_cast<const sockaddr_in*>(p->ai_addr);
            if (inet_ntop(AF_INET, &sin->sin_addr, buf, sizeof(buf)) != nullptr) {
                ip = buf;
                if (ip.compare(0, 4, "127.") != 0) {
                    break;  // 优先返回局域网地址
                }
            }
        }
    }
    freeaddrinfo(res);
    return ip;
}

} // namespace net
