#pragma once

#include "core/Keyword.h"

namespace ht {

// 一张牌能做的「一件事」。
//
// 这里只放战斗里真正会执行的动作。以后加灼烧、充能、护盾反伤之类，
// 是往这个枚举里追加一项，而不是往 CardDef 里加一个字段 ——
// 字段式的写法每加一种玩法就要改一次结构，效果列表不用。
enum class EffectKind {
    Damage,     // 造成伤害，可分段（连击）
    Block,      // 获得护盾
    Stagger,    // 施加失衡
    Draw,       // 抽牌
    Energy,     // 获得能量

    // 调整本场战斗里「这张牌所属流派」的强度，amount 可正可负。
    // 作用对象是卡牌自己的 keyword，所以一张连击牌写的「连击 +1」
    // 不需要在效果里再指名道姓 —— 它天然就加在连击上。
    KeywordMod,

    // 无论失衡条现在剩多少，直接打满并击倒。无视阈值，
    // 是「大牌」的结算手段 —— 数值给多少由卡表决定，机制上只看当前是否还活着。
    ForceStagger,

    // 目标已经倒地时，把「无法行动」的回合数再往后推 amount 回合。
    // 没倒地时打出去不会凭空造出一次失衡（否则它就成了 ForceStagger 的上位替代）。
    ExtendStagger,

    // 把目标身上攒着的烬痕一次性结算成真伤，然后清零。
    //
    // amount 是「结算几次」而不是点数：1 是正常结算，2 就是「烬痕结算两次」，
    // 即用同一份烬痕值打两遍。做成次数而不是「倍率」，是因为屏幕上要飘两次数字 ——
    // 玩家得看得出这张牌把烬痕吃了两口，而不是莫名其妙多了一倍的伤害。
    //
    // 真伤：不走 dealDamageToEnemy，所以不吃护盾、不吃芽芽的攻击加成、不吃倒地增伤。
    EmberBurst,

    // 按目标失衡条长度的百分比推进（琉音的石头）。
    //
    // 单独一个枚举项而不是在 Stagger 上加个开关，是因为两者的规则不一样：
    // Stagger 吃关键字修正（「失衡 +2」让 10 变 12），这一项不吃 ——
    // 「固定」就是它的定义。混成一条分支，早晚会有人忘了判断而给它加成。
    //
    // amount 是百分比（25 就是 1/4）。实际点数由 staggerPctAmount 按目标条长算，
    // 所以同一个效果打在小怪和首领身上点数不同，这正是这条机制的用途。
    //
    // 剪刀和布都不用它了：它们改成「读条」（过半追加伤害）和「数场面」（回能），
    // 全卡表只剩石头还按比例推。这不是漏改 —— 一口气买「推条 + 读条」两件事
    // 的牌，在 3 费一回合的尺度上太便宜了。
    StaggerPct,

    // 自伤：扣自己的血，当费用用（照影的「扣自己 5 血」）。
    //
    // 它不走玩家受伤那条通道，所以护盾挡不住、艾丝弥的减伤也不减 ——
    // 这是一张牌的价格，不是敌人打过来的一拳。价格必须稳定，
    // 否则攒了护盾之后这张牌就白嫖了，那它就不是「用血换连击」。
    // 也因此它不会被算成「受到的伤害」：以后做「受伤时触发」的东西也吃不到它。
    SelfDamage,

    // 真伤，点数按目标自己的失衡值算：amount 是百分比，50 就是「一半」。
    //
    // 走 dealTrueDamage，所以无视护盾、不吃倒地增伤、不吃攻击加成。
    // 这不是偷懒 —— 「按失衡值取半」本身已经随进度条成长，
    // 再叠一次 1.5 倍就会让首领（120 格）一张牌被打穿：
    // 60 点 ×1.5 = 90，而首领只有 85 血。两个乘数叠在一起，牌就不成牌了。
    //
    // 倒地期间条停在满格（见 breakStagger），于是这张牌对着倒地目标读到的
    // 就是「条长的一半」，不需要为倒地窗口再写一条特判。
    DamageFromStaggerPct,

    // 护盾 = 目标当前的失衡值（连环呼叫）。同样直接读条，倒地时读到满格。
    //
    // amount 不用 —— 留着是为了和别的效果保持同一个结构。
    BlockFromTargetStagger,

    // 回能 = 场上「失衡过半」的敌人数量 + amount（布）。
    //
    // 「过半」是严格大于：20/40 不算，21 才算（见 staggerAboveHalf）。
    // 上限就是敌人数量，所以这张牌的价值取决于场面有多宽，
    // 而不是取决于玩家攒了多久 —— 它和拒绝通话（按单只的条长取值）是两条路。
    EnergyPerHalfStaggered,

