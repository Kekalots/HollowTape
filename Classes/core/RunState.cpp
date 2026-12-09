#include "core/RunState.h"

#include "core/CardTable.h"
#include "core/CharacterTable.h"
#include "core/MapData.h"
#include "core/RelicTable.h"

#include <algorithm>

namespace ht {

namespace {

// 出发时的血量上限。三人统一 —— 角色之间的差异全在牌和音擎上，
// 血量只是一个共同的「这局能挨几下」的底。
//
// 70 → 80 是和怪物那一轮改动一起动的：敌人的血普遍翻了一倍、
// 攻击砍掉了三分之一以上，一场仗从「三回合互秒」变成了「七八回合磨」。
// 磨得久，整备节点的 +24~30 就变成了「补三分之一条命」，
// 所以底数往上抬了一格，让一条命能撑过三四场普通战。
const int kStartMaxHp = 80;

// 存档格式：
//   HT1|hp|maxHp|cleared|seed|deck                                  旧版，没有金币
//   HT2|hp|maxHp|cleared|seed|coins|deck                            加了金币
//   HT3|hp|maxHp|cleared|seed|coins|deck|relics                     加了遗物
//   HT4|hp|maxHp|seed|coins|deck|relics|at|path                     分叉图
//   HT5|hp|maxHp|seed|coins|deck|relics|at|path                     加了关底合流商店
//   HT6|hp|maxHp|seed|coins|char|deck|relics|at|path                加了角色
//   HT7|hp|maxHp|seed|coins|char|deck|relics|at|path                三张图（字段同 HT6）
// 用文本而不是 JSON，是因为它要能在记事本里一眼看懂 —— 调存档的时候会救命。
//
// 第四版不是「往末尾追加」那么简单：地图从一条线变成了一张图，原来那个
// cleared 整数在新图里根本没有对应物（第 3 个节点已经不是同一个节点了）。
// 所以 HT4 直接换掉中段，并把路径存成一个逗号分隔的下标队列。
//
// 第五版的格式和第四版一模一样，只有版本号变了。升版的原因不在字段，
// 而在下标语义：关底前面插了一层商店，原 21 号首领变成 21 号商店、首领挪到 22。
// 一个停在「已打到首领」的 HT4 档，按新图读回来会变成「刚逛完商店」，
// 于是下一次点进去还能再打一遍首领。版本号是唯一能把这两张地图区分开的东西。
//
// 旧档仍然能读 —— 但只读回来牌组、金币、遗物和血量，进度归零。
// 理由是进度无法迁移（节点编号全变了），而其余四项本来就与地图无关。
// 玩家手上那一套牌和那几件遗物不会凭空消失，只是要带着它们重走一遍新图。
//
// 第六版在 coins 和 deck 之间插了一个 char 段（0/1/2/3）。
// 它是「这局玩的是谁」，决定奖励池和商店从哪套牌里发。
// 旧档没有这一段，读回来时按牌组的流派反推 —— 通用牌组推出来是 None，
// 正好走旧路径；叶瞬光的牌组推出来是 Ye，不需要玩家重开。
// 第七版的字段和第六版一模一样，升版的原因仍然不在字段，而在下标：
// 地图从一张 11 行 25 个节点变成三张各 9 行、共 49 个节点，节点编号全变了。
//
// 为什么一定要升版：一个停在「第 3 行那家店」的 HT6 档，按新表读回来
// 会站在一个完全无关的节点上，接着走路就会走进不存在的分支。
// 这类错误不会崩，只会让玩家莫名其妙地少打一段或者多打一段 —— 最难查的那种。
//
// 旧档仍然能读：牌组、金币、遗物、血量、角色全部保留，进度归零。
// 理由和 HT4 → HT5 那次一样：进度的语义绑在地图上，地图换了它就无家可归；
// 而牌和遗物本来就是玩家攒的，不该因为改版被打回原形。
const char* kSaveTag = "HT1";
const char* kSaveTagV2 = "HT2";
const char* kSaveTagV3 = "HT3";
const char* kSaveTagV4 = "HT4";
const char* kSaveTagV5 = "HT5";
const char* kSaveTagV6 = "HT6";
const char* kSaveTagV7 = "HT7";

std::vector<std::string> split(const std::string& text, char sep) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : text) {
        if (c == sep) {
            out.push_back(cur);
            cur.clear();
        } else {
            cur.push_back(c);
        }
    }
    out.push_back(cur);
    return out;
}

