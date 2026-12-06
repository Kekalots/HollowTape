#pragma once

// 联机游戏协议：定义消息类型常量，以及每种消息的 int/str 参数语义。
// 只依赖 net/Message.h，不碰 cocos 引擎，可单独编译测试。
//
// 数据流约定（host 权威模型）：
//   host 建房 → guest 加入 → host 分派角色/牌组 → 双方 ready →
//   host 开局 → guest 出牌/结束回合 → host 结算并回发 StateSync → 胜负。

#include "net/Message.h"

namespace net {

// 协议版本：结构不兼容时递增。
constexpr int kProtocolVersion = 1;

enum class MsgType : int {
    // —— 房间阶段 ——
    Hello = 1,        // host→guest：ints[0]=协议版本；strs[0]=房主名；strs[1]=房间名
    HelloAck = 2,     // guest→host：strs[0]=访客名
    AssignRole = 3,   // host→guest：strs[0]=角色id；strs[1..]=初始牌组id列表
    Ready = 4,        // 双向：准备完成（ints 无参数）
    StartBattle = 5,  // host→guest：ints[0]=随机种子；strs[0]=战斗配置（敌人列表，逗号分隔）

    // —— 战斗阶段 ——
    PlayCard = 6,     // guest→host：ints[0]=玩家下标(0=host,1=guest)；ints[1]=手牌下标；ints[2]=目标下标（无目标填 -1）
    EndTurn = 7,      // guest→host：ints[0]=玩家下标
    StateSync = 8,    // host→guest：全量状态快照，见 StateSync 编码约定（下方注释）
    BattleOver = 9,   // host→guest：ints[0]=1 胜利 / 0 失败

    // —— 通用 ——
    Bye = 10,         // 任一方：离开房间
    Error = 11,       // 任一方：strs[0]=错误说明
};

// StateSync 编码约定（ints 数组顺序，双方必须严格一致）：
//   [0] playerCount  [1] 当前回合玩家下标  [2] 是否结束(1/0)  [3] 胜负(1/0/-1未知)
//   之后每个玩家 8 个 int：hp, maxHp, block, energy, energyPerTurn, handSize,
//       drawPileSize, discardPileSize
//   之后每个敌人 7 个 int：id, hp, maxHp, block, intent, alive(1/0), stagger
//   之后每个事件 3 个 int：type, player(0/1), amount
// 字符串数组：strs[0..] 为每个玩家当前手牌卡id列表（先 host 再 guest）。
//
// 解析/构造的辅助函数放 GameProtocol.cpp，避免调用方手写下标。

// 便捷构造器。
Message makeHello(const std::string& hostName, const std::string& roomName);
Message makeAssignRole(const std::string& roleId, const std::vector<std::string>& deckIds);
Message makeStartBattle(std::uint32_t seed, const std::string& enemyList);
Message makePlayCard(int playerIndex, int handIndex, int targetIndex);
Message makeEndTurn(int playerIndex);
Message makeBye();
Message makeError(const std::string& what);

} // namespace net
