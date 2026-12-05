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
};

// 一场战斗的全部状态。构造函数拿到的是「跑图层的副本」：
// 战斗里怎么折腾都不会污染外面的血量上限和卡组。
class Battle {
public:
    // mods 是这一局全部遗物折算出的修正值。战斗本身不关心遗物叫什么，
    // 只认这几个整数 —— 于是「加一件遗物」永远不需要改战斗逻辑。
    Battle(int playerMaxHp, const std::vector<std::string>& deckIds,
           const RelicMods& mods, std::uint32_t seed);

    void addEnemy(const std::string& id, const std::string& name, int hp,
                  int attack, int guard, int cycle, int staggerThreshold = 0);

    // 把玩家血量设成跑图层带过来的值。必须在 startBattle() 之前调用，
    // 否则会覆盖已经打起来的战斗状态。
    void setPlayerHp(int hp);

    void startBattle();

    // 同步结算：返回 true 时血量、护盾、手牌已经全部改完。
    // 视图拿到的是 events()，动画只是把这些事件重放一遍。
    // targetIndex 对 AoE 卡和纯防御卡无效，传任意值即可（习惯传 -1）。
    bool playCard(int handIndex, int targetIndex);
    void endTurn();

    bool over() const;
    bool won() const;

    int playerHp() const { return _playerHp; }
    int playerMaxHp() const { return _playerMaxHp; }
    int playerBlock() const { return _playerBlock; }
    int energy() const { return _energy; }
    int energyPerTurn() const { return _energyPerTurn; }
    int turn() const { return _turn; }
    const RelicMods& mods() const { return _mods; }

    const std::vector<EnemyState>& enemies() const { return _enemies; }
    const std::vector<CardDef>& hand() const { return _hand; }
    int drawPileSize() const { return static_cast<int>(_drawPile.size()); }
    int discardPileSize() const { return static_cast<int>(_discardPile.size()); }

    // 本场战斗里某个关键字的强度修正（连击 +1 就是 1）。
    // 一场只有当前角色那一个关键字会非零 —— 一个角色只带一个流派。
    int keywordMod(Keyword keyword) const;

    // 本场战斗的流派。由牌组推断（牌组里出现最多的那个关键字），
    // 决定敌人身上挂哪一条资源条：失衡流派看失衡条，烬痕流派看烬痕条。
    // 战斗规则本身不按它分支 —— 结算永远按「这张牌自己的 keyword」走，
    // 它只服务于界面：一个角色只有一套玩法，敌人身上不该同时挂两条读不懂的条。
    Keyword focus() const { return _focus; }

    // 云霓孤光已经叠了几层（本场）。0 表示这件音擎不在场，或者还没打过连击牌。
    // 界面拿它显示「连击 +N」，让玩家看到自己叠到哪了 —— 一个每次出牌都变小变大的
    // 数字如果完全不外露，玩家只能靠伤害飘字反推，那是猜谜。
    int comboRamp() const { return _comboRamp; }

    // 本场打出过多少张「能造成失衡」的牌（见 isStaggerCard）。
    // 迎宾踏垫按它算伤害，所以它必须是公开的：卡面预览和选目标时的预读
    // 都要拿同一个数，否则预览会报一个打出去对不上的值。
    int staggerCardsPlayed() const { return _staggerCardsPlayed; }

    // 本场累计「结算烬痕」的次数（按张记，见 applyEmberBurst）。
    //
    // 永昼之炬、长暗终焉、晦尽三张都挂在它上面，所以必须和卡面预览共用一个数 ——
    // 谁自己再数一遍，都会出现「预览比实际少一档」的错位。
    int emberBursts() const { return _emberBursts; }

    // 这张牌现在实际要几费。
    //
    // 只有写着 CostPerEmberBurst 的牌（晦尽）会和卡面费用不同：4 费起步，
    // 本场每结算一次 -1，最低 0。战斗里出牌判定、卡面手牌数字、悬停预览
    // 全部走这一个函数 —— 三处各算一遍，迟早会出现「显示 3 却扣 4」。
    //
    // 注意它**只影响战斗内**：图鉴、牌库、奖励界面显示的永远是卡面费用，
    // 那是这张牌的定义，不是这一局的状态。
    int effectiveCost(const CardDef& card) const;

    // 某个敌人「此刻」的条件快照（含手牌信息）。
    //
    // 结算里的快照和视图预览共用这一个函数 —— 以前视图自己手拼 CondState，
    // 加一个条件就要改两处，漏一处就是「预览说追加、打出去没有」。
    CondState condAt(int index) const;

    // 一次出手实际打成多少：加上遗物的攻击加成，再乘上「目标倒地」的增伤。
    // 结算和「选目标时的伤害预览」都走这一个函数 —— 否则预览会把增伤算漏，
    // 玩家看到 ↓6 打出去却是 ↓9，会以为数值出了错。
    //
    // fromCombo 表示这一击来自连击牌，决定要不要叠加云霓孤光的层数。
    // 做成参数而不是让函数自己判断，理由和 recordsEmber 一样：同一个函数也会被
    // 非连击的伤害源调用，它们不该悄悄变得更痛。
    int outgoingDamage(int rawPerHit, bool targetStunned, bool fromCombo) const;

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
    //
    // 和 isConditionMet 分开，是因为后者吃的是出牌前的快照，而击杀这类条件
    // 只有结算到一半才知道 —— 两个时间点不能共用一份数据。
    bool condNow(EffectCond cond) const;

