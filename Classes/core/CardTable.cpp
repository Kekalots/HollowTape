#include "core/CardTable.h"

namespace ht {

namespace {

// 「升级后费用不变」的哨兵值。用 -100 而不是 0 或 -1：
// 0 是合法费用（呼叫转移现在就是 0 费），-1 是 X 费，两个都不能拿来当哨兵。
// 和 card 面上的费用哨兵共用同一个值 —— 两者都是「这一项没写」，不该各定一个数。
constexpr int kCostSame = kCostAsIs;

// 一条记录同时描述「这张牌」和「它升级后长什么样」。
//
// 以前是 11 条基础牌 + 11 条升级牌各写一遍，同一个数值出现两次。等卡池到几十张，
// 改一个数字就要记得改两处，漏一次就是「斩击+ 比斩击弱」这种没人发现的问题。
// 现在升级形态由同一行生成：id 自动加 "+"，名字自动加 "+"，只有效果是重写的。
struct CardSeed {
    const char* id;
    const char* name;
    int cost;
    Rarity rarity;
    bool aoe;
    Keyword keyword;
    std::vector<Effect> effects;
    // 空 vector 表示这张牌没有升级形态。第三个字段是连击段数，省略即 1。
    std::vector<Effect> upgraded;

    // 后加的一个字段，放在末尾 —— 这样前面所有记录不用动，
    // 只有需要指定归属的行才多写一个值。
    CharacterId owner = CharacterId::None;

