#pragma once

#include <string>

namespace ht {

constexpr int kPlayerTarget = -1;

// 逻辑层唯一向外说话的通道。
// 规则结算时只管往列表里塞事件，不碰任何动画、节点、时间。
enum class EventType {
    Damage,      // value > 0，target 掉血
    Block,       // value > 0 获得护盾；value < 0 护盾被消耗
    Stagger,     // 失衡层数增加
    Energy,      // 能量变化
    Draw,        // 抽牌
    Heal,
    Stunned,     // 目标被打断
    Ember,       // 烬痕累积 / 烬痕结算
    EnemyDied,
    TurnStart,
    Log,
};

struct GameEvent {
    EventType type = EventType::Log;
    int target = kPlayerTarget;   // kPlayerTarget 表示玩家，>= 0 表示敌人下标
    int value = 0;
    std::string text;
    // 这条事件属于哪个玩家（0 或 1）。单人战斗恒为 0；
    // 双人合作时用于区分「谁的护盾被打掉、谁掉血、谁抽牌」。
    // 敌人事件（target >= 0）不关心它，留默认值即可。
    int player = 0;
};

// 敌人下回合打算做什么。在回合开始时就算好，视图只负责画出来。
struct Intent {
    enum class Kind { Attack, Defend, Buff, Unknown };

    Kind kind = Kind::Unknown;
    int value = 0;
    std::string label;
    // 这次攻击打算打哪个玩家（0 或 1）。双人合作时按种子随机挑一个还活着的；
    // 单人战斗恒为 0。界面可以据此把「攻击」指向具体角色。
    int targetPlayer = 0;
};

}