    // 伤害 = 本场战斗打出过的「失衡牌」数量 × amount（迎宾踏垫）。
    //
    // 「失衡牌」按能不能造成失衡判定（见 isStaggerCard），不按关键字 ——
    // 带失衡关键字的牌里，一半以上已经不推条了（剪刀、布、连环呼叫……）。
    DamagePerStaggerCardPlayed,

    // 全体敌人的失衡值 -amount，最低到 0；已经倒地的敌人不动
    // （倒地期间条是满的，减它等于偷偷延长倒地回合）。
    //
    // 这是全卡表唯一一条会让条往回退的效果，所以它自己一条通道：
    // 走 addStagger 加负数是绝对不行的，那会把「推条」和「退条」混成同一件事。
    ReduceStagger,

    // 回复生命。走 healPlayer，所以受血量上限约束、也会飘字。
    Heal,

    // 直接给目标身上加 amount 点烬痕（无畏驰援）。
    //
    // 和「打伤害顺带留痕」不是同一条路：那条按实际掉血的 50% 折算，
    // 这一条是写死的点数，不看伤害、也不看护盾 —— 它买的就是「先点着火」。
    // 上限取目标血量上限，和烬痕条画出来的满格对齐。
    AddEmber,

    // 目标身上的烬痕 ×2（曦生）。
    //
    // 它是「把攒下的量放大」而不是「再加一点」：烬痕 12 翻倍成 24，
    // 于是它和执旌那种「稳定铺量」的牌形成一个真实的取舍 ——
    // 铺得越厚，翻倍越值，但空手翻倍什么也得不到。
    DoubleEmber,

    // 清空全体敌人身上的烬痕，不结算、不造成伤害（此愿的基础形态）。
    //
    // 它和 EmberBurst 的区别就是「算不算账」：结算把烬痕换成真伤，
    // 清空只是抹掉。做成独立一项而不是「结算 0 次」，是因为它们的界面文案、
    // 玩家的心理预期完全相反 —— 一个是收钱，一个是撕账本。
    ClearEmber,

    // 伤害 = amount + amount2 × 本场累计结算次数（永昼之炬）。
    //
    // 「结算次数」按张数记，见 Battle::emberBursts()：一张群体结算牌记 1 次，
    // 打三只不记 3 次。它是「这套牌你到底收了几口」的读数，也是这张牌的成长曲线。
    DamagePerEmberBurst,

    // 护盾 = amount + amount2 × 本场累计结算次数（长暗终焉）。同上。
    BlockPerEmberBurst,

    // 费用 = max(0, 卡面费用 - amount × 本场累计结算次数)（晦尽）。
    //
    // 它不产生任何结算动作，只在「打不打得出来」和「卡面显示几费」这两处被读 ——
    // 见 Battle::effectiveCost()。所以它在 applyEffect 里是一个空分支。
    CostPerEmberBurst,
};

// 效果生效的前提条件。
//
// 加在效果上而不是做成新的 EffectKind，是因为「若目标处于 X 状态」这种句式会反复出现：
// 失衡只是第一个，现在又多了「若目标有烬痕」。做成条件之后，
// 一张「若有烬痕则额外打 6」的牌就写成两条 Damage，不需要为每种组合再造一个枚举项。
enum class EffectCond {
    Always,           // 无条件
    TargetStunned,    // 目标正处在失衡倒地状态
    TargetHasEmber,   // 目标身上还有没结算的烬痕

    // 目标的失衡值严格超过条长的一半（20/40 不算，21/40 才算）。
    //
    // 严格而不是「≥」：石头推的是 1/4 条，两张石头正好落在 20/40 这条线上。
    // 「刚好一半」如果也算，那「两石头接剪刀」就是白送的条件，
    // 剪刀的第二刀会退化成「只要推过条就成立」—— 它就不再是一个读条的动作。
    TargetStaggerAboveHalf,

    // 手牌里没有能造成失衡的牌（送客）。
    //
    // 判的是「手牌」，不是「这张牌打出去之前的手牌」：牌在结算前就已经离手，
    // 所以送客自己不在判定范围里。它本身也不推条，于是两张送客不会互相卡住 ——
    // 真正卡住它的是猜拳把戏、呼叫转移、石头这三张还在手上的推条牌。
    HandNoStaggerCard,