bool parseInt(const std::string& text, int* out) {
    if (text.empty() || text.size() > 9) {
        return false;
    }
    int value = 0;
    for (char c : text) {
        if (c < '0' || c > '9') {
            return false;
        }
        value = value * 10 + (c - '0');
    }
    *out = value;
    return true;
}

bool parseUint(const std::string& text, std::uint32_t* out) {
    if (text.empty() || text.size() > 10) {
        return false;
    }
    std::uint32_t value = 0;
    for (char c : text) {
        if (c < '0' || c > '9') {
            return false;
        }
        value = value * 10u + static_cast<std::uint32_t>(c - '0');
    }
    *out = value;
    return true;
}

}

RunState RunState::newRun(std::uint32_t seed, CharacterId ch) {
    RunState run;
    run._maxHp = kStartMaxHp;
    run._hp = kStartMaxHp;
    run._at = -1;
    run._seed = seed;

    // 没有「第四套牌组」。
    //
    // 旧版本这里有一条通用牌组的兜底（斩击 / 招架 / 电弧横斩那 11 张），
    // 那是角色卡表还没写时的脚手架 —— 让只有一套牌的游戏能先跑起来。
    // 现在三个角色各自有牌组，它必须删掉：留着就等于「不选角色也能玩一套
    // 谁都不属于的牌」，而奖励池、专属遗物、敌人资源条三处全都查不到归属，
    // 会让「开局选谁」变成一个假选择。
    //
    // 三个角色三套牌。谁都不是的话按叶瞬光开 —— 宁可开出一个明明白白的角色，
    // 也不要一套没有主人的牌。
    if (ch != CharacterId::Liu && ch != CharacterId::Wan) {
        ch = CharacterId::Ye;
    }
    run._char = ch;

    // 起始牌组的配比：3 张普攻 + 3 张防御 + 2 张流派牌 = 8 张。
    //
    // 原来是 5 攻 + 4 防 + 2 流派 = 11 张，问题不在总张数，在**配比**：
    // 每回合抽 5 张，11 张里 9 张是填充牌，前两回合几乎摸不到流派牌，
    // 玩家会觉得「我玩的是一套白板牌，只是名字换了」。牌组越小、流派牌占比越高，
    // 角色机制才是开局第一场就成立的东西，而不是第三场才浮现的奖励。
    //
    // 8 张正好等于删牌下限（kMinDeckSize），所以在第一场战斗之前，
    // 商店的「删牌」是点不动的 —— 打一两场拿到奖励牌之后就正常了。
    //
    // 琉音：很高兴为你服务 ×3 + 号码占线 ×3 + 猜拳把戏 ×2。
    //
    // 猜拳把戏给两张，和叶瞬光给两张流云剑意是同一个理由：第一场就得摸到流派。
    // 两张各推 8 点，合计 16 —— 连小怪条（40 格）的一半都不到，
    // 所以她的第一场战斗仍然是普通的对拼：剪刀过不了半、布数不出敌人、
    // 拒绝通话的弹药为 0，机制要到第二、三场才立起来。
    if (ch == CharacterId::Liu) {
        run._deck = {
            "liu_serve", "liu_serve", "liu_serve",
            "liu_busy", "liu_busy", "liu_busy",
            "liu_roshambo", "liu_roshambo",
        };
        run._relics = { "lastCall" };
        return run;
    }

    // 挽昼：斩棘 ×3 + 坚守之誓 ×3 + 执旌 ×1 + 不灭热忱 ×1。
    //
    // 后两张一攻一收，而不是两张执旌：她的机制是「攒了要花」，
    // 只给攒牌的话第一场战斗根本花不出去，玩家会以为这张流派的牌就是普通攻击。
    // 给一张结算牌，第一回合就能走完「执旌 → 不灭热忱」这半圈，
    // 至于结算能给多少，取决于这一场攒到了几层 —— 机制的深度留给后面的奖励牌。
    if (ch == CharacterId::Wan) {
        run._deck = {
            "wan_thorn", "wan_thorn", "wan_thorn",
            "wan_oath", "wan_oath", "wan_oath",
            "wan_banner", "wan_zeal",
        };
        run._relics = { "mirageCore" };
        return run;
    }

    // 叶瞬光：快剑 ×3 + 不留行 ×3 + 流云剑意 ×2。
    // 基础牌之外只给两张连击牌 —— 足够在第一场就摸到流派，又不至于开局就成型。
    run._deck = {
        "quick_slash", "quick_slash", "quick_slash",
        "no_trace", "no_trace", "no_trace",
        "cloud_art", "cloud_art",
    };
    // 音擎随角色直接带上，不靠掉落。它不是「奖励」，是「你是谁」——
    // 开局就没有被动的话，连击流前两场战斗只是普通的单段对拼，
    // 玩家会以为这个角色的机制还没做。
    //
    // 走遗物系统而不是另开一个「角色被动」字段，是因为它需要的所有东西
    // （存进 HT6、血条下面显示、hover 出说明）遗物已经全有了。
    run._relics = { "cloudGlow" };
    return run;
}