    // recordsEmber 表示这一击来自烬痕牌 —— 决定掉的血要不要按比例记成烬痕。
    // 做成参数而不是让函数自己去猜「当前在结算哪张牌」：同一个函数也被
    // 以后可能出现的中立伤害源调用，它们不该留痕。
    void dealDamageToEnemy(int index, int amount, bool recordsEmber);
    void addStagger(int index, int amount);

    // 音擎「昨夜来电」：每对敌人施加一次失衡就回一次能量。
    // 单独抽出来，是因为触发点有两处（普通推条、强制失衡），
    // 而「回多少」只该在一个地方说话 —— 以后音擎升级也只改这里。
    void triggerStaggerEnergy();

    // 真伤的唯一通道：直接扣血，不经过 dealDamageToEnemy。
    // 于是护盾不减、芽芽的攻击加成和倒地增伤都不参与 ——
    // 这三件事本来就是「真伤」这一个概念的三面，分成几条路径写迟早会漏掉一边。
    // label 是飘字用的短标签（「烬 -12」「狮耶 -6」）。
    void dealTrueDamage(int index, int amount, const std::string& label);

    // 梦游布：一次伤害打完，如果这一下够重，追加一段真伤。
    // dealt 是「真的掉了多少血」（护盾吃掉的不算），已经死掉的目标不判。
    // 追加的这段不再回头调用它自己，否则 30 点会变成无限加 10。
    void applyBigHitBonus(int index, int dealt);

    // 狮耶：玩家回合结束时，随机挑一个还活着的敌人打 6 点真伤。
    // 放在敌人行动之前 —— 先飘字再挨打，读起来才是「这一回合我顺手收了它」。
    void endTurnTrueDamage();

    // 把敌人身上的烬痕结算成真伤，然后清零。
    // times 是结算次数（1 或 2）；烬痕不足或目标已死时直接返回。
    void applyEmberBurst(int index, int times);

    // 敌人回合结束时，每只敌人身上的烬痕 -kEmberDecayPerTurn（最低 0）。
    // 放在 resolveEnemies 的最后一步 —— 它是「这一回合过去了」的结果，
    // 不该夹在敌人行动之间，否则玩家会看不清是哪一下抽走的。
    void decayEmber();

    // 失衡条打满的瞬间：条停在满格、进入倒地、给出事件。
    // 单独抽出来是因为「强制失衡」也要走它 —— 两条路径共用同一套倒下规则。
    void breakStagger(int index);

    // 倒地结束、重新站起来：条清零，并把下一次的门槛折半（最多 kMaxStaggerDecays 次）。
    // 单独抽出来是因为「站起来」才是衰减发生的时刻，而它只在 resolveEnemies 里出现一次。
    void recoverFromStagger(int index);

    void gainBlock(int amount);
    void healPlayer(int amount);
    void resolveEnemies();
    void planIntent(int index);
    void pushEvent(EventType type, int target, int value, const std::string& text);

    int _playerHp = 0;
    int _playerMaxHp = 0;
    int _playerBlock = 0;
    int _energy = 0;
    int _energyPerTurn = 3;
    int _handSize = 5;
    int _turn = 0;

    RelicMods _mods;

    // 关键字强度修正，下标就是 Keyword 的枚举值。
    // 用数组而不是每加一个流派就加一个字段：加新关键字只改枚举，这里不用动。
    int _keywordMod[static_cast<int>(Keyword::Count)] = {};

    // 云霓孤光本场叠了几层。它不在 _keywordMod 里，因为两者改的不是同一件事：
    // _keywordMod 改「打几段」，这一层改「每段多少伤害」。照影 +1 让 3 段变 4 段，
    // 云霓 +1 让每段 4 变 5 —— 混成一个数就没法分别做牌了。
    int _comboRamp = 0;

    // 本场流派，构造时从牌组推断一次。运行期间不变，所以不需要每帧重算。
    Keyword _focus = Keyword::None;

    // 本场打出过的失衡牌数（迎宾踏垫的唯一参数）。
    // 它跨回合累积、整场不清零 —— 「这一场你推了多少次条」就是这个数。
    int _staggerCardsPlayed = 0;

    // 本场累计的「结算烬痕」张数。一张牌最多记 1 次 ——
    // 群体结算打三只还是 1 次，双结算也还是 1 次。理由是它读起来是
    // 「我收了几口账」，不是「我打了几只」：后者会随着关卡里堆小怪而虚胖，
    // 永昼之炬那种按次数长伤害的牌就会变成「敌人越多越强」。
    int _emberBursts = 0;

    // 这一张牌里已经发生过几次结算（只用来判断「要不要给 _emberBursts 记一票」）。
    // 一张牌内部可能有 0 次（没烬痕可收）、1 次、或 AoE 的多次。
    int _burstsThisCard = 0;

    // 这一张牌里是否已经死过敌人（此行，共赴前路的击杀条件）。
    // 出牌前清零，出牌后失效 —— 它描述的是「刚才那一下」，不是任何长期状态。
    bool _killedThisCard = false;

    // 这一张牌里音擎是否已经发过奖励。
    // 音擎的判据是「重结算」，而群体结算会逐只调用 applyEmberBurst ——
    // 不拦的话一张群体牌能回 3 次能、抽 6 张，抽牌机器就是这么来的。
    bool _engineFiredThisCard = false;

    std::vector<EnemyState> _enemies;
    std::vector<CardDef> _drawPile;
    std::vector<CardDef> _hand;
    std::vector<CardDef> _discardPile;
    std::vector<GameEvent> _events;
    Rng _rng;
};

// 敌人头顶那行字的唯一来源：视图和测试都从这里取，避免两处各写一套判断。
std::string intentText(const EnemyState& foe);

}
