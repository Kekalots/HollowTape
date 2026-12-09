#pragma once

#include <array>
#include <string>
#include <vector>

namespace ht {

constexpr int kMapFloorCount = 3;

struct MapFloor {
    const char* name;
    int firstRow;
    int endRow;  // 不含这一行

    bool containsRow(int row) const { return row >= firstRow && row < endRow; }
};

enum class NodeKind {
    Battle,   // 普通战斗
    Rest,     // 整备：回血或锻牌，不打架
    Elite,    // 精英战斗
    Shop,     // 集散所：用金币换指定的牌
    Boss,     // 首领：打完进下一张图；最后一张图的首领打完通关
    Event,    // 事件：一段带选项的处境，不打架
    // 换乘：打完首领进下一张图的第一个节点。回满血，然后二选一 ——
    // 取一张牌（A/S 三选一）或领一只邦布（二选一）。
    //
    // 它必须是一个真节点，而不是「打完首领自动发奖」：玩家需要亲眼看见
    // 自己「站在新一层的入口」，那张新地图才有开场的感觉。
    Passage,
};

// 一个敌人的模板。几个数字构成了它的全部行为差异：
//   attack  每回合的固定伤害（不做随机，玩家才能真的规划）
//   guard   举盾数值，0 表示这个敌人从不举盾
//   cycle   每 cycle 个回合里有 1 个回合用来举盾，1 表示每回合都攻击
//   bar     失衡条长度，0 表示按小怪处理（40 格），见 Battle.h 的 kStaggerBar*
//
// 档位是靠 bar 表达的，而不是给敌人另加一个「精英/首领」标记：
// 失衡条是目前唯一按档位变的东西，多一个字段就要多一条「档位和条长对不上」的错法。
struct FoeSpec {
    std::string name;
    int hp = 0;
    int attack = 6;
    int guard = 0;
    int cycle = 1;
    int bar = 0;
};

// 地图上的一个节点。
//
// 和上一版最大的区别是：节点不再「知道自己在一条链上的位置」，而是显式列出
// 它能通向哪几个节点（next）。整张图是一个有向无环图，分层排列 ——
// row 只表达「画在第几行」，真正的可达关系全在 next 里。
//
// 这样做的直接好处：加一条岔路不需要改任何遍历代码，只要在 next 里多写一个下标。
// 如果把可达性写成「下标 + 1」，分叉就得在每个读进度的地方特判，迟早会漏一处。
struct MapNode {
    std::string name;
    NodeKind kind = NodeKind::Battle;
    int row = 0;               // 全图行号，0 是入口，越大越深
    float x = 0.0f;            // 相对屏幕中心的横向偏移
    std::vector<int> next;     // 下一层可去的节点下标。首领节点为空
    std::vector<FoeSpec> foes; // 战斗节点的敌人队伍，非战斗节点为空
    int healAmount = 0;        // 整备节点的恢复量

    // 事件节点的内容（core/EventTable.h 里的 id）。
    // 只有 NodeKind::Event 用得上，其余留空。
    //
    // 放在最后而不是挨着 kind：这张表是用位置初始化写的，
    // 新字段插在中间会让前面二十几行的 healAmount 全部错位。
    std::string eventId;

    // 会进战斗的节点。不能写成 kind != Rest —— 商店、整备和事件都不打架，
    // 但只有前两个才该进 BattleScene，第三种（首领）也要进。
    bool isCombat() const {
        return kind == NodeKind::Battle || kind == NodeKind::Elite || kind == NodeKind::Boss;
    }
    const char* kindLabel() const;

    // 地图圆点里那个单字。整张图铺满文字会糊成一片，
    // 所以名字和敌人预告一律挪到底部状态行，圆里只留一个字。
    const char* glyph() const;

    // 地图上给玩家看的一行预告，例如「游荡以骸 ×2」或「裂口巡守 +1」。
    std::string foeSummary() const;
};

// 深潜路线是三张手工画好的分叉图，不做程序化生成。
// 那条路的工程量比整个战斗系统还大，收益却只有「每次不一样」——
// 而手工画的图能保证每一次分叉都在问一个有意义的问题。
//
// 三张图在同一个数组里，靠 row 的区间分家（见 mapFloors）。
// 下标全局唯一，所以存档里的 path 就是一串全局下标，跨图也不用换算。
const std::vector<MapNode>& mapNodes();

const std::array<MapFloor, kMapFloorCount>& mapFloors();

// 返回全图行号所属的楼层下标（从 0 开始）；行号越界时返回 -1。
int mapFloorForRow(int row);

// 全图行数，跨楼层累计。
int mapRowCount();

// 第一张图的入口节点下标。新一局出发时这几个是唯一选项。
//
// 只认第 0 层：第二、三张图的第 0 行是「换乘」节点，它们也有 row == firstRow，
// 但不是任何一局的起点。写成「所有 row == 0」会把三张图的入口混在一起。
std::vector<int> mapEntrance();

// 沿 next 能走到的最深一层。测试用它确认整张图没有断头路。
int mapDeepestNode();

// 单人流程最后那只首领的节点下标（最深一层里的首领节点）。
//
// 联机关卡直接拿它当对手阵容 —— 「双人打的还是同一只怪」。
// 不写死下标：加图、挪行、加岔路都不用改调用方。没有首领节点时返回 -1。
int finalBossNode();

}
