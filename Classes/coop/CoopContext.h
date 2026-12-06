#pragma once

// 联机会话的全局持有者。
//
// 场景切换会销毁场景对象，而 CoopSession 一析构就会断开连接 —— 所以会话必须
// 像 RunContext 那样活在场景之外：大厅创建它，战斗场景直接取用，战斗结束或
// 返回主菜单时 shutdown() 销毁。
//
// 本模块只依赖 coop/ 层（不碰 cocos 引擎），可被纯控制台程序测试。

#include "coop/CoopSession.h"

#include <memory>
#include <string>

namespace CoopContext {

// 联机固定端口。大厅和主界面共用这一个值，避免两处各写死一个数。
constexpr int kCoopPort = 8900;

// 是否持有会话。
bool active();

// 当前会话。active() 为 false 时返回 nullptr。
ht::coop::CoopSession* session();

// 建房（监听端口）/ 加入（连接 ip:port）。重复调用会先销毁旧会话。
void startHost(int port);
void startJoin(const std::string& ip, int port);

// 断开并销毁会话。
void shutdown();

// 读取房主 IP 覆盖：从工作目录的 host_ip.txt 读第一行非空内容并返回；
// 文件不存在或内容为空时返回 fallback。局域网联机时不改代码、改这个文件即可。
std::string hostIpOverride(const std::string& fallback);

}  // namespace CoopContext