    // 升级后的费用。不写 = 和基础牌一样。
    //
    // 需要它是因为真的存在「只降费、效果一个字不动」的升级（拒绝通话 3→2，
    // 连环呼叫 3→2）。效果表表达不了费用，少这个字段就只能把这两张牌的
    // 升级做成「再叠一点数值」，那不是设计里写的东西。
    int costUp = kCostSame;
};

// 字段顺序：id, 名称, 费, 品质, 全体, 效果, 升级后的效果
const CardSeed kSeeds[] = {
    // ======== 叶瞬光 · 连击 ========
    //
    // 只有卡面写了「连击」的牌才带 keyword = Combo。快剑、扶摇势、援守、斩妄开天
    // 都是单次伤害或纯防御，一律 Keyword::None —— 「照影」加的是连击次数，
    // 一张没有连击的牌被它 +1 段会变成双倍伤害，那不是这张牌该有的反应。
    // 但它们仍然 owner = Ye：进谁的卡池，和吃不吃机制修正，是两件事。
    //
    // 费用是我按「2 费约等于 12 点单体」这条现有尺度给的，数值保留原始设定。

    // C —— 基础件。整个卡池只有这两张绿叶牌，其余全靠奖励和商店。
    { "quick_slash", "快剑", 1, Rarity::Common, false, Keyword::None,
      { { EffectKind::Damage, 6 } },
      { { EffectKind::Damage, 9 } }, CharacterId::Ye },
    { "no_trace", "不留行", 1, Rarity::Common, false, Keyword::None,
      { { EffectKind::Block, 5 } },
      { { EffectKind::Block, 8 } }, CharacterId::Ye },

    // B —— 补强。不改变打法，只让连击更容易叠起来。
    { "cloud_art", "流云剑意", 2, Rarity::Uncommon, false, Keyword::Combo,
      { { EffectKind::Damage, 4, 3 } },
      { { EffectKind::Damage, 6, 3 } }, CharacterId::Ye },
    { "soar", "扶摇势", 1, Rarity::Uncommon, false, Keyword::None,
      { { EffectKind::Block, 5 }, { EffectKind::Damage, 5 } },
      { { EffectKind::Block, 7 }, { EffectKind::Damage, 8 } }, CharacterId::Ye },
    { "ward", "援守", 2, Rarity::Uncommon, false, Keyword::None,
      { { EffectKind::Block, 14 } },
      { { EffectKind::Block, 20 } }, CharacterId::Ye },
    { "halt", "止戈", 2, Rarity::Uncommon, false, Keyword::Combo,
      { { EffectKind::Block, 8 }, { EffectKind::Damage, 1, 3 } },
      { { EffectKind::Block, 12 }, { EffectKind::Damage, 2, 3 } }, CharacterId::Ye },

    // A —— 能当核心用的牌。分水行、斩邪祟、飞光的价值都在「能量越多段数越多」，
    // 所以它们跟照影、跟每段增伤遗物是乘法关系。
    { "split_flow", "分水行", kCostX, Rarity::Rare, false, Keyword::Combo,
      { { EffectKind::Damage, 8, kHitsFromEnergy } },
      { { EffectKind::Damage, 12, kHitsFromEnergy } }, CharacterId::Ye },
    // 斩邪祟：0 费，代价换成「本场连击 -1」。
    //
    // 它现在不是伤害牌了，是一张「把连击换成当场资源」的牌：白捡 2 点能量，
    // 升级之后再抽 1 张。0 费意味着它随时能塞进一个回合的缝隙里，
    // 而 -1 是整场都在的账 —— 打得越多，后面每一张连击牌都少一段。
    //
    // 回 2 点是有意的：它换来的是一整个回合的节奏（比如多打一张 2 费的主力），
    // 而不是让当回合多出一张牌的钱。回 1 点时它更像「零钱找补」，
    // 玩家不会为它专门排顺序；回 2 点之后它才值得「先垫这张，再一口气打满」。
    { "slash_swarm", "斩邪祟", 0, Rarity::Rare, false, Keyword::None,
      { { EffectKind::KeywordMod, -1, 1, EffectCond::Always, Keyword::Combo },
        { EffectKind::Energy, 2 } },
      { { EffectKind::KeywordMod, -1, 1, EffectCond::Always, Keyword::Combo },
        { EffectKind::Energy, 2 }, { EffectKind::Draw, 1 } }, CharacterId::Ye },
    // 1 费 5 段 1 点：单段低到几乎不痛，全部价值在段数上 ——
    // 每段增伤遗物、照影的 +1 段都能吃满五次。升级加的是段数而不是单段伤害，
    // 理由同上：这张牌买的是「能被打几次修正」。
    { "flowing_cut", "斩流光", 1, Rarity::Rare, false, Keyword::Combo,
      { { EffectKind::Damage, 1, 5 } },
      { { EffectKind::Damage, 1, 6 } }, CharacterId::Ye },
    // 飞光原本是 S，压到 A。它是「群体版分水行」，强在 X 费能打满全场多段，
    // 但段数比实付能量少一段（连击 X-1），单体效率不如分水行，
    // 而且群体牌的价值取决于这一场有几个敌人 —— 放在 A 是「抽到就值得围绕它改出牌顺序」。
    // 升级把那少掉的一段还回来，于是它才真的和分水行同速。
    { "flying_light", "飞光", kCostX, Rarity::Rare, true, Keyword::Combo,
      { { EffectKind::Damage, 7, kHitsFromEnergyMinusOne } },
      { { EffectKind::Damage, 7, kHitsFromEnergy } }, CharacterId::Ye },

    // S —— 一局摸到一张就够爽。照影、斩妄开天、归尘三张。
    //
    // 照影：0 费，改用血买连击。价格从 1 点能量挪到 5 点生命之后，
    // 它变成了「任何回合都能补上那一段」的牌 —— 不再和能量抢位置，
    // 但低血量的时候要真的掂量一下还打不打。升级只减价（5 → 2），不动收益。
    { "reflect", "照影", 0, Rarity::Legendary, false, Keyword::Combo,
      { { EffectKind::SelfDamage, 5 }, { EffectKind::KeywordMod, 1 } },
      { { EffectKind::SelfDamage, 2 }, { EffectKind::KeywordMod, 1 } }, CharacterId::Ye },
    // 斩妄开天：群体 32 点，代价是本场连击 -1。它和归尘是同一个句式 ——
    // 用「以后每一张连击牌少一段」换「这一下打穿全场」。
    // 它自己的 keyword 仍然是 None：单段伤害不该跟着连击修正一起变。
    { "sky_cleave", "斩妄开天", 3, Rarity::Legendary, true, Keyword::None,
      { { EffectKind::KeywordMod, -1, 1, EffectCond::Always, Keyword::Combo },
        { EffectKind::Damage, 32 } },
      { { EffectKind::KeywordMod, -1, 1, EffectCond::Always, Keyword::Combo },
        { EffectKind::Damage, 40 } }, CharacterId::Ye },
    // 归尘的 50 点是「一次性结算」，卡面也没有「连击」两个字 —— 所以 keyword 是 None。
    // 它靠效果里的 KeywordMod -1 去动连击，改谁由 Effect.keyword 显式指定。
    // 这个区分有三个后果，全都要：
    //   ① 照影加的是段数，不会把 50 点翻成两段 100 点（单段伤害没有段数可加）；
    //   ② 云霓孤光的伤害加成不吃，也不给它叠层；
    //   ③ 它和照影共用同一个修正量，一张 +1 一张 -1 正好对消 —— 这就是你要的对称。
    //
    // 升级形态的 KeywordMod 写成 0 而不是删掉这一条：效果列表按下标对齐，
    // 删一条会让升级对比找不到对应项、什么差异都不显示。0 就是「这条代价没有了」。
    { "return_dust", "归尘", 3, Rarity::Legendary, false, Keyword::None,
      { { EffectKind::KeywordMod, -1, 1, EffectCond::Always, Keyword::Combo },
        { EffectKind::Damage, 50 } },
      { { EffectKind::KeywordMod, 0, 1, EffectCond::Always, Keyword::Combo },
        { EffectKind::Damage, 50 } }, CharacterId::Ye },

    // ======== 琉音 · 失衡 ========
    //
    // 她的循环是一句话：推条 → 把条变成资源 → 在对面倒地的那一回合把伤害打出去。
    //
    // **2026-12 这一轮重做把她的重心挪了一格：从「推得快」变成「条本身就是账本」。**
    // 以前只有石头剪刀布在读条（按 1/4 推），现在有四张牌在读它：
    //   拒绝通话 —— 按各自的失衡值打真伤
    //   连环呼叫 —— 按目标失衡值给护盾
    //   布       —— 按「场上失衡过半的敌人数」回能
    //   剪刀     —— 失衡过半就再补一刀
    // 于是「把条推到刚好过半」变成一个要精算的动作：过半分，但别推满，
    // 因为推满之后条停在满格、爬起来又清零，那笔钱要重新攒。
    //
    // **防御回来了，但换了一种形式。** 上一版她把护盾全删了，靠「推倒」当免伤；
    // 现在连环呼叫（盾 = 目标的失衡值）和拨打用户（回血）把防御接了回来 ——
    // 不是「每张牌顺手防 5」那种兜底，而是「用条换命」：条攒得越高，这一下越值钱。
    //
    // 失衡条按档位固定（小怪 40 / 精英 80 / 首领 120，见 Battle.h），
    // 同一条命里每倒一次折半，最多折两次。
    // 折半之后「固定值」那几张（猜拳 8、呼叫转移 6）会显得阔气，这是设计里认下的：
    // 第十格的条推 8 点，本来就该是「一张牌推倒一次」。

    // C —— 基础件。和叶瞬光那两张一模一样：一个打 6、一个防 5。
    // 新角色的第一场战斗要先能打，机制是第二回合才慢慢显出来的。
    { "liu_serve", "很高兴为你服务", 1, Rarity::Common, false, Keyword::None,
      { { EffectKind::Damage, 6 } },
      { { EffectKind::Damage, 9 } }, CharacterId::Liu },
    { "liu_busy", "号码占线", 1, Rarity::Common, false, Keyword::None,
      { { EffectKind::Block, 5 } },
      { { EffectKind::Block, 8 } }, CharacterId::Liu },

    // B —— 推条的骨架。这一档决定她能不能在小怪身上把条推过快半。
    //
    // 猜拳把戏 1 费打 6 推 8：单看伤害它就是一张快剑，推的 8 点算白送。
    // 这正是她整套牌的统一口径 —— 单卡伤害压到同费的下限，价值全推到条上，
    // 而条的价值靠上面那四张去兑现。所以她的牌单看都很平庸，串起来才成立。
    { "liu_roshambo", "猜拳把戏", 1, Rarity::Uncommon, false, Keyword::Stagger,
      { { EffectKind::Damage, 6 }, { EffectKind::Stagger, 8 } },
      { { EffectKind::Damage, 8 }, { EffectKind::Stagger, 12 } }, CharacterId::Liu },
    // 呼叫转移：0 费抽 1 推 6。它只替换自己、不净赚牌，所以「0 费」不是白嫖 ——
    // 它买的是「这一回合的手牌深度」，让她在推条的同时还能摸到下一张推条牌。
    // 推 6 而不是 8：0 费牌要是还推得比 1 费的猜拳多，猜拳就没人打了。
    { "liu_transfer", "呼叫转移", 0, Rarity::Uncommon, false, Keyword::Stagger,
      { { EffectKind::Draw, 1 }, { EffectKind::Stagger, 6 } },
      { { EffectKind::Draw, 2 }, { EffectKind::Stagger, 8 } }, CharacterId::Liu },
    // 拒绝通话：3 费，群体真伤 = 各自失衡值的一半。升级只降费（3→2），效果不动。
    //
    // 它是这套牌唯一一张「把条直接兑换成伤害」的牌，所以它读的是**实时**的条：
    // 对着倒地目标打，条停在满格，小怪 20 点、精英 40 点、首领 60 点。
    // 真伤（无视护盾、不吃倒地增伤）不是偷懒 —— 60 点再乘 1.5 就是 90，
    // 一张 3 费牌能把 85 血的首领直接打穿，那这张牌就不是牌了。
    //
    // 空地打它就是 0 点：条是它唯一的弹药，这一点必须直白到不用解释。
    { "liu_reject", "拒绝通话", 3, Rarity::Uncommon, true, Keyword::Stagger,
      { { EffectKind::DamageFromStaggerPct, 50 } },
      { { EffectKind::DamageFromStaggerPct, 50 } }, CharacterId::Liu, 2 },
    // 欢迎手势：1 费抽 1 防 8。她的牌量来源，同时补上一块「推不动时也能站住」的盾。
    // 抽 1 而不是抽 2：抽 2 配 0 费的呼叫转移，一回合能把整副牌过完。
    { "liu_welcome", "欢迎手势", 1, Rarity::Uncommon, false, Keyword::None,
      { { EffectKind::Draw, 1 }, { EffectKind::Block, 8 } },
      { { EffectKind::Draw, 1 }, { EffectKind::Block, 12 } }, CharacterId::Liu },

    // A —— 石头剪刀布。
    //
    // **只有石头还按比例推条。** 剪刀和布都已经改成读条 / 换资源，
    // 所以「三张都是 1 费 + 固定失衡 1/4」那句老设定现在只剩石头成立。
    // 这不是漏改：剪刀的二刀和布的回能都能在条过半之后自己滚起来，
    // 再让它们顺手推 1/4，就等于一张牌同时买两件事。
    { "liu_rock", "石头", 1, Rarity::Rare, false, Keyword::Stagger,
      { { EffectKind::Damage, 10 }, { EffectKind::StaggerPct, 25 } },
      { { EffectKind::Damage, 20 }, { EffectKind::StaggerPct, 25 } }, CharacterId::Liu },
    // 剪刀：打 7，目标失衡过半再补 7。升级两刀都变成 12。
    //
    // 它是「读条」这件事最纯粹的一张 —— 不推条、不给资源，只问一句「过半了吗」。
    // 门槛是严格超过一半（21/40 起），因为石头正好推 1/4：
    // 两张石头落在 20/40 这条线上，如果那也算过半，这把剪刀就永远成立。
    { "liu_scissors", "剪刀", 1, Rarity::Rare, false, Keyword::Stagger,
      { { EffectKind::Damage, 7 },
        { EffectKind::Damage, 7, 1, EffectCond::TargetStaggerAboveHalf } },
      { { EffectKind::Damage, 12 },
        { EffectKind::Damage, 12, 1, EffectCond::TargetStaggerAboveHalf } },
      CharacterId::Liu },
    // 布：0 费，场上有 x 个敌人失衡过半就回 x 点能量，升级后是 x+1。
    //
    // 它和拒绝通话是同一个数的两种花法：那边按**单只**的条长取伤害，
    // 这边按**有几只**过半数回能。所以她的场面处理有两条岔路 ——
    // 一只怪推得很高就拒绝通话，三只怪都过半就布。
    //
    // 0 费是刻意的：它没有推条、没有伤害，唯一的产出取决于场面，
    // 要是还收 1 费，「x = 0」的时候就等于花钱买了个空。
    { "liu_paper", "布", 0, Rarity::Rare, false, Keyword::Stagger,
      { { EffectKind::EnergyPerHalfStaggered, 0 } },
      { { EffectKind::EnergyPerHalfStaggered, 1 } }, CharacterId::Liu },
    // 连环呼叫：3 费，护盾 = 目标当前的失衡值。升级只降费（3→2）。
    //
    // 这是她唯一一张「按条换命」的防御牌。对着倒地目标打，条停在满格 ——
    // 小怪 40 盾、精英 80、首领 120，一整回合的伤害全挡下来。
    // 3 费买一个回合的完全免伤，和「推倒换一个回合」是同一个价格的两条路：
    // 一条要你先攒够条，一条要你手里正好有这张。
    { "liu_chain", "连环呼叫", 3, Rarity::Rare, false, Keyword::Stagger,
      { { EffectKind::BlockFromTargetStagger, 0 } },
      { { EffectKind::BlockFromTargetStagger, 0 } }, CharacterId::Liu, 2 },

    // S —— 三种收尾：清场、按牌数结算、把条压回去换血。
    //
    // 送客：0 费，手牌里没有能造成失衡的牌时，群体 30 点，升级 40。
    //
    // 它是「把牌打空之后的最后一刀」。判定按**能不能推条**算（见 isStaggerCard），
    // 不按关键字 —— 她一半以上的牌都挂着失衡关键字，却不推条，
    // 按关键字判的话这张牌永远打不出来。
    //
    // 条件不成立时仍然能打出去，只是 0 伤害：打不出来更糟，
    // 那种牌会一直烂在手里，玩家连「我什么时候能打它」都试不出来。
    { "liu_sendoff", "送客", 0, Rarity::Legendary, true, Keyword::Stagger,
      { { EffectKind::Damage, 30, 1, EffectCond::HandNoStaggerCard } },
      { { EffectKind::Damage, 40, 1, EffectCond::HandNoStaggerCard } }, CharacterId::Liu },
    // 迎宾踏垫：3 费，伤害 = 本场打出过的失衡牌数 × 7，升级 ×10。
    //
    // 它结算的是「这一整场你推了多少次条」，所以越往后越重，早打就是浪费。
    // 这也意味着它和送客是相反的两张：一个要你把手上的失衡牌打空，
    // 一个要你已经打空了另一批失衡牌 —— 同一副牌的两个时间点。
    { "liu_mat", "迎宾踏垫", 3, Rarity::Legendary, false, Keyword::Stagger,
      { { EffectKind::DamagePerStaggerCardPlayed, 7 } },
      { { EffectKind::DamagePerStaggerCardPlayed, 10 } }, CharacterId::Liu },
    // 拨打用户即刻停机：1 费，全体失衡 -8，回 6 血，升级回 9。
    //
    // 全卡表唯一一张让条往回退的牌，所以它必须便宜 —— 它干的是「把攒过头的条
    // 拆下来换一口气」的活：条推到 35/40 而这一回合破不掉，就压回 27，
    // 免得下回合开局一条已经过半、却没法接着用。倒地的不受影响：
    // 那时候条是满的，减它等于偷偷延长倒地。
    { "liu_hangup", "拨打用户即刻停机", 1, Rarity::Legendary, true, Keyword::Stagger,
      { { EffectKind::ReduceStagger, 8 }, { EffectKind::Heal, 6 } },
      { { EffectKind::ReduceStagger, 8 }, { EffectKind::Heal, 9 } }, CharacterId::Liu },

    // ======== 挽昼 · 烬痕 ========
    //
    // 循环一句话：铺开 → 结算 → 连锁。
    //
    // 她的牌面数字打出去只结算一半，另一半按「实际掉血的 50%」记在敌人身上，
    // 等人来收。收的方式是 EmberBurst —— 真伤、无视护盾、清空那条记录。
    // 所以她和另外两个人的差别不在「一张牌打多痛」，而在「什么时候收」：
    // 收早了浪费，收晚了敌人已经被普攻打死，烬痕跟着尸体一起消失。
    //
    // 这一版加了两条底层规则，两条都在把「什么时候收」往更硬的方向推：
    //
    //   ① 烬痕每回合消退 1 点（kEmberDecayPerTurn）。攒着不动是有成本的，
    //      「铺满全场再一次收」不再是白捡的。
    //   ② 「本场结算次数」变成她的第二条资源条：永昼之炬按次数长伤害、
    //      长暗终焉按次数长护盾、晦尽按次数降费、曦生和聚锋负责把次数喂起来。
    //      于是「收几发小的」和「攒一发大的」成了两条都能走的路，而不是一条。
    //
    // 音擎（蜃炎梦火）把「结算」变成可持续的资源：结算击杀、或单次结算够大，
    // 就回 1 点能量并抽 2 张牌 —— 抽得比原来多，但一张牌只发一次，
    // 群体结算不会变成抽牌机器。
    //
    // C —— 和另外两位一模一样的两张绿叶牌。它们**不带烬痕关键字**：
    // 快剑不是连击牌、号码占线不是失衡牌，这里也一样。后果是开局那 6 张基础牌
    // 对烬痕零贡献 —— 这是故意的，否则奖励里的烬痕牌永远只是「更好的斩棘」，
    // 而不是「换一种打法」。

    { "wan_thorn", "斩棘", 1, Rarity::Common, false, Keyword::None,
      { { EffectKind::Damage, 6 } },
      { { EffectKind::Damage, 9 } }, CharacterId::Wan },
    { "wan_oath", "坚守之誓", 1, Rarity::Common, false, Keyword::None,
      { { EffectKind::Block, 5 } },
      { { EffectKind::Block, 8 } }, CharacterId::Wan },

    // B —— 建烬痕的骨架。两张分工很硬：一张铺开、一张啃单体，都得靠结算才算完。
    //
    // 聚锋：3 只怪一屏 36 点，同时给每只挂 6 点烬痕 —— 它是「一次点火点到全场」，
    // 也是所有结算牌最想跟的一张。它同时是这套牌唯一的**群体**点火器：
    // 执旌 26 伤只喂一个目标，群战里铺不起来，所以聚锋的伤害和留痕都要够厚。
    // 10 → 12 是和怪物血量一起抬的：小怪到了 30~40 血，一张打 10 的牌
    // 在群战里等于没打，铺不开场，「攒够了再收」这条曲线就走不出来。
    // 群体牌不许它再带抽牌，那是 A 档曦生的活。
    { "wan_spear", "聚锋", 2, Rarity::Uncommon, true, Keyword::Ember,
      { { EffectKind::Damage, 12 } },
      { { EffectKind::Damage, 16 } }, CharacterId::Wan },
    // 执旌：单体主力，也是单只怪身上烬痕攒得最快的一张（26 伤 → +13）。
    // 26 是有意给的：它一发改完刚好够到音擎的 15 点门槛以下，
    // 也就是「一张好的伤害牌」而不是「一个自动触发的音擎开关」。
    { "wan_banner", "执旌", 2, Rarity::Uncommon, false, Keyword::Ember,
      { { EffectKind::Damage, 26 } },
      { { EffectKind::Damage, 34 } }, CharacterId::Wan },
    // 无畏驰援：0 费、防 4、给一个敌人 +4 烬痕。她唯一的「点火器」——
    // 手上全是结算牌、场上一个烬痕都没有的时候，这一张把循环接上。
    // 0 费意味着它可以塞进任何回合的缝隙里；代价是那 4 点盾挡不住什么，
    // 它买的是「下一张牌有东西可收」，不是命。
    { "wan_aid", "无畏驰援", 0, Rarity::Uncommon, false, Keyword::Ember,
      { { EffectKind::Block, 4 }, { EffectKind::AddEmber, 4 } },
      { { EffectKind::Block, 8 }, { EffectKind::AddEmber, 6 } }, CharacterId::Wan },
    // 不灭热忱：只结算，不再附赠护盾 —— 它从「兜底防御牌」变成了纯收账牌。
    // 升级是 0 费：花 1 费收一次账和花 0 费收一次账，是两种完全不同的节奏，
    // 后者可以在一回合里连收两发，把结算次数喂起来喂给永昼之炬和长暗终焉。
    { "wan_zeal", "不灭热忱", 1, Rarity::Uncommon, false, Keyword::Ember,
      { { EffectKind::EmberBurst, 1 } },
      { { EffectKind::EmberBurst, 1 } }, CharacterId::Wan, 0 },

    // A —— 四种把循环接下去的方式：翻倍、动态费用、按次数成长、恒定的防御。
    //
    // 曦生：把目标身上的烬痕 ×2。它是「攒得越厚越值」的放大器，
    // 和执旌的「稳定铺量」正好是一对：一个负责厚度，一个负责把厚度兑现。
    // 升级直接在翻倍之后接一次结算 —— 同一回合里翻倍再收，是这张牌最想要的节奏。
    { "wan_dawn", "曦生", 2, Rarity::Rare, false, Keyword::Ember,
      { { EffectKind::DoubleEmber } },
      { { EffectKind::DoubleEmber }, { EffectKind::EmberBurst, 1 } }, CharacterId::Wan },
    // 晦尽：4 费打 18，本场每结算一次 -1 费，最低 0。
    // 它是这套牌里唯一「越打越便宜」的牌：前两回合打不出来，第三发起就变成主力。
    // 费用只在战斗内变（见 Battle::effectiveCost / CardView 的 cost 覆盖），
    // 牌库和图鉴里它永远写着 4 —— 那是这张牌的定义，不是这一局的状态。
    { "wan_dusk", "晦尽", 4, Rarity::Rare, false, Keyword::None,
      { { EffectKind::Damage, 18 }, { EffectKind::CostPerEmberBurst, 1 } },
      { { EffectKind::Damage, 22 }, { EffectKind::CostPerEmberBurst, 1 } }, CharacterId::Wan },
    // 永昼之炬：1 费打 8，本场每结算一次 +5（升级 +8）。
    // 它把「结算次数」直接换成伤害，于是「先收几发小的」不再是浪费 ——
    // 每一发小的都在给这张牌上膛。不带结算本身，所以它不会自己喂自己。
    //
    // **它不带烬痕关键字**（和晦尽、长暗终焉同一个处理）：这张牌只读账本、
    // 不写账本。带上的话，那 8 点伤害会顺手在敌人身上攒 4 点烬痕，
    // 卡面也会多印一行「烬痕」，玩家会以为它是铺场牌 —— 而它恰恰是
    // 「攒够了才有价值」的那一头。三张读数牌都不参与攒账，规则才好讲。
    { "wan_torch", "永昼之炬", 1, Rarity::Rare, false, Keyword::None,
      { { EffectKind::DamagePerEmberBurst, 8, 1, EffectCond::Always, Keyword::None, 5 } },
      { { EffectKind::DamagePerEmberBurst, 8, 1, EffectCond::Always, Keyword::None, 8 } },
      CharacterId::Wan },
    // 长暗终焉：防 4，本场每结算一次 +4（升级 +6）。
    // 同一条曲线换了个出口 —— 它让「收账」这件事顺手把这一回合的命也买了。
    // 早期版本给过它 1 费打 8 回 1 能，那是在补能量；现在能量由音擎负责，
    // 它专心做「收得越多、站得越稳」。和上面那张一样不带关键字：
    // 护盾本来就碰不到烬痕，挂个关键字只是让数据表说了句假话。
    { "wan_night", "长暗终焉", 1, Rarity::Rare, false, Keyword::None,
      { { EffectKind::BlockPerEmberBurst, 4, 1, EffectCond::Always, Keyword::None, 4 } },
      { { EffectKind::BlockPerEmberBurst, 4, 1, EffectCond::Always, Keyword::None, 6 } },
      CharacterId::Wan },

    // S —— 三种「收」的方式：够广、够狠、够能续。
    //
    // 筑万众之梦：群体打 5，再把**全场**的账一起收掉。
    // aoe 这个标志必须为 true，它同时管伤害和结算两条：
    //   伤害走 card.aoe 扫全场，结算也走 card.aoe 逐只各算各的。
    // 漏掉它的话，这张牌会退化成「单体打 5 + 单体结算」，而卡面一个字都不会变 ——
    // 玩家看到的是一张 S 牌打得比 B 牌还轻，却不知道为什么。
    //
    // **它不带烬痕关键字**：那 5 点只掉血、不留痕，牌上的「结算烬痕」收的是
    // 打之前场上已经攒下的账。带关键字就变成「打一点、留一点、再收掉」，
    // 自己喂自己，而卡面只字未提。
    // 顺序仍然是先伤害后结算（和琉音「先伤害后推条」同一条规矩）：预览先说刀、
    // 再说收，玩家读到的顺序和真正结算的顺序一致。
    { "wan_dream", "筑万众之梦", 3, Rarity::Legendary, true, Keyword::None,
      { { EffectKind::Damage, 5 }, { EffectKind::EmberBurst, 1 } },
      { { EffectKind::Damage, 5 }, { EffectKind::EmberBurst, 1 } }, CharacterId::Wan, 2 },
    // 此行，共赴前路：1 费打 15，打死了就回 1 能抽 1（升级抽 2）。
    // 它是这套牌里唯一的「收割奖励」：补一刀收尾，收益直接变成
    // 下一张牌的钱和牌。不击杀就是一张 1 费 15 的普通牌 —— 门槛写得很硬。
    // 纯伤害牌，不带烬痕关键字：它不铺场、不收账，只负责把最后那点血打完。
    { "wan_together", "此行，共赴前路", 1, Rarity::Legendary, false, Keyword::None,
      { { EffectKind::Damage, 15 },
        { EffectKind::Energy, 1, 1, EffectCond::KillThisCard },
        { EffectKind::Draw, 1, 1, EffectCond::KillThisCard } },
      { { EffectKind::Damage, 20 },
        { EffectKind::Energy, 1, 1, EffectCond::KillThisCard },
        { EffectKind::Draw, 2, 1, EffectCond::KillThisCard } }, CharacterId::Wan },
    // 此愿，重塑万象：清空全场烬痕，再群体打 30 —— 注意是**清空**不是结算，
    // 那一笔账被撕掉，不换成伤害。升级反过来：先结算（每只各按自己的烬痕算真伤），
    // 再打 30。同一张牌的两级把「撕账本」和「收账本」摆在一起，让玩家自己选。
    //
    // **它不带烬痕关键字**：30 点是纯伤害，账先清/先收完再打，
    // 两者是分开的两件事，不存在「伤害又攒回一笔」这种叠加。
    { "wan_wish", "此愿，重塑万象", 3, Rarity::Legendary, true, Keyword::None,
      { { EffectKind::ClearEmber }, { EffectKind::Damage, 30 } },
      { { EffectKind::EmberBurst, 1 }, { EffectKind::Damage, 30 } }, CharacterId::Wan },

    // ---- 流派探针 ----
    // 只用来验证机制能不能跑通，不是正式卡牌。它们没有升级形态、owner 是 None，
    // 而 cardsOfRarity / allCardIds 已经把 owner=None 整段排除 ——
    // 所以它们进不了任何一局的起手、奖励、商店，只是测试的载体。
    //
    // 之所以不干脆删掉：机制（段数修正、失衡阈值、烬痕结算）是跨角色的规则，
    // 用角色牌去测会把「规则坏了」和「这张牌改了」混成同一个红叉。
    //
    // 「造成 4 点伤害，连击 2」= 打两段 4 点。若本场连击被改成 +1，就是三段。
    { "combo_probe", "连击·试作", 2, Rarity::Common, false, Keyword::Combo,
      { { EffectKind::Damage, 4, 2 } },
      {} },

    // 「造成 3 点伤害，连击 X」：吃掉当前全部能量，付几点就打几段。
    // 起手 3 能量 → 3 段共 9 点，打完能量归零；1 能量 → 只打 1 段。
    // 能量为 0 时这张牌打不出去（费用段直接拒绝，不是打一段 0 伤）。
    { "combo_x_probe", "连击·X 试作", kCostX, Rarity::Common, false, Keyword::Combo,
      { { EffectKind::Damage, 3, kHitsFromEnergy } },
      {} },

    // ---- 流派关键字修正探针 ----
    // 「本场战斗内所有连击牌的连击次数 +1」。费用 0，不造成伤害，
    // 打完立刻生效，作用在这张牌自己的 keyword（连击）上。
    { "combo_up",    "共振·试作", 0, Rarity::Common, false, Keyword::Combo,
      { { EffectKind::KeywordMod, 1 } },
      {} },

    // 反向的：连击 -1，用来验证段数下限。
    { "combo_down",  "衰减·试作", 0, Rarity::Common, false, Keyword::Combo,
      { { EffectKind::KeywordMod, -1 } },
      {} },

    // ---- 失衡流派探针 ----
    //
    // 同样是临时的，不进奖励池（带 keyword 的牌一律不发）。
    // 五张分别对应失衡流派的五种能力，任何一条断掉都能立刻定位。
    //
    // ① 普通推条
    { "stagger_probe", "失衡·试作", 1, Rarity::Common, false, Keyword::Stagger,
      { { EffectKind::Stagger, 5 } },
      {} },

    // ② 强制打满：不看现在攒了多少，直接倒地
    { "stagger_break_probe", "破势·试作", 2, Rarity::Common, false, Keyword::Stagger,
      { { EffectKind::ForceStagger } },
      {} },

    // ③ 收割：基础 10 点；目标倒地时再多打 6 点。
    //    叠在「倒地受伤 +50%」之上，所以对它打出来是 10×1.5 + 6×1.5 = 24。
    { "stagger_execute_probe", "断罪·试作", 1, Rarity::Common, false, Keyword::Stagger,
      { { EffectKind::Damage, 10 },
        { EffectKind::Damage, 6, 1, EffectCond::TargetStunned } },
      {} },

    // ④ 续控：目标已经倒地时，把「无法行动」再推一回合
    { "stagger_extend_probe", "续控·试作", 1, Rarity::Common, false, Keyword::Stagger,
      { { EffectKind::ExtendStagger, 1 } },
      {} },

    // ⑤ 关键字修正：本场所有失衡牌每次多推 1 点
    { "stagger_up_probe", "共振·试作", 0, Rarity::Common, false, Keyword::Stagger,
      { { EffectKind::KeywordMod, 1 } },
      {} },

    // ---- 烬痕流派探针 ----
    //
    // 同样是临时的，不进奖励池。四张覆盖烬痕的完整循环：攒 → 结算 → 双结算 → 有条件追加。

    // ① 攒：10 点伤害，按实际掉血记 5 点烬痕
    { "ember_probe", "烬割·试作", 1, Rarity::Common, false, Keyword::Ember,
      { { EffectKind::Damage, 10 } },
      {} },

    // ② 结算：把攒下的烬痕一次换成真伤（无视护盾）
    { "ember_burst_probe", "烬爆·试作", 1, Rarity::Common, false, Keyword::Ember,
      { { EffectKind::EmberBurst, 1 } },
      {} },

    // ③ 双结算：同一份烬痕算两遍。注意它不消耗两次资源 —— 只吃一份
    { "ember_burst2_probe", "烬爆·双·试作", 2, Rarity::Common, false, Keyword::Ember,
      { { EffectKind::EmberBurst, 2 } },
      {} },

    // ④ 有条件追加：目标身上已经有烬痕时，多打一刀。
    //    条件是按「这张牌打出去之前」判定的（见 Battle::playCard 的快照），
    //    否则第一段伤害自己就会造出烬痕，让第二段恒成立。
    { "ember_bonus_probe", "追烬·试作", 1, Rarity::Common, false, Keyword::Ember,
      { { EffectKind::Damage, 6 },
        { EffectKind::Damage, 6, 1, EffectCond::TargetHasEmber } },
      {} },
};

// 升级形态的数值原则：
//   1）数值型升级统一 +50%（9 / 8 / 18 / 27 ...），玩家不用背表，
//      看到「+」就知道大概强了一半。
//   2）有两张牌刻意不给 +50%，因为它们升级的意义不是「更大」而是「换一种用法」：
//        · 电弧横斩 5 伤 6 失衡 —— 失衡从「两张凑满」变成「一张半」，
//          配一张普通电弧就能击晕，出牌顺序的空间突然打开了。
//        · 紧急装填 抽 3 回 1 —— 升级加的是牌量不是能量。再回 1 能就等于
//          每回合白送一费，两张装填能把一局的经济直接玩崩。

std::vector<CardDef> buildTable() {
    const int seedCount = static_cast<int>(sizeof(kSeeds) / sizeof(kSeeds[0]));
    std::vector<CardDef> out;
    out.reserve(static_cast<std::size_t>(seedCount) * 2);

    for (int i = 0; i < seedCount; ++i) {
        const CardSeed& s = kSeeds[i];

        CardDef base;
        base.id = s.id;
        base.name = s.name;
        base.cost = s.cost;
        base.rarity = s.rarity;
        base.aoe = s.aoe;
        base.keyword = s.keyword;
        base.owner = s.owner;
        base.effects = s.effects;
        out.push_back(base);

        if (s.upgraded.empty()) {
            continue;
        }
        CardDef up = base;
        up.id = std::string(s.id) + "+";
        up.name = std::string(s.name) + "+";
        up.effects = s.upgraded;
        if (s.costUp != kCostSame) {
            up.cost = s.costUp;
        }
        up.upgraded = true;
        up.baseId = s.id;
        out.push_back(up);
    }
    return out;
}

// 只构造一次。构造完之后容器不再变动，所以 findCard 返回的指针一直有效 ——
// Battle 里存的是 CardDef 的副本，视图里拿的是指针，两边都安全。
const std::vector<CardDef>& table() {
    static const std::vector<CardDef> built = buildTable();
    return built;
}

}

const std::vector<CardDef>& cardTable() {
    return table();
}

const CardDef* findCard(const std::string& id) {
    for (const CardDef& card : table()) {
        if (card.id == id) {
            return &card;
        }
    }
    return nullptr;
}

bool isUpgradedCard(const std::string& id) {
    const CardDef* card = findCard(id);
    return card != nullptr && card->upgraded;
}

std::string baseCardId(const std::string& id) {
    if (!id.empty() && id.back() == '+') {
        return id.substr(0, id.size() - 1);
    }
    return id;
}

const CardDef* findUpgrade(const std::string& id) {
    const std::string base = baseCardId(id);
    for (const CardDef& card : table()) {
        if (card.upgraded && card.baseId == base) {
            return &card;
        }
    }
    return nullptr;
}

const Effect* effectOf(const CardDef& card, EffectKind kind) {
    for (const Effect& e : card.effects) {
        if (e.kind == kind) {
            return &e;
        }
    }
    return nullptr;
}

bool needsTarget(const CardDef& card) {
    if (card.aoe) {
        return false;
    }
    // 只要有一个效果必须落在具体某个敌人身上，这张牌就要选目标。
    // 以前是逐个字段判断（damage > 0 || stagger > 0），
    // 现在多一种作用到敌人的效果，这里会自动跟着成立。
    for (const Effect& e : card.effects) {
        if (e.kind == EffectKind::Damage || e.kind == EffectKind::Stagger ||
            e.kind == EffectKind::ForceStagger ||
            e.kind == EffectKind::ExtendStagger || e.kind == EffectKind::StaggerPct ||
            // 结算也必须选目标。漏了它的话，一张「结算 + 防御」的牌会被判成
            // 不需要目标，视图传 -1 进结算，而 EmberBurst 只认具体某个敌人 ——
            // 于是牌打出去了、烬痕一点没动，看起来像机制坏了。
            e.kind == EffectKind::EmberBurst ||
            // 三条「作用在某个敌人身上」的烬痕改动同理：不连上目标就动不了那一个数。
            e.kind == EffectKind::AddEmber ||
            e.kind == EffectKind::DoubleEmber ||
            e.kind == EffectKind::DamagePerEmberBurst ||
            // 两条「按目标失衡值取值」的效果同理：连不上目标就取不到那个数。
            e.kind == EffectKind::BlockFromTargetStagger ||
            e.kind == EffectKind::DamagePerStaggerCardPlayed) {
            return true;
        }
    }
    return false;
}

bool isStaggerCard(const CardDef& card) {
    for (const Effect& e : card.effects) {
        // 只认「让条往前走」的三条通道。ReduceStagger 是往回退的，不算 ——
        // 拨打用户即刻停机不是失衡牌，它只是和条有关而已。
        if (e.kind == EffectKind::Stagger || e.kind == EffectKind::StaggerPct ||
            e.kind == EffectKind::ForceStagger) {
            return true;
        }
    }
    return false;
}

const char* rarityLetter(Rarity rarity) {
    switch (rarity) {
        case Rarity::Common:    return "C";
        case Rarity::Uncommon:  return "B";
        case Rarity::Rare:      return "A";
        case Rarity::Legendary: return "S";
    }
    return "C";
}

const char* rarityName(Rarity rarity) {
    switch (rarity) {
        case Rarity::Common:    return "常见";
        case Rarity::Uncommon:  return "优良";
        case Rarity::Rare:      return "稀有";
        case Rarity::Legendary: return "传说";
    }
    return "常见";
}

namespace {

// 这张牌在不在 owner 的卡池里。
//
// 只有三个角色有卡池。owner = None 的牌一律不进池 —— 那张位置上现在只剩
// 流派探针（连击·试作、烬爆·双·试作……），它们是验证机制的脚手架，
// 不是任何一局能抽到的东西。
//
// 这条判断以前写成「owner=None 且关键字为空才收」，因为那时候表里真有一批
// 谁都不属于的通用牌要当作「第四套牌组」。那套牌组删掉之后，这个位置
// 继续留着等于给未来的调试牌开了一扇「会被抽进奖励」的门。
bool inPool(const CardDef& card, CharacterId owner) {
    if (owner == CharacterId::None || card.owner != owner) {
        return false;
    }
    return true;
}

}

const char* characterName(CharacterId ch) {
    switch (ch) {
        case CharacterId::Ye:  return "叶瞬光";
        case CharacterId::Liu: return "琉音";
        case CharacterId::Wan: return "挽昼";
        case CharacterId::None: break;
    }
    return "";
}

CharacterId characterOfFocus(Keyword focus) {
    switch (focus) {
        case Keyword::Combo:   return CharacterId::Ye;
        case Keyword::Stagger: return CharacterId::Liu;
        case Keyword::Ember:   return CharacterId::Wan;
        case Keyword::None:
        case Keyword::Count:   break;
    }
    return CharacterId::None;
}

std::vector<std::string> cardsOfRarity(Rarity rarity, CharacterId owner) {
    std::vector<std::string> out;
    for (const CardDef& card : table()) {
        // 升级形态不进奖励池：奖励只发基础牌，强化的路子只有整备点的「锻打」。
        // 漏掉这个判断，玩家就能在普通战里抽到「斩击+」，升级系统当场失去意义。
        if (card.upgraded) {
            continue;
        }
        if (!inPool(card, owner)) {
            continue;
        }
        if (card.rarity == rarity) {
            out.push_back(card.id);
        }
    }
    return out;
}

std::vector<std::string> allCardIds(CharacterId owner) {
    std::vector<std::string> out;
    for (const CardDef& card : table()) {
        if (card.upgraded || !inPool(card, owner)) {
            continue;
        }
        out.push_back(card.id);
    }
    return out;
}

Keyword focusOfDeck(const std::vector<std::string>& deckIds) {
    int tally[static_cast<int>(Keyword::Count)] = {};
    for (const std::string& id : deckIds) {
        const CardDef* card = findCard(id);
        // 通用牌不投票。否则一副「20 张烬痕牌 + 2 张斩击」会因为斩击也算一票
        // 而离正确答案更远 —— 虽然不至于翻盘，但这条规则本身要说得干净。
        if (card == nullptr || card->keyword == Keyword::None) {
            continue;
        }
        ++tally[static_cast<int>(card->keyword)];
    }

    // 平票取枚举序靠前的。正常牌组不会平票（同流派几十张，别的 0 张），
    // 只有测试里凑出来的两流派牌组会，那时取哪个都不影响验证。
    int best = 0;
    Keyword bestKeyword = Keyword::None;
    for (int slot = 1; slot < static_cast<int>(Keyword::Count); ++slot) {
        if (tally[slot] > best) {
            best = tally[slot];
            bestKeyword = static_cast<Keyword>(slot);
        }
    }
    return bestKeyword;
}

}
