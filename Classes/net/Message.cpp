#include "net/Message.h"
#include "net/Socket.h"

#include <cstring>

namespace net {

namespace {

// 小端写入/读取一个 32 位整数，跨端一致。
void putU32(std::vector<char>& out, std::uint32_t v) {
    out.push_back(static_cast<char>(v & 0xFF));
    out.push_back(static_cast<char>((v >> 8) & 0xFF));
    out.push_back(static_cast<char>((v >> 16) & 0xFF));
    out.push_back(static_cast<char>((v >> 24) & 0xFF));
}

bool getU32(const char*& p, const char* end, std::uint32_t& v) {
    if (end - p < 4) return false;
    v = static_cast<std::uint32_t>(static_cast<unsigned char>(p[0])) |
        (static_cast<std::uint32_t>(static_cast<unsigned char>(p[1])) << 8) |
        (static_cast<std::uint32_t>(static_cast<unsigned char>(p[2])) << 16) |
        (static_cast<std::uint32_t>(static_cast<unsigned char>(p[3])) << 24);
    p += 4;
    return true;
}

} // namespace

void encodeMessage(const Message& msg, std::vector<char>& out) {
    out.clear();
    putU32(out, static_cast<std::uint32_t>(msg.type));

    putU32(out, static_cast<std::uint32_t>(msg.ints.size()));
    for (int v : msg.ints) putU32(out, static_cast<std::uint32_t>(v));

    putU32(out, static_cast<std::uint32_t>(msg.strs.size()));
    for (const std::string& s : msg.strs) {
        putU32(out, static_cast<std::uint32_t>(s.size()));
        out.insert(out.end(), s.begin(), s.end());
    }
}

bool decodeMessage(const char* data, std::size_t n, Message& out) {
    out = Message();
    const char* p = data;
    const char* end = data + n;

    std::uint32_t type = 0;
    if (!getU32(p, end, type)) return false;
    out.type = static_cast<int>(type);

    std::uint32_t intCount = 0;
    if (!getU32(p, end, intCount)) return false;
    if (intCount > (1u << 20)) return false; // 防御异常值
    out.ints.reserve(intCount);
    for (std::uint32_t i = 0; i < intCount; ++i) {
        std::uint32_t v = 0;
        if (!getU32(p, end, v)) return false;
        out.ints.push_back(static_cast<int>(v));
    }

    std::uint32_t strCount = 0;
    if (!getU32(p, end, strCount)) return false;
    if (strCount > (1u << 20)) return false;
    out.strs.reserve(strCount);
    for (std::uint32_t i = 0; i < strCount; ++i) {
        std::uint32_t len = 0;
        if (!getU32(p, end, len)) return false;
        if (len > (1u << 24)) return false;
        if (end - p < static_cast<std::ptrdiff_t>(len)) return false;
        out.strs.emplace_back(p, len);
        p += len;
    }

    // 允许尾部有多余字节（向前兼容），但至少要能解出完整结构。
    return true;
}

bool sendMessage(Socket& sock, const Message& msg) {
    std::vector<char> buf;
    encodeMessage(msg, buf);
    return sock.sendMessage(buf.data(), static_cast<int>(buf.size()));
}

bool recvMessage(Socket& sock, Message& out) {
    std::vector<char> buf;
    if (!sock.recvMessage(buf)) return false;
    return decodeMessage(buf.data(), buf.size(), out);
}

} // namespace net
