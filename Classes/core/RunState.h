#pragma once

#include "core/CardTable.h"

#include <cstdint>
#include <string>
#include <vector>

namespace ht {

// 跑图层的全部状态：跨场景、跨战斗持久存在的一切。
//
// 边界很硬：战斗内部的东西（手牌、能量、敌人护盾、牌库洗牌顺序）不在这里。
// 那些每场都重新生成，存了反而会成为 bug 的来源。
class RunState {
public:
    // 新局必须属于一个具体角色 —— 三个角色三套牌组，没有「第四个通用牌组」。
    // 传 None（旧签名 / 缺省）会被当成叶瞬光：宁可开出一个明明白白的角色，
    // 也不要一套没有主人的牌，否则奖励池、专属遗物、敌人资源条都查不到归属。
    static RunState newRun(std::uint32_t seed, CharacterId ch = CharacterId::None);

    // 联机合作开局。血量、遗物、角色与单人一致，只有牌组换成 coopStarterDeck()。
    //
    // 单独一个入口而不是给 newRun 加个 bool：单人那套 8 张的配比是调过的，
    // 联机要的是「一上来就能打出角色机制」的小牌组，两者的取舍理由完全不同，
    // 混在一个函数里迟早会有人顺手改一边、坏另一边。
    static RunState newCoopRun(std::uint32_t seed, CharacterId ch = CharacterId::None);

    // 这一局玩的是谁。奖励池和商店靠它决定从哪套牌里发，
    // 战斗里的资源条靠 focusOfDeck(deck) —— 两者不该互相代替。
    CharacterId character() const { return _char; }

    int hp() const { return _hp; }
    int maxHp() const { return _maxHp; }
    const std::vector<std::string>& deck() const { return _deck; }
    std::uint32_t seed() const { return _seed; }

    // 金币。它是这一局里唯一一种「不用抽牌也能变强」的资源：
    // 战斗打完立刻结算，商店里换成指定的那张牌，不需要赌三选一。
    int coins() const { return _coins; }
    void addCoins(int amount);

    // 花钱。余额不够时返回 false 且不扣钱 —— 定价判断只有这一处，
    // 视图那边不用自己再比一次大小，也就不会出现「显示买得起但点不动」。
    bool spendCoins(int amount);

    // —— 地图游标 ——
    //
    // 地图是一张分叉图，不是一条线，所以「进度」再也不能用一个整数表示了。
    // 两个字段分工明确，谁也不兼职：
    //   _path  已经走完并离开的节点序列。最后一个就是下一步的分岔起点。
    //   _at    正在处理的那一关；-1 表示站在路口，下一关还没选。
    //
    // 用 _path 一个容器同时表达「走了几步」和「现在能去哪」，
    // 就不会出现「计数器和游标各存一份、某条分支上忘记同步」的经典 bug。
    const std::vector<int>& path() const { return _path; }
    int pendingNode() const { return _at; }
    int lastNode() const { return _path.empty() ? -1 : _path.back(); }
    int stepsTaken() const { return static_cast<int>(_path.size()); }
    int nodeCount() const;

    // 地图显示的楼层下标（从 0 开始），由当前节点或下一步可达的节点决定。
    int currentFloor() const;

    // 此刻可以前往的节点。站在路口时是整层入口，进度中时是上一关的 next，
    // 已经进了一关但还没打完时只有那一关自己。
    // 返回值是全局下标，直接拿去建场景，不需要再做一次转换。
    std::vector<int> nextOptions() const;

    // 踏入某个节点。不在 nextOptions 里就拒绝 ——
    // 所有「能不能去」的判断只写在这一处，视图层不用自己再比一遍。
    //
    // 只有一种例外：再进一次「正在处理的那一关」是允许的。撤离战斗、或者在
    // 战斗中关掉游戏，场景已经销毁而 _at 还停在那一关；此时点它的意思只能是
    // 「重打这一关」，拦下来的话地图上那关还亮着却一直报「进不去」。
    bool enterNode(int index);

    // 放弃正在处理的那一关：游标退回路口，本关不进路径、也不算完成。
    // 撤离战斗走这里。血量由调用方先结算掉，这里只管游标。
    void abandonNode();

    // 标记当前节点已完成，把它压进路径。
    // 战斗胜利、整备选完、离开商店都调这一个，语义统一。
    void completeNode();