std::vector<std::string> coopStarterDeck(CharacterId ch) {
    if (ch != CharacterId::Liu && ch != CharacterId::Wan) {
        ch = CharacterId::Ye;
    }

    // 每个角色的「两张基础件」：一张伤害 6、一张护盾 5，都是 C 级。
    // 数值一样、名字不同，所以这张小表只有 id 需要按角色分。
    const char* attack = "quick_slash";
    const char* defend = "no_trace";
    if (ch == CharacterId::Liu) {
        attack = "liu_serve";
        defend = "liu_busy";
    } else if (ch == CharacterId::Wan) {
        attack = "wan_thorn";
        defend = "wan_oath";
    }

    std::vector<std::string> deck{ attack, attack, defend, defend };

    // C 级只给这四张（攻 6 ×2、防 5 ×2），再往上一张不发。
    //
    // 上面三档各给一张：联机只有一场战斗，没有第二场、没有奖励牌，
    // 还按单人的「每种给一张」配的话，玩家打完都摸不到自己的 A 级和 S 级牌。
    // 这一关的意义本来就是「一场看完整套牌」，所以把卡池敞开给。
    //
    // 直接查卡池而不抄清单：牌子增删、品质调整，这里自动跟着变。
    const Rarity tiers[] = { Rarity::Uncommon, Rarity::Rare, Rarity::Legendary };
    for (Rarity tier : tiers) {
        for (const std::string& id : cardsOfRarity(tier, ch)) {
            deck.push_back(id);
        }
    }
    return deck;
}

RunState RunState::newCoopRun(std::uint32_t seed, CharacterId ch) {
    // 血量、遗物、角色都走单人那条路：联机换的只有牌组。
    RunState run = newRun(seed, ch);
    run._deck = coopStarterDeck(run._char);
    return run;
}

int RunState::nodeCount() const {
    return static_cast<int>(mapNodes().size());
}

void RunState::writeBackHp(int remainingHp) {
    _hp = std::max(0, std::min(remainingHp, _maxHp));
}

void RunState::heal(int amount) {
    if (amount <= 0 || !alive()) {
        return;
    }
    _hp = std::min(_maxHp, _hp + amount);
}

void RunState::addCoins(int amount) {
    if (amount <= 0) {
        return;
    }
    _coins += amount;
}

bool RunState::spendCoins(int amount) {
    if (amount <= 0 || amount > _coins) {
        return false;
    }
    _coins -= amount;
    return true;
}

void RunState::completeNode() {
    if (_at < 0) {
        return;
    }
    _path.push_back(_at);
    _at = -1;
}

std::vector<int> RunState::nextOptions() const {
    const std::vector<MapNode>& nodes = mapNodes();

    std::vector<int> out;
    if (_at >= 0) {
        // 已经踏进某一关但还没打完：除了这一关没有别的地方可去。
        if (_at < static_cast<int>(nodes.size())) {
            out.push_back(_at);
        }
        return out;
    }

    const int from = lastNode();
    if (from < 0) {
        return mapEntrance();
    }
    for (int nxt : nodes[from].next) {
        if (nxt >= 0 && nxt < static_cast<int>(nodes.size())) {
            out.push_back(nxt);
        }
    }
    return out;
}

