// 双人合作会话的 loopback 集成测试。
//
// 不依赖 cocos 引擎：host 和 guest 各建一个 CoopSession，走 127.0.0.1 真实 TCP
// 完成「握手 → 选角 → 双方准备 → 开局 → 轮流出牌打完整场」，最后断言：
//   1. BattleSetup 编解码往返无损；
//   2. 握手 / 选角 / ready 三段同步正确；
//   3. 开局后双方都进入 Playing；
//   4. 整个战斗过程里，host 和 guest 本地 Battle 状态逐字段一致（确定性复刻成立）。

#include "coop/CoopSession.h"

#include <chrono>
#include <cstdio>
#include <thread>

using ht::Battle;
using ht::CharacterId;
using ht::coop::BattleSetup;
using ht::coop::CoopSession;
using ht::coop::decodeBattleSetup;
using ht::coop::encodeBattleSetup;
using ht::mapNodes;
using net::Message;

static int gFailures = 0;

static void check(bool ok, const char* what) {
    if (!ok) {
        std::printf("[FAIL] %s\n", what);
        ++gFailures;
    }
}

// 交替 pump 两个会话（后台线程收包 → 状态机推进），直到条件成立或超时。
// 任何一方 failed 都立刻返回 false。
template <typename Cond>
static bool pumpUntil(CoopSession& host, CoopSession& guest, Cond cond,
                      int timeoutMs = 5000) {
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    while (std::chrono::steady_clock::now() < deadline) {
        host.update();
        guest.update();
        if (host.failed() || guest.failed()) {
            return false;
        }
        if (cond(host, guest)) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return false;
}

// 两台 Battle 是否「状态逐字段一致」。确定性复刻的关键验证。
static bool battlesEqual(const Battle& a, const Battle& b) {
    if (a.turn() != b.turn()) {
        return false;
    }
    if (a.activePlayer() != b.activePlayer()) {
        return false;
    }
    if (a.playerCount() != b.playerCount()) {
        return false;
    }
    for (int p = 0; p < a.playerCount(); ++p) {
        if (a.playerHp(p) != b.playerHp(p)) {
            return false;
        }
        if (a.playerBlock(p) != b.playerBlock(p)) {
            return false;
        }
        if (a.hasEndedTurn(p) != b.hasEndedTurn(p) ||
            a.drawPileSize(p) != b.drawPileSize(p) || a.discardPileSize(p) != b.discardPileSize(p) ||
            a.hand(p).size() != b.hand(p).size()) return false;
        for (std::size_t i = 0; i < a.hand(p).size(); ++i) {
            if (a.hand(p)[i].id != b.hand(p)[i].id) return false;
        }
        if (a.energy(p) != b.energy(p)) {
            return false;
        }
    }
    if (a.enemies().size() != b.enemies().size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.enemies().size(); ++i) {
        if (a.enemies()[i].hp != b.enemies()[i].hp) {
            return false;
        }
        if (a.enemies()[i].block != b.enemies()[i].block) {
            return false;
        }
        if (a.enemies()[i].stagger != b.enemies()[i].stagger ||
            a.enemies()[i].ember != b.enemies()[i].ember ||
            a.enemies()[i].stunTurns != b.enemies()[i].stunTurns) return false;
        if (a.enemies()[i].alive != b.enemies()[i].alive) {
            return false;
        }
    }
    return true;
}

// 不能固定睡 10ms 后比较，也不能在请求还未处理时因两端都没变就通过。
static bool synced(CoopSession& host, CoopSession& guest) {
    return pumpUntil(host, guest, [](CoopSession& h, CoopSession& g) {
        return !g.actionPending() && h.phase() == g.phase() && h.battle() && g.battle() &&
               battlesEqual(*h.battle(), *g.battle());
    });
}

static void simultaneous() {
    auto host = CoopSession::host(45679);
    host->pickCharacter(CharacterId::Ye);
    host->setReady();
    std::this_thread::sleep_for(std::chrono::milliseconds(50)); // 等监听线程启动
    auto guest = CoopSession::join("127.0.0.1", 45679);
    guest->pickCharacter(CharacterId::Liu);
    guest->setReady();
    if (!pumpUntil(*host, *guest, [](CoopSession& h, CoopSession& g) {
        return h.remoteReady() && g.remoteReady() &&
               h.phase() == CoopSession::Phase::Ready && g.phase() == h.phase();
    })) {
        check(false, "提前选人、准备后连入");
        return;
    }
    BattleSetup setup;
    setup.seed = 20261224u;
    setup.nodeIndex = 0;
    setup.hostMaxHp = 80;
    setup.guestMaxHp = 70;
    setup.hostDeck.assign(8, "quick_slash");
    setup.guestDeck.assign(8, "liu_serve");
    if (!host->hostStartBattle(setup) || !synced(*host, *guest)) {
        check(false, "并发测试开局");
        return;
    }
    auto& h = *host->battle();
    auto& g = *guest->battle();
    // 第一只敌人剩 6 HP 时，两人均未处理对方的最后一击。
    for (int i = 0; i < 9; ++i) {
        if (i == 6) {
            const int turn = h.turn();
            check(host->endTurn() && guest->endTurn(), "同时收手");
            check(!guest->endTurn() && !guest->playCard(0, 0), "等待中拦截重复操作");
            check(synced(*host, *guest) && h.turn() == turn + 1, "只推进一轮");
        }
        auto& actor = i % 2 == 0 ? *host : *guest;
        check(actor.playCard(0, 0) && synced(*host, *guest), "正常动作同步");
    }
    check(h.enemies()[0].hp == 6, "剩余 6 HP");
    const int energy = g.energy(1);
    const auto cards = g.hand(1).size();
    check(guest->playCard(0, 0) && guest->actionPending(), "提交访客请求");
    check(g.energy(1) == energy && g.hand(1).size() == cards, "确认前不扣费");
    check(host->playCard(0, 0) && synced(*host, *guest), "房主先击杀，两端一致");
    check(guest->lastActionRejected() && !g.enemies()[0].alive &&
          g.energy(1) == energy && g.hand(1).size() == cards, "拒绝过期目标，无副作用");
    check(guest->playCard(0, 1) && synced(*host, *guest) && !guest->lastActionRejected() &&
          g.energy(1) == energy - 1, "拒绝后能改选其他目标");

    check(guest->endTurn(), "发送离开前的请求");
    host->leave();
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    while (!guest->failed() && std::chrono::steady_clock::now() < deadline) {
        guest->update();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    check(guest->failed() && !guest->actionPending() &&
          guest->phase() == CoopSession::Phase::Closed, "等待时房主离开，访客退出等待");
}

int main() {
    // —— 1. BattleSetup 编解码往返 ——
    {
        BattleSetup s;
        s.seed = 12345u;
        s.nodeIndex = 3;
        s.hostMaxHp = 80;
        s.hostDeck = {"quick_slash", "quick_slash", "quick_slash", "no_trace",
                      "no_trace", "no_trace", "cloud_art", "cloud_art"};
        s.hostRelics = {"lastCall"};
        s.guestMaxHp = 70;
        s.guestDeck = {"liu_serve", "liu_serve", "liu_serve", "liu_busy",
                       "liu_busy", "liu_busy", "liu_roshambo", "liu_roshambo"};
        s.guestRelics = {"mirageCore"};

        Message m = encodeBattleSetup(s);
        BattleSetup t;
        check(decodeBattleSetup(m, &t), "BattleSetup 编解码成功");
        check(t.seed == s.seed, "seed 往返一致");
        check(t.nodeIndex == s.nodeIndex, "nodeIndex 往返一致");
        check(t.hostMaxHp == s.hostMaxHp, "hostMaxHp 往返一致");
        check(t.hostDeck == s.hostDeck, "hostDeck 往返一致");
        check(t.hostRelics == s.hostRelics, "hostRelics 往返一致");
        check(t.guestMaxHp == s.guestMaxHp, "guestMaxHp 往返一致");
        check(t.guestDeck == s.guestDeck, "guestDeck 往返一致");
        check(t.guestRelics == s.guestRelics, "guestRelics 往返一致");
    }

    // —— 2. 找一个有敌人的战斗节点，当开局阵容 ——
    int combatNode = -1;
    for (std::size_t i = 0; i < mapNodes().size(); ++i) {
        if (mapNodes()[i].isCombat() && !mapNodes()[i].foes.empty()) {
            combatNode = static_cast<int>(i);
            break;
        }
    }
    check(combatNode >= 0, "找到带敌人的战斗节点");

    // —— 3. 完整流程：握手 → 选角 → ready → 开局 → 打完 ——
    const int kPort = 45678;
    auto host = CoopSession::host(kPort);
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    auto guest = CoopSession::join("127.0.0.1", kPort);

    check(!host->failed() && !guest->failed(), "创建会话不立即失败");

    // 握手
    check(pumpUntil(*host, *guest, [](CoopSession& h, CoopSession& g) {
              return h.phase() == CoopSession::Phase::Connected &&
                     g.phase() == CoopSession::Phase::Connected;
          }),
          "握手完成，双方 Connected");
    if (host->failed()) {
        std::printf("host 失败: %s\n", host->failureReason().c_str());
    }
    if (guest->failed()) {
        std::printf("guest 失败: %s\n", guest->failureReason().c_str());
    }

    // 选角
    host->pickCharacter(CharacterId::Ye);
    guest->pickCharacter(CharacterId::Liu);
    check(pumpUntil(*host, *guest, [](CoopSession& h, CoopSession& g) {
              return h.remoteCharacter() == CharacterId::Liu &&
                     g.remoteCharacter() == CharacterId::Ye;
          }),
          "选角同步");

    // 双方准备
    host->setReady();
    guest->setReady();
    check(pumpUntil(*host, *guest, [](CoopSession& h, CoopSession& g) {
              return h.remoteReady() && g.remoteReady();
          }),
          "双方 ready 同步");

    // 开局（仅 host）
    BattleSetup setup;
    setup.seed = 20241206u;
    setup.nodeIndex = combatNode;
    setup.hostMaxHp = 80;
    setup.hostDeck = {"quick_slash", "quick_slash", "quick_slash", "no_trace",
                      "no_trace", "no_trace", "cloud_art", "cloud_art"};
    setup.hostRelics = {"lastCall"};
    setup.guestMaxHp = 70;
    setup.guestDeck = {"liu_serve", "liu_serve", "liu_serve", "liu_busy",
                       "liu_busy", "liu_busy", "liu_roshambo", "liu_roshambo"};
    setup.guestRelics = {"mirageCore"};

    check(host->hostStartBattle(setup), "host 开局成功");
    check(pumpUntil(*host, *guest, [](CoopSession& h, CoopSession& g) {
              return h.phase() == CoopSession::Phase::Playing &&
                     g.phase() == CoopSession::Phase::Playing;
          }),
          "双方进入 Playing");

    // 轮流打，直到结束或步数上限。每步之后都校验双方状态一致。
    check(host->battle() != nullptr && guest->battle() != nullptr,
          "双方都有本地 Battle");
    if (!host->battle() || !guest->battle()) return 1;
    bool consistent = true;
    for (int guard = 0; guard < 400 && !host->battle()->over(); ++guard) {
        auto& actor = host->isMyTurn() ? *host : *guest;
        actor.playCard(0, host->battle()->firstAliveEnemy());
        if (!synced(*host, *guest)) {
            consistent = false;
            break;
        }
        if (actor.isMyTurn() && (!actor.endTurn() || !synced(*host, *guest))) {
            consistent = false;
            break;
        }
    }
    check(consistent, "整场战斗双方状态逐字段一致");
    check(host->battle()->over() && guest->battle()->over(), "战斗最终结束");
    check(host->battle()->won() == guest->battle()->won(), "双方胜负一致");
    check(host->phase() == CoopSession::Phase::Over &&
              guest->phase() == CoopSession::Phase::Over,
          "双方相位都到 Over");

    // —— 4. 主动离开 ——
    guest->leave();
    check(pumpUntil(*host, *guest, [](CoopSession& h, CoopSession& g) {
              return h.phase() == CoopSession::Phase::Closed ||
                     g.phase() == CoopSession::Phase::Closed;
          }),
          "leave 后会话关闭");

    simultaneous();
    std::printf(gFailures == 0 ? "ALL PASS\n" : "%d FAILED\n", gFailures);
    return gFailures == 0 ? 0 : 1;
}
