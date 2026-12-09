#pragma once

#include "core/CardTable.h"
#include "core/RelicTable.h"
#include "core/Rng.h"
#include "core/Types.h"

#include <cstdint>
#include <string>
#include <vector>

namespace ht {

// 失衡条的长度只由敌人的档位决定，不再按血量推。
//
// 小怪 40 / 精英 80 / 首领 120 —— 三种体型各自有一个固定的读数，
// 于是牌面上那句「失衡 12」永远对应同一个比例，不会换一只同档位的怪就变味。
// 具体数值写在 MapData 的 FoeSpec.bar 上（0 表示按小怪处理），
// 战斗规则只认 EnemyState.staggerThreshold，不关心它当初是怎么定出来的。
constexpr int kStaggerBarNormal = 40;
constexpr int kStaggerBarElite = 80;
constexpr int kStaggerBarBoss = 120;

// 一个敌人每从失衡里站起来一次，条长就折半；一条命最多折两次。
// 40 → 20 → 10，120 → 60 → 30，精英则是 80 → 40 → 20。
//
// 于是「反复把它打倒」是有复利的：第一次要攒 40 点，第三次之后只要 10 点。
// 折半而不是递减一个固定值，是因为三种档位的条长差三倍，
// 固定值对小怪太狠、对首领又几乎没感觉。
constexpr int kMaxStaggerDecays = 2;

struct EnemyState {
    std::string id;
    std::string name;
    int hp = 0;
    int maxHp = 0;
    int block = 0;

    // 失衡：累积到阈值就倒地。
    //
    // 倒地期间这里停在满格（等于 staggerThreshold），不是清零 —— 站起来那一刻才清零。
    // 这样「敌人现在有多少失衡值」在倒地窗口里读到的就是条长本身：
    // 以后按失衡值结算的牌（比如「造成失衡值一半的伤害」）不必再单独判一次状态。
    int stagger = 0;
    int staggerThreshold = kStaggerBarNormal;

    // 已经折过几次条长，上限 kMaxStaggerDecays。到顶之后条长不再变短。
    int staggerDecays = 0;

    // 还要跳过几次行动。1 = 下个敌人回合不动，2 = 连着两回合不动。
    // 用计数而不是 bool，是为了让「倒了之后再续一回合」这件事有地方落。
    int stunTurns = 0;

    bool isStunned() const { return stunTurns > 0; }

    // 烬痕：带烬痕关键字的牌造成伤害时，实际掉血量的一半记在这里。
    //
    // 它不是「再打一次伤害」的延迟伤害，而是**可以被结算的资源** ——
    // 烬爆牌把它整个吃掉换成真伤，所以攒和花是两个动作，中间隔着玩家的判断。
    // 上限取血量上限：条画到满就是「这一发能秒掉它」，跟血量条等长才好比较。
    int ember = 0;

    bool alive = true;
    Intent intent;

    // 行为模板，来自 MapData 的 FoeSpec
    int attack = 6;
    int guard = 0;
    int cycle = 1;

    // 攻击打不打全体。默认 false = 老规矩：按种子挑一个还活着的玩家。
    //
    // 双人首领关要求「两个人都挨打」，但这条不能变成所有敌人的默认行为 ——
    // 单机那三张图的所有数值都是按「一次打一个人」调出来的，一改全乱。
    // 所以它是关卡数据的一部分（addEnemy 的最后一个参数），不是战斗规则。
    bool aoe = false;
};

// 一个玩家在一场战斗里的全部私有状态。
//
// 单人时 Battle 只持有 1 个 PlayerState；双人合作时持有 2 个。
// 拆成结构体之后，「按玩家区分」的规则（出牌、护盾、能量、手牌、遗物修正、
// 流派强度）全部变成对 _players[_activePlayer] 的一次索引，规则逻辑本身不用写两份。
struct PlayerState {
    int hp = 0;
    int maxHp = 0;
    int block = 0;
    int energy = 0;

    // 每回合的手牌数和能量都是常数。以前可以由遗物直接改，
    // 现在八只邦布只做「一次性护盾 / 周期回能」这类加法，不动这两个底数。
    int energyPerTurn = 3;
    int handSize = 5;

    // 这一局全部遗物折算出的修正值。每个玩家各带自己的遗物，
    // 所以双人合作时两个玩家的 mods 可以不同。
    RelicMods mods;

    // 关键字强度修正，下标就是 Keyword 的枚举值。
    int keywordMod[static_cast<int>(Keyword::Count)] = {};

    // 云霓孤光本场叠了几层（连击流）。它不在 keywordMod 里，
    // 因为两者改的不是同一件事：keywordMod 改「打几段」，这一层改「每段多少伤害」。
    int comboRamp = 0;

    // 本场流派，构造时从牌组推断一次。运行期间不变。
    Keyword focus = Keyword::None;

    // 本场打出过的失衡牌数（迎宾踏垫的唯一参数）。跨回合累积、整场不清零。
    int staggerCardsPlayed = 0;

    // 本场累计的「结算烬痕」张数。一张牌最多记 1 次。
    int emberBursts = 0;