int RunState::currentFloor() const {
    const std::vector<int> options = nextOptions();
    const int anchor = options.empty() ? lastNode() : options.front();

    // 两种兜底都不能省：界面上直接拿这个数去索引楼层数组，
    // 一个 -1 就是越界读，而它只会在「地图改坏了」的时候出现 ——
    // 那时候最该做的不是崩，是让界面还能画出来，好让人看见问题。
    if (anchor < 0 || anchor >= static_cast<int>(mapNodes().size())) {
        return 0;
    }
    const int floor = mapFloorForRow(mapNodes()[anchor].row);
    return floor < 0 ? 0 : floor;
}

bool RunState::enterNode(int index) {
    // 已经在一关里就不能进别的关 —— 那是「战斗打到一半点了地图上另一个点」
    // 这种状态，一旦允许，血量结算和金币结算就会串。
    // 但同一关放行：见头文件里的说明，那是「重打这一关」。
    if (_at >= 0 && index != _at) {
        return false;
    }
    for (int candidate : nextOptions()) {
        if (candidate == index) {
            _at = index;
            return true;
        }
    }
    return false;
}

void RunState::abandonNode() {
    // 只退游标，不碰 _path 和血量：
    // 「进过但没打完」不等于「打完了」，压进路径会让后面所有分岔判断错位。
    _at = -1;
}

bool RunState::finished() const {
    const std::vector<MapNode>& nodes = mapNodes();
    const int last = lastNode();
    if (last < 0 || last >= static_cast<int>(nodes.size())) {
        return false;
    }
    const MapNode& node = nodes[last];
    return node.kind == NodeKind::Boss && node.next.empty() &&
           mapFloors().back().containsRow(node.row);
}

bool RunState::addCard(const std::string& id) {
    if (findCard(id) == nullptr) {
        return false;
    }
    if (static_cast<int>(_deck.size()) >= kMaxDeckSize) {
        return false;
    }
    _deck.push_back(id);
    return true;
}

bool RunState::removeCard(int index) {
    if (index < 0 || index >= static_cast<int>(_deck.size())) {
        return false;
    }
    if (static_cast<int>(_deck.size()) <= kMinDeckSize) {
        return false;
    }
    _deck.erase(_deck.begin() + index);
    return true;
}

void RunState::debugReplaceDeck(std::vector<std::string> deck) {
    _deck = std::move(deck);
}

int RunState::countCard(const std::string& id) const {    const std::string base = baseCardId(id);
    int n = 0;
    for (const std::string& card : _deck) {
        if (baseCardId(card) == base) {
            ++n;
        }
    }
    return n;
}

bool RunState::hasRelic(const std::string& id) const {
    for (const std::string& have : _relics) {
        if (have == id) {
            return true;
        }
    }
    return false;
}

bool RunState::addRelic(const std::string& id) {
    const RelicDef* relic = findRelic(id);
    if (relic == nullptr || hasRelic(id)) {
        return false;
    }
    // 音擎只有主人能拿。掉落、商店、事件都已经把音擎排除了，这条是最后一道闸：
    // 以后就算有人从别的入口塞进来，也不会出现「琉音带着云霓孤光」这种局。
    // 归属认角色，而不是认当前牌组的流派 —— 牌组可以被奖励改成四不像，
    // 但「这一局玩的是谁」从开局就不会变。
    if (isEngine(*relic)) {
        const CharacterInfo* info = characterInfo(_char);
        const Keyword owner = (info != nullptr) ? info->keyword : focusOfDeck(_deck);
        if (relic->owner != owner) {
            return false;
        }
    }
    _relics.push_back(id);
    return true;
}

bool RunState::upgradeCard(int index) {
    if (!canUpgrade(index)) {
        return false;
    }
    const CardDef* up = findUpgrade(_deck[index]);
    _deck[index] = up->id;
    return true;
}

bool RunState::canUpgrade(int index) const {
    if (index < 0 || index >= static_cast<int>(_deck.size())) {
        return false;
    }
    if (isUpgradedCard(_deck[index])) {
        return false;
    }
    return findUpgrade(_deck[index]) != nullptr;
}

bool RunState::hasUpgradable() const {
    for (int i = 0; i < static_cast<int>(_deck.size()); ++i) {
        if (canUpgrade(i)) {
            return true;
        }
    }
    return false;
}