    // 完成第三层的终点首领后通关。仅到达首领门口或踏入战斗仍可存档。
    bool finished() const;
    bool alive() const { return _hp > 0; }

    void writeBackHp(int remainingHp);
    void heal(int amount);

    // 牌组上限。存在的意义不是防溢出，是防「奖励无限叠加」：
    // 12 张时每张牌的抽到率是 8%，22 张时掉到 4.5%，手牌就会变成一锅随机汤，
    // 拿到的 S 牌也刷不出来。上限逼着玩家在「加牌」和「跳过去找更想要的」之间做选择。
    static const int kMaxDeckSize = 22;

    // 牌组下限。删牌是「让核心牌更容易抽到」，但如果能删到只剩 3 张，
    // 游戏就会变成「每回合必抽到过载轰击」的单卡作弊 —— 下限值是这条线的护栏。
    static const int kMinDeckSize = 8;

    // 加一张牌进牌组。id 非法或已满时返回 false，调用方负责提示。
    bool addCard(const std::string& id);
    // 删掉第 index 张牌。越界、或者已经删到下限时返回 false。
    // 删牌和加牌一样只改这一处，商店那边不需要自己判断能不能删。
    bool removeCard(int index);

    // 调试专用：把整个牌组换成给定内容，绕过加牌上限与删牌下限。
    //
    // 只有 DebugFlags::kDebugSingleCardDeck 打开时才会被调到（见 RunContext::beginNewRun），
    // 存在的唯一目的是「开局只带一张牌，单独验这张牌的机制」。
    // 特意不放进 newRun：那样测试里每一处 newRun 都会拿到单卡牌组，
    // 删牌下限、刷牌可复现这些断言会集体失效。
    void debugReplaceDeck(std::vector<std::string> deck);

    // 牌组里这张牌有几张。奖励界面用它显示「已有 ×2」。
    // 按基础 id 统计：「斩击+」也算一张斩击，否则升过级的牌会在奖励界面
    // 显示成「牌组中没有」，玩家会以为这张牌是新的。
    int countCard(const std::string& id) const;
    int deckSize() const { return static_cast<int>(_deck.size()); }

    // 遗物。和牌组并列，是「这一局带出去的东西」的另一半：
    // 牌组是抽牌池，遗物是常驻规则。两者都不会因为换场景而重置。
    const std::vector<std::string>& relics() const { return _relics; }
    bool hasRelic(const std::string& id) const;

    // 拿一件遗物。id 非法或已经有了时返回 false ——
    // 重复的遗物没有意义，叠加起来还会让数值失控。
    bool addRelic(const std::string& id);

    // 整备点的「锻打」：把第 index 张牌换成升级形态。
    // 越界、已升级、或者这张牌压根没有升级形态时返回 false。
    bool upgradeCard(int index);
    bool canUpgrade(int index) const;

    // 牌组里还有没有能锻的牌。全是升级形态时整备界面要把「锻打」压暗，
    // 不然玩家点进去只会看到一屏点不动的牌。
    bool hasUpgradable() const;

    std::string serialize() const;
    static bool deserialize(const std::string& text, RunState* out);

private:
    int _hp = 0;
    int _maxHp = 0;
    int _at = -1;
    int _coins = 0;
    std::uint32_t _seed = 0;
    CharacterId _char = CharacterId::None;
    std::vector<int> _path;
    std::vector<std::string> _deck;
    std::vector<std::string> _relics;
};

// 联机合作的起始牌组：基础攻击（伤害 6）×2 + 基础防御（护盾 5）×2，
// 再加上该角色 B / A / S 三档的每一张各一张。
//
// 联机只有一场战斗，没有第二场、没有奖励牌，所以这里不按单人的「先给两张流派牌」
// 的克制配比来 —— 把上面三档敞开发，让玩家在一场里把整套流派都摸一遍。
// 按卡池直接查（cardsOfRarity），牌子增删或改品质时这边自动跟着变。
// 三个角色各自的基础件名字不同（快剑/不留行、很高兴为你服务/号码占线、
// 斩棘/坚守之誓），数值完全一样，所以只有 id 需要按角色分。
std::vector<std::string> coopStarterDeck(CharacterId ch);

}
