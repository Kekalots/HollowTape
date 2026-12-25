#pragma once

// 双人合作会话：把 net::NetPeer 和 core::Battle 串成一条完整流程
//   「建房/加入 → 选角色 → 双方准备 → 开局 → 同时出牌 → 结束」。
//
// 同步模型是「确定性复刻」：开局时把种子、双方牌组/遗物/血量、敌人阵容同步给
// 对端，双方各自在本地构造一个一模一样的 ht::Battle；之后网络只复制动作
// （出牌 / 结束回合），双方按同一条动作序列在本地结算，靠 Rng 的确定性保持一致。
//
// 只有 host 能开局；角色固定为 host=玩家0、guest=玩家1，和 Battle 里的
// _players 下标一一对应。UI 层只调这些方法，不直接碰 socket。
//
// 本模块不依赖 cocos 引擎，可被纯控制台程序编译测试（见 tests/coop_session_test.cpp）。

#include "core/Battle.h"
#include "core/MapData.h"
#include "net/GameProtocol.h"
#include "net/NetPeer.h"

#include <chrono>
#include <memory>
#include <string>
#include <vector>

namespace ht {
namespace coop {

// 消息信封来自 net 层，会话里大量用到，直接引入到本命名空间。
using net::Message;

// 开局前需要同步给双方的全部信息。双方各自用它在本机构造同一个 ht::Battle。
struct BattleSetup {
    std::uint32_t seed = 0;
    int nodeIndex = 0;  // mapNodes()[nodeIndex] 提供敌人阵容（双方表一致）
    int hostMaxHp = 0;
    std::vector<std::string> hostDeck;
    std::vector<std::string> hostRelics;
    int guestMaxHp = 0;
    std::vector<std::string> guestDeck;
    std::vector<std::string> guestRelics;
};

// BattleSetup ⇄ Message。编码约定（ints 顺序，小端由 Message 层保证）：
//   ints[0]=nodeIndex  ints[1]=hostMaxHp  ints[2]=host牌组数  ints[3]=host遗物数
//   ints[4]=guestMaxHp ints[5]=guest牌组数 ints[6]=guest遗物数
//   strs[0]=seed（十进制字符串）；strs[1..] = host牌组 + host遗物 + guest牌组 + guest遗物
Message encodeBattleSetup(const BattleSetup& setup);
bool decodeBattleSetup(const Message& msg, BattleSetup* out);

class CoopSession {
public:
    enum class Role { Host, Guest };
    enum class Phase { Waiting, Connected, Ready, Playing, Over, Closed };

    // 工厂。host 监听端口、guest 连接 ip:port，均立即返回。
    // 底层建连是异步的：失败不在这里抛，而是之后由 update() 把会话置成
    // failed()（failureReason() 给原因）。调用方每帧 update() 后检查 failed()。
    static std::unique_ptr<CoopSession> host(int port);
    static std::unique_ptr<CoopSession> join(const std::string& ip, int port);

    ~CoopSession();

    // 每帧调用：把后台线程收到的消息搬到本地并推进状态机。无阻塞。
    void update();

    Role role() const { return _role; }
    Phase phase() const { return _phase; }
    bool failed() const { return _failed; }
    const std::string& failureReason() const { return _failureReason; }

    // —— 大厅 ——
    // 选角色（CharacterId 枚举值），选好后自动同步给对端。
    void pickCharacter(CharacterId ch);
    CharacterId myCharacter() const { return _myChar; }
    CharacterId remoteCharacter() const { return _remoteChar; }

    // 宣布自己准备好。双方都 ready 且都选好角色后，host 才能开局。
    void setReady();
    bool iAmReady() const { return _myReady; }
    bool remoteReady() const { return _remoteReady; }

    // —— 开局（仅 host 调用）——
    // 用双方的配置 + 敌人阵容开局。返回 false 表示条件不满足（没连上/没都 ready）。
    bool hostStartBattle(const BattleSetup& setup);

    // —— 战斗 ——
    Battle* battle() const { return _battle.get(); }
    // host=0、guest=1，同时就是 Battle 里的玩家下标。
    int myPlayerIndex() const { return _role == Role::Host ? 0 : 1; }
    bool isMyTurn() const;

    // true 表示房主已执行或访客已提交。访客等待房主回传后才能继续操作。
    bool playCard(int handIndex, int targetIndex);
    bool endTurn();
    bool actionPending() const { return _pending.type != 0; }
    bool lastActionRejected() const { return _rejected; }

    // 主动离开：发 Bye 并关闭会话。
    void leave();

private:
    explicit CoopSession(Role role);

    void onMessage(const Message& msg);
    void onHello(const Message& msg);
    void onHelloAck(const Message& msg);
    void onCharacterPick(const Message& msg);
    void onReady(const Message& msg);
    void onStartBattle(const Message& msg);
    bool submit(Message msg);
    bool applyAction(const Message& msg);
    void onAction(const Message& msg);
    void fail(const std::string& reason);
    void onBattleOver(const Message& msg);
    void onBye(const Message& msg);

    void buildBattle(const BattleSetup& setup);
    void checkBattleOver();

    // 握手刚完成：把「连上之前就已经定下来的」本地状态补发一次。
    // 大厅里房主常常在对手还没连上时就选好角色、点了准备，那时候发不出去。
    void announceMyState();

    Role _role;
    Phase _phase = Phase::Waiting;
    bool _failed = false;
    std::string _failureReason;

    std::unique_ptr<net::NetPeer> _peer;

    CharacterId _myChar = CharacterId::None;
    CharacterId _remoteChar = CharacterId::None;
    bool _myReady = false;
    bool _remoteReady = false;
    bool _helloSent = false;  // 访客只发一次 Hello，避免在等到 HelloAck 前重复发

    Message _pending;
    bool _rejected = false;
    std::chrono::steady_clock::time_point _sentAt;
    std::unique_ptr<Battle> _battle;
};

} // namespace coop
} // namespace ht