std::string RunState::serialize() const {
    std::string out = kSaveTagV7;
    out += "|" + std::to_string(_hp);
    out += "|" + std::to_string(_maxHp);
    out += "|" + std::to_string(_seed);
    out += "|" + std::to_string(_coins);
    out += "|" + std::to_string(static_cast<int>(_char));
    out += "|";
    for (std::size_t i = 0; i < _deck.size(); ++i) {
        if (i > 0) {
            out += ";";
        }
        out += _deck[i];
    }
    out += "|";
    for (std::size_t i = 0; i < _relics.size(); ++i) {
        if (i > 0) {
            out += ";";
        }
        out += _relics[i];
    }

    // _at 存成 +1：解析器只认无符号整数，为了一个可能为 -1 的字段
    // 单独写一套带符号的解析规则不划算。偏移一位，读回来减 1。
    out += "|" + std::to_string(_at + 1);

    out += "|";
    for (std::size_t i = 0; i < _path.size(); ++i) {
        if (i > 0) {
            out += ",";
        }
        out += std::to_string(_path[i]);
    }
    return out;
}

bool RunState::deserialize(const std::string& text, RunState* out) {
    if (out == nullptr) {
        return false;
    }

    const std::vector<std::string> parts = split(text, '|');

    // 七个版本一起认。缺的段各自有默认值，玩家升级前的那一局不会作废。
    const bool isV1 = (parts.size() == 6 && parts[0] == kSaveTag);
    const bool isV2 = (parts.size() == 7 && parts[0] == kSaveTagV2);
    const bool isV3 = (parts.size() == 8 && parts[0] == kSaveTagV3);
    const bool isV4 = (parts.size() == 9 && parts[0] == kSaveTagV4);
    const bool isV5 = (parts.size() == 9 && parts[0] == kSaveTagV5);
    const bool isV6 = (parts.size() == 10 && parts[0] == kSaveTagV6);
    const bool isV7 = (parts.size() == 10 && parts[0] == kSaveTagV7);
    if (!isV1 && !isV2 && !isV3 && !isV4 && !isV5 && !isV6 && !isV7) {
        return false;
    }

    // HT4 和 HT5 的字段一模一样，只有地图不同。所以分成两个开关：
    //   isPath  决定字段怎么摆（这几种都是 hp|maxHp|seed|coins|...）
    //   canKeepProgress 决定进度敢不敢用 —— 地图换过一次，旧下标就死了。
    //
    // HT6 在 coins 后面多插了一个 char，所以 deck/relics/at/path 的下标整体后移一位。
    // HT7 的字段和布局与 HT6 完全一致，只是地图换了三张，所以它 share 同一套下标。
    // 用 iChar 这一个变量把差异收住，下面读牌组和路径的代码还是同一套。
    const bool hasChar = isV6 || isV7;
    const bool isPath = isV4 || isV5 || hasChar;

    // 只有 HT5/HT6 之后才敢读进度。HT4 是同一张图少了关底商店的版本，
    // 它的下标在新图里整体错位一格，读回来会变成「刚逛完店又要打首领」。
    // HT6 正好反过来：它是 11 行那张图的最后一版，而 HT7 换成了三张 9 行的图，
    // 旧下标在新表里指向别的节点 —— 所以 HT6 的进度也必须丢掉。
    const bool canKeepProgress = isV5 || isV7;

    // 前三版的段位是 hp|maxHp|cleared|seed|coins|deck|relics，
    // 第四版把 cleared 换成了 seed 前面的位置让开，改成 hp|maxHp|seed|coins|...。
    // 用两个下标变量把差异收在一处，下面的校验和组牌就只剩一套逻辑。
    const std::size_t iHp = 1;
    const std::size_t iMaxHp = 2;
    const std::size_t iSeed = isPath ? 3u : 4u;
    const std::size_t iCoins = isPath ? 4u : 5u;
    const std::size_t iChar = 5u;   // 只有 HT6/HT7 有这一段
    const std::size_t iDeck = hasChar ? 6u : (isPath ? 5u : (isV1 ? 5u : 6u));
    const std::size_t iRelics = hasChar ? 7u : (isPath ? 6u : 7u);
    const std::size_t iAt = hasChar ? 8u : 7u;
    const std::size_t iPath = hasChar ? 9u : 8u;

    RunState run;
    int legacyCleared = 0;
    if (!parseInt(parts[iHp], &run._hp) ||
        !parseInt(parts[iMaxHp], &run._maxHp) ||
        !parseUint(parts[iSeed], &run._seed)) {
        return false;
    }
    if (isPath) {
        if (!parseInt(parts[iCoins], &run._coins)) {
            return false;
        }
    } else {
        // 旧版把进度放在第 3 段。读出来只是为了记日志，不参与状态恢复。
        if (!parseInt(parts[3], &legacyCleared)) {
            return false;
        }
        if (!isV1 && !parseInt(parts[5], &run._coins)) {
            return false;
        }
    }

    // 存档被手改坏、或者版本变动导致数值越界，一律当无效处理，
    // 让上层退回「没有存档」的状态，而不是带着非法数据跑起来。
    if (run._maxHp <= 0 || run._hp <= 0 || run._hp > run._maxHp) {
        return false;
    }
    if (run._coins < 0) {
        return false;
    }

    const std::vector<MapNode>& nodes = mapNodes();
    const int total = static_cast<int>(nodes.size());

    // 旧版的 cleared 越界检查已经没意义了（新图节点数不同），
    // 但仍然要拒掉明显被改坏的数字，免得后面拿它算种子时溢出。
    if (!isPath && (legacyCleared < 0 || legacyCleared > 999)) {
        return false;
    }

    // 角色段。0 = 旧通用牌组，1 = 叶瞬光，2 = 琉音，3 = 挽昼。
    if (hasChar) {
        int ch = 0;
        if (!parseInt(parts[iChar], &ch) ||
            ch < static_cast<int>(CharacterId::None) ||
            ch > static_cast<int>(CharacterId::Wan)) {
            return false;
        }
        run._char = static_cast<CharacterId>(ch);
    }

    for (const std::string& id : split(parts[iDeck], ';')) {
        if (id.empty() || findCard(id) == nullptr) {
            return false;
        }
        run._deck.push_back(id);
    }
    if (run._deck.empty()) {
        return false;
    }

    // 旧档没有角色段：按牌组的流派反推。
    // 通用牌组推出来是 None，正好走旧路径；叶瞬光的牌组推出来是 Ye，
    // 玩家不用为了「奖励池认得我是谁」而重开一局。
    if (!hasChar) {
        run._char = characterOfFocus(focusOfDeck(run._deck));
    }

    if (isV3 || isPath) {
        for (const std::string& id : split(parts[iRelics], ';')) {
            if (id.empty()) {
                continue;   // 一件遗物都没有时这一整段是空的
            }
            // 旧档里被删掉的遗物（回响芯、青髓灯那些）直接跳过，不报错。
            // 读档是为了让玩家接着玩，不是为了校验他手上的东西还存不存在 ——
            // 为一件已经删掉的数据把整局判死，等于给版本更新加了个删档。
            if (findRelic(id) == nullptr || run.hasRelic(id)) {
                continue;
            }
            run._relics.push_back(id);
        }
    }

    // 只有 HT5 之后才敢读进度。HT4 是同一张图少了关底商店的版本，
    // 它的下标在新图里整体错位一格，读回来会变成「刚逛完店又要打首领」。
    if (canKeepProgress) {
        int atCode = 0;
        if (!parseInt(parts[iAt], &atCode)) {
            return false;
        }
        const int pending = atCode - 1;
        if (pending < -1 || pending >= total) {
            return false;
        }

        // 路径段为空时 split 会吐出一个空串，跳过它而不是当成下标 0。
        const std::string& pathText = parts[iPath];
        if (!pathText.empty()) {
            for (const std::string& item : split(pathText, ',')) {
                int index = 0;
                if (!parseInt(item, &index) || index < 0 || index >= total) {
                    return false;
                }
                run._path.push_back(index);
            }
        }

        // 路径记录的是已完成节点，待处理节点应当能从路径末端（或入口）前往。
        if (pending >= 0 && !run.enterNode(pending)) {
            return false;
        }
    }
    // 旧档到这里 _path 为空、_at 为 -1：进度归零，家当保留。

    *out = run;
    return true;
}

}
