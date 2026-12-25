#pragma once

// 联机游戏协议：定义消息类型常量，以及每种消息的 int/str 参数语义。
// 只依赖 net/Message.h，不碰 cocos 引擎，可单独编译测试。
//
// 数据流约定（确定性复刻模型，双方各自本地结算同一个 Battle）：
//   host 建房 → guest 加入并发 Hello → host 回 HelloAck → 双方各自选角(CharacterPick)
//   → 双方各自 Ready → host 发 StartBattle（含 seed + 双方牌组/遗物/血量 + 敌人阵容）
//   → 访客发请求，房主按处理顺序发回所有生效动作。TCP 保序，访客仅按此序列结算。
//   → 战斗结束(本地都能算出，host 额外广播 BattleOver)。
// 注意：StateSync 保留但当前未启用（确定性复刻不需要传状态快照）。

#include "net/Message.h"

namespace net {

// 协议版本：结构不兼容时递增。
constexpr int kProtocolVersion = 2;

enum class MsgType : int {
    // —— 房间阶段 ——
    Hello = 1,        // guest→host：ints[0]=协议版本；strs[0]=访客名；strs[1]=房间名
    HelloAck = 2,     // host→guest：ints[0]=协议版本
    AssignRole = 3,   // host→guest：strs[0]=角色id；strs[1..]=初始牌组id列表（预留，当前走 CharacterPick）
    Ready = 4,        // 双向：准备完成（ints 无参数）
    StartBattle = 5,  // host→guest：ints[0..]=BattleSetup 编码（见 CoopSession.h 的 encodeBattleSetup）

    // —— 战斗阶段 ——
    // 下面两种动作最后一项是操作前的回合号。访客同一时间只允许一条待确认请求。
    ActionRejected = 13, // host→guest：请求失效，不扣牌、不扣费
    PlayCard = 6,     // 双向：ints[0]=玩家下标(0=host,1=guest)；ints[1]=手牌下标；ints[2]=目标下标（无目标填 -1）
    EndTurn = 7,      // 双向：ints[0]=玩家下标
    StateSync = 8,    // host→guest：全量状态快照（预留，确定性复刻未启用）
    BattleOver = 9,   // host→guest：ints[0]=1 胜利 / 0 失败

    // —— 大厅（双人合作补充）——
    CharacterPick = 12,  // 双向：ints[0]=角色枚举值(CharacterId)。双方各自宣布自己的角色。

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
Message makeHelloAck();
Message makeAssignRole(const std::string& roleId, const std::vector<std::string>& deckIds);
Message makeCharacterPick(int characterId);
Message makeReady();
Message makeStartBattle(std::uint32_t seed, const std::string& enemyList);
Message makePlayCard(int playerIndex, int handIndex, int targetIndex);
Message makeEndTurn(int playerIndex);
Message makeBattleOver(bool won);
Message makeBye();
Message makeError(const std::string& what);

} // namespace net
