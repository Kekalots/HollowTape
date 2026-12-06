#pragma once

// 联机消息协议：一个「类型 + 整数参数 + 字符串参数」的通用信封。
// 刻意设计成最通用的形状 —— 出牌动作、状态快照、房间握手都能用它承载，
// 不需要为每种消息写一套专门的序列化代码。
//
// 编码格式（全部小端，跨端一致）：
//   [4B type][4B int 个数][N×4B int][4B str 个数][每条 str: 4B 长度 + 字节]
//
// 不依赖 cocos 引擎，可被纯控制台程序编译测试。

#include <cstdint>
#include <string>
#include <vector>

namespace net {

struct Message {
    int type = 0;
    std::vector<int> ints;
    std::vector<std::string> strs;

    // 便捷访问：越界返回 0，避免到处写边界判断。
    int intAt(std::size_t i) const {
        return i < ints.size() ? ints[i] : 0;
    }
    const std::string& strAt(std::size_t i) const {
        static const std::string kEmpty;
        return i < strs.size() ? strs[i] : kEmpty;
    }
};

// 序列化到缓冲区（会先 clear）。
void encodeMessage(const Message& msg, std::vector<char>& out);

// 从缓冲区反序列化。格式不合法时返回 false（不会抛异常）。
bool decodeMessage(const char* data, std::size_t n, Message& out);

// 便捷：直接收/发一条消息。
bool sendMessage(class Socket& sock, const Message& msg);
bool recvMessage(class Socket& sock, Message& out);

} // namespace net