    std::vector<CardDef> drawPile;
    std::vector<CardDef> hand;
    std::vector<CardDef> discardPile;
};

// 一场战斗的全部状态。构造函数拿到的是「跑图层的副本」：
// 战斗里怎么折腾都不会污染外面的血量上限和卡组。
//
// 回合模型（双人合作）：
//   一轮 = 玩家 0 和玩家 1 各自出牌，各自按「结束回合」→ 两人都结束后敌人行动 → 下一轮。
//   _activePlayer 的含义从「现在轮到谁」变成「这一下是谁在动」：
//   出牌 / 结束回合时把它设成动作发起人，所以内部那条 _players[_activePlayer] 的
//   索引规则一个字都不用改。谁还没结束回合谁就能继续出牌，顺序随便。
//   _endedThisRound 记着这一轮谁已经收手了；全员收手才结算敌人并推 _turn。
//
//   单机（playerCount == 1）走的是同一套代码：一个玩家结束 → 立刻就是「全员结束」，
//   行为和旧版逐字节一致，测试不用改。
class Battle {
public:
    // 单人构造（向后兼容：现有单机流程和测试都用它）。
    Battle(int playerMaxHp, const std::vector<std::string>& deckIds,
           const RelicMods& mods, std::uint32_t seed);

    // 双人/多人构造。playerMaxHps / deckIds / mods 三个数组等长（1 或 2），
    // 逐个玩家初始化各自的牌库与流派。
    Battle(const std::vector<int>& playerMaxHps,
           const std::vector<std::vector<std::string>>& deckIds,
           const std::vector<RelicMods>& mods, std::uint32_t seed);

    // staggerThreshold：0 表示「没指定档位」，按小怪处理。
    // aoe：这只敌人攻击时是否打全体（双人首领用）。
    void addEnemy(const std::string& id, const std::string& name, int hp,
                  int attack, int guard, int cycle, int staggerThreshold = 0,
                  bool aoe = false);

    // 把指定玩家血量设成跑图层带过来的值。必须在 startBattle() 之前调用，
    // 否则会覆盖已经打起来的战斗状态。
    void setPlayerHp(int hp, int playerIndex = 0);

    void startBattle();

    // 同步结算：返回 true 时血量、护盾、手牌已经全部改完。
    // 视图拿到的是 events()，动画只是把这些事件重放一遍。
    // playerIndex = -1 表示「当前行动玩家」（单机恒等于 0，不用传）。
    // 双人时传自己的下标：谁都能出牌，但同一轮里已经结束回合的人不能再出。
    // targetIndex 对 AoE 卡和纯防御卡无效，传任意值即可（习惯传 -1）。
    bool playCard(int handIndex, int targetIndex, int playerIndex = -1);

    // 结束某个玩家的回合：标记「这一轮我收手了」。
    // 手牌先留在手上（视图把它压暗，读作「这些牌已经打不出去了」），
    // 全员都收手时才一次性进弃牌堆、结算敌人行动并推进回合；
    // 还有人没收手就直接返回，敌人不动。
    void endTurn(int playerIndex = -1);

    // 这一轮该玩家是否已经结束回合。视图用它决定「还能不能出牌」和「手牌要不要压暗」。
    bool hasEndedTurn(int playerIndex = 0) const;

    // 这一场是否已经打完。
    //
    // 注意判定口径：单人时「玩家倒下」与「全员倒下」是同一件事，
    // 双人时不一样 —— 一个人倒下战斗还在继续，另一个还得打。
    bool over() const;

    // 打赢：敌人全灭，且至少还有一个人站着。
    // 「至少一人」而不是「全员」：双人时队友阵亡、剩下那个把怪清完，
    // 这一场就算赢 —— 倒下的那个人也要看到「合作成功」，而不是被算成失败。
    bool won() const;

    // 全员倒下。双人时只要有一个人还活着就不是失败。
    bool defeated() const;

    int playerCount() const { return static_cast<int>(_players.size()); }
    int activePlayer() const { return _activePlayer; }

    int playerHp(int playerIndex = 0) const { return _players[playerIndex].hp; }
    int playerMaxHp(int playerIndex = 0) const { return _players[playerIndex].maxHp; }
    int playerBlock(int playerIndex = 0) const { return _players[playerIndex].block; }
    int energy(int playerIndex = 0) const { return _players[playerIndex].energy; }
    int energyPerTurn(int playerIndex = 0) const { return _players[playerIndex].energyPerTurn; }
    int turn() const { return _turn; }
    const RelicMods& mods(int playerIndex = 0) const { return _players[playerIndex].mods; }

    const std::vector<EnemyState>& enemies() const { return _enemies; }
    const std::vector<CardDef>& hand(int playerIndex = 0) const { return _players[playerIndex].hand; }
    int drawPileSize(int playerIndex = 0) const { return static_cast<int>(_players[playerIndex].drawPile.size()); }
    int discardPileSize(int playerIndex = 0) const { return static_cast<int>(_players[playerIndex].discardPile.size()); }

    // 本场战斗里某个关键字的强度修正（连击 +1 就是 1）。
    int keywordMod(Keyword keyword, int playerIndex = 0) const;