    // 这张牌这一次出手里真的打死了敌人（此行，共赴前路）。
    //
    // 它是唯一一条**不能用快照**判的条件：快照是出牌前拍的，那时当然还没打死人。
    // 所以它只能由 Battle::condNow() 现读，也只挂在「不指向任何敌人」的效果上
    // （回能、抽牌）。给伤害段写这个条件会静默不生效，见 isConditionMet 的注释。
    KillThisCard,
};

// 判定条件时要看的目标状态。
//
// 用结构体而不是「每加一个条件就多一个 bool 参数」：调用方只写一次
// { foe.isStunned(), foe.ember > 0 }，以后加「若目标流血」也不用再改所有调用点。
struct CondState {
    bool targetStunned = false;
    bool targetHasEmber = false;
    bool targetStaggerAboveHalf = false;
    bool handNoStaggerCard = false;
};

inline bool isConditionMet(EffectCond cond, const CondState& state) {
    switch (cond) {
        case EffectCond::TargetStunned:        return state.targetStunned;
        case EffectCond::TargetHasEmber:       return state.targetHasEmber;
        case EffectCond::TargetStaggerAboveHalf: return state.targetStaggerAboveHalf;
        case EffectCond::HandNoStaggerCard:    return state.handNoStaggerCard;
        // 击杀条件在这里恒不成立：CondState 是出牌前拍的快照，那一刻还没有人死。
        // 它只由 Battle::condNow() 现读，挂在不指向敌人的效果上。
        // 写成「恒 false」而不是「恒 true」，是因为漏写的那张伤害牌会因此变成
        // 「永远不追加」—— 安静地少打，比安静地白送一刀好。
        case EffectCond::KillThisCard:         return false;
        case EffectCond::Always:               break;
    }
    return true;
}

// 连击次数写成这个值，表示「X」：按这张牌实际支付的能量算。
// 用在「连击 X」这类牌上 —— 付 3 点能量就是 3 段。
constexpr int kHitsFromEnergy = -1;

// 「连击 X-1」：按实付能量算，然后**老老实实减一段**，没有下限兜底。
//
// 飞光用的是它：付 X 点打 X-1 段，于是「把能量全砸进去」仍然有收益，
// 但收益率不再和分水行持平 —— 它换到了群体。
//
// 付 1 点时就是 0 段，也就是**这一下什么都没打**：能量照扣、牌照弃，
// 屏幕上只飘一个「打出 飞光」。这不是退化，是这张牌的定价 ——
// 「X-1」里的那个「-1」就是门槛，想让 1 费也打得动，去锻成「连击 X」。
// 所以这里不能像连击修正那样兜到 1 段：兜底会把「升级值不值」这件事直接抹掉。
constexpr int kHitsFromEnergyMinusOne = -2;

// 费用写成这个值，表示「X」：消耗当前全部能量，X 就是实付的数额。
// 没有它，kHitsFromEnergy 就没有变化空间 —— 固定费用的牌上「连击 X」
// 永远等于费用，那不如直接写数字。
constexpr int kCostX = -1;

struct Effect {
    EffectKind kind = EffectKind::Damage;

    // 单段数值：伤害/护盾/失衡的点数，抽牌与回能的张数。
    int amount = 0;

    // 只对 Damage 有意义：打几段。1 是普通一次，「连击 3」就是 3。
    // 取 kHitsFromEnergy 时改由实付能量决定。
    int hits = 1;

    // 生效条件。写入时省略即 Always，所以老写法 { Damage, 6 } 不受影响。
    EffectCond cond = EffectCond::Always;

    // 只对 KeywordMod 有意义：改哪个关键字的强度。None = 这张牌自己的流派。
    //
    // 「默认改自己」覆盖了绝大多数牌（照影就是一张连击牌写「连击 +1」）。
    // 留一个显式字段是为了归尘那种「我不是连击牌，但我要动连击」的牌 ——
    // 不这么写的话，它只能靠给自己挂上 Combo 关键字来借道，而挂上之后
    // 它的 40 点会连带吃段数修正和伤害加成，副作用比要的效果还大。
    Keyword keyword = Keyword::None;

    // 第二个数值：只有「随结算次数成长」的两项用它（每结算一次的增量）。
    //
    // 刻意放在结构体最末尾。Effect 到处都是聚合初始化，字段顺序就是写法本身 ——
    // 插在 amount 后面会让 { Damage, 4, 3 } 从「4 点打 3 段」悄悄变成
    // 「4 点、第二数值 3」，全表每一张连击牌都会错，而且编译器一声不响。
    // 追加在末尾，{} 初始化省略它时是 0，老写法一个字都不用改。
    int amount2 = 0;
};

// 这段伤害实际打几下。paidEnergy 是打出这张牌所付的能量。
// 战斗结算和卡面预览都用这一个函数，两处算出来的段数不会分叉。
inline int effectHits(const Effect& effect, int paidEnergy) {
    if (effect.hits == kHitsFromEnergy) {
        return paidEnergy > 0 ? paidEnergy : 0;
    }
    if (effect.hits == kHitsFromEnergyMinusOne) {
        // 严格 X-1：付 1 点就是 0 段。0 段不是「改成打一下」，
        // 它在这条通道里的含义是「这段不结算」—— 结算循环一次都不进。
        // 付 0 点打不出来（playCard 会先把 X 费牌拦住），这里只是兜住。
        return paidEnergy > 0 ? paidEnergy - 1 : 0;
    }
    return effect.hits > 0 ? effect.hits : 1;
}

}