    // 本场战斗的流派。由牌组推断（牌组里出现最多的那个关键字）。
    Keyword focus(int playerIndex = 0) const { return _players[playerIndex].focus; }

    int comboRamp(int playerIndex = 0) const { return _players[playerIndex].comboRamp; }
    int staggerCardsPlayed(int playerIndex = 0) const { return _players[playerIndex].staggerCardsPlayed; }
    int emberBursts(int playerIndex = 0) const { return _players[playerIndex].emberBursts; }

    // 这张牌现在实际要几费。
    int effectiveCost(const CardDef& card, int playerIndex = 0) const;

    // 某个敌人「此刻」的条件快照（含当前行动玩家的手牌信息）。
    CondState condAt(int index) const;

    // 一次出手实际打成多少：加上遗物的攻击加成，再乘上「目标倒地」的增伤。
    int outgoingDamage(int rawPerHit, bool targetStunned, bool fromCombo,
                       int playerIndex = 0) const;

    // 第一个还活着的敌人下标，没有则 -1。给「不选目标」的卡当默认落点。
    int firstAliveEnemy() const;

    const std::vector<GameEvent>& events() const { return _events; }
    void clearEvents() { _events.clear(); }

private:
    void startTurn();
    void drawCards(int count);

    // 结算一条效果。paidEnergy 是这张牌实际付出的能量，「连击 X」的次数从它来。
    // cond 是这张牌打出前每个敌人的状态快照，条件判定只认它，不认结算到一半的实时状态。
    void applyEffect(const CardDef& card, const Effect& effect, int targetIndex,
                     int paidEnergy, const std::vector<CondState>& cond);

    // 「不指向任何敌人」的效果用的条件判定（回能、抽牌、护盾、回血）。
    bool condNow(EffectCond cond) const;

    // recordsEmber 表示这一击来自烬痕牌 —— 决定掉的血要不要按比例记成烬痕。
    void dealDamageToEnemy(int index, int amount, bool recordsEmber);
    void addStagger(int index, int amount);

    // 音擎「昨夜来电」：每对敌人施加一次失衡就回一次能量。
    void triggerStaggerEnergy();

    // 真伤的唯一通道：直接扣血，不经过 dealDamageToEnemy。
    void dealTrueDamage(int index, int amount, const std::string& label);

    // 梦游布：一次伤害打完，如果这一下够重，追加一段真伤。
    void applyBigHitBonus(int index, int dealt);

    // 狮耶：玩家回合结束时，随机挑一个还活着的敌人打 6 点真伤。
    void endTurnTrueDamage();

    // 把敌人身上的烬痕结算成真伤，然后清零。
    void applyEmberBurst(int index, int times);

    // 敌人回合结束时，每只敌人身上的烬痕 -kEmberDecayPerTurn（最低 0）。
    void decayEmber();

    // 失衡条打满的瞬间：条停在满格、进入倒地、给出事件。
    void breakStagger(int index);

    // 倒地结束、重新站起来：条清零，并把下一次的门槛折半（最多 kMaxStaggerDecays 次）。
    void recoverFromStagger(int index);

    void gainBlock(int amount);
    void healPlayer(int amount);
    void resolveEnemies();
    void planIntent(int index);

    // 一轮开始时给每个还活着的玩家重置能量、清盾、抽牌。
    // 单机只有一个玩家，所以它同时也是「startTurn」。
    void beginRound();

    // 敌人对某个玩家结算一次攻击：先扣盾、再算厚甲减免、最后掉血发事件。
    // 单体攻击和全体攻击共用这一条路径，免得两处数值慢慢分叉。
    void enemyHitPlayer(int playerIndex, int amount, const std::string& sourceName);

    // 双人合作时随机挑一个还活着的玩家（用共享的 _rng，保证两边确定性一致）。
    // 单人战斗恒返回 0，不消耗随机数。
    int pickRandomAlivePlayer();

    // playerIndex = -1 表示「当前行动玩家」（_activePlayer）。
    void pushEvent(EventType type, int target, int value, const std::string& text,
                   int playerIndex = -1);

    std::vector<PlayerState> _players;

    // 这一轮里已经结束回合的玩家（1 = 已收手）。全员为 1 才结算敌人。
    // 用 char 而不是 bool：vector<bool> 的代理引用会坑掉 operator[] 取地址的写法。
    std::vector<char> _endedThisRound;

    // 这一下是谁在动。不再是「轮到谁」，见类注释。
    int _activePlayer = 0;
    int _turn = 0;

    // 这一张牌里已经发生过几次结算（只用来判断「要不要给 emberBursts 记一票」）。
    int _burstsThisCard = 0;

    // 这一张牌里是否已经死过敌人（此行的击杀条件）。
    bool _killedThisCard = false;

    // 这一张牌里音擎是否已经发过奖励。
    bool _engineFiredThisCard = false;

    std::vector<EnemyState> _enemies;
    std::vector<GameEvent> _events;
    Rng _rng;
};

// 敌人头顶那行字的唯一来源：视图和测试都从这里取，避免两处各写一套判断。
std::string intentText(const EnemyState& foe);

}
