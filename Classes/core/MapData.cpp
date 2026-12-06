#include "core/MapData.h"

#include "core/Battle.h"
#include "core/DebugFlags.h"

#include <algorithm>
#include <cstddef>

namespace ht {

namespace {

constexpr std::array<MapFloor, kMapFloorCount> kFloors = {{
    { "外围潜航", 0, 4 },
    { "沉降回廊", 4, 8 },
    { "以骸巢域", 8, 11 },
}};

// 字段顺序：name, kind, row, x, next, foes, healAmount
//
// 画这张图时守三条规矩：
//
//   1) 每一处分叉都要问一个真问题。不是「左边 8 点伤害、右边 9 点伤害」那种
//      换个皮的选择，而是「要不要为了一件遗物把血拼掉」——两个答案的代价不同类。
//   2) 分叉的后果要能结算。打完精英掉钱掉牌，紧接着就有一个商店能花，
//      玩家才会记住「刚才那个选择是对的」，而不是把两件事当成巧合。
//   3) 越深处，分叉越少。前面让你选，后面逼你带着选择的结果去承担。
//
// 几处关键设计：
//
//   row1 → row2  左边整备、中间普通战、右边精英。第一次真取舍：血够不够。
//   row2 精英 → row3 只有商店和战斗两条路，精英的钱当场就能花掉。
//   row4         左精英、中整备、右普通战。第二次取舍，这次玩家已经知道自己牌组的短板。
//   row7         左普通战、中泉眼、右精英。首领前最后一次「要不要赌」。
//   row8         整备 vs 战斗。决战前的最后一次补血或换牌。
//   row9         两条路在这里合并成一家商店 —— 不管前面怎么走，进首领之前
//                一定有一次清空钱包的机会。这是全图唯一一个强制节点。
//
// 事件节点的位置是后加的（row5 中间、row7 中间），加的时候守了一条硬规矩：
// **新增节点一律追加在数组末尾，绝不插在中间**。这张表的下标是存档的一部分
// （HT6 的 path 段存的就是下标），插在中间会让所有既有存档指向别的节点 ——
// 那不是「进度错乱」，是「走到一半的存档忽然站在商店里」。
//
// 两个事件都摆在原本只能「打一场」的位置上，于是它们换掉的是「一场仗的钱和牌」，
// 而不是凭空多给一份东西：走事件就没有金币、没有三选一，
// 换来的是不挨打和一件确定的遗物。这才是真选择。
//
// 合并这一层不是为了好看，是为了让 row7 那个「赌精英换遗物」的选择有个结算口：
// 如果打完精英就直奔首领，金子只能烂在口袋里，赌就变成了纯亏。
//
// 全图 11 行 25 个节点；楼层由全图行号划分，节点下标和连线照旧。
const MapNode kNodes[] = {
    // ---- row 0：入口，没有选择 ----
    { "潜航入口", NodeKind::Battle, 0, 0.0f, { 1, 2 },
      { { "游荡以骸", 30, 5, 0, 1 }, { "游荡以骸", 30, 5, 0, 1 } }, 0 },

    // ---- row 1：第一次分叉。「一只举盾 + 一只脆皮」教你选目标，「三只脆皮」教你想要 AoE ----
    { "裂隙前哨", NodeKind::Battle, 1, -170.0f, { 3, 4 },
      { { "裂口巡守", 36, 5, 8, 2 }, { "游荡以骸", 30, 6, 0, 1 } }, 0 },
    { "无光窄道", NodeKind::Battle, 1, 170.0f, { 4, 5 },
      { { "窄道影群", 30, 4, 0, 1 }, { "窄道影群", 30, 4, 0, 1 }, { "窄道影群", 30, 4, 0, 1 } }, 0 },

    // ---- row 2：整备 / 普通战 / 精英 三条路 ----
    { "静默锚点", NodeKind::Rest, 2, -260.0f, { 6 }, {}, 24 },
    { "沉积阶梯", NodeKind::Battle, 2, -20.0f, { 6, 7 },
      { { "沉积爬行者", 34, 5, 0, 1 }, { "沉积爬行者", 34, 5, 0, 1 } }, 0 },
    { "断壁回响", NodeKind::Elite, 2, 240.0f, { 7, 8 },
      { { "回声猎手", 70, 6, 0, 1, kStaggerBarElite },
        { "游荡以骸", 30, 4, 0, 1 }, { "游荡以骸", 30, 4, 0, 1 } }, 0 },

    // ---- row 3：从精英下来正好撞见商店，钱有地方花 ----
    { "空洞回廊", NodeKind::Battle, 3, -250.0f, { 9 },
      { { "回廊影群", 34, 6, 0, 1 }, { "回廊影群", 34, 6, 0, 1 } }, 0 },
    { "集散所", NodeKind::Shop, 3, 0.0f, { 9, 10 }, {}, 0 },
    { "碎岩隧道", NodeKind::Battle, 3, 250.0f, { 10, 11 },
      { { "碎岩幼体", 32, 4, 0, 1 }, { "碎岩幼体", 32, 4, 0, 1 }, { "碎岩幼体", 32, 4, 0, 1 } }, 0 },

    // ---- row 4：第二次取舍。左精英给 A/S 牌，右路只要一条命 ----
    { "断壁深处", NodeKind::Elite, 4, -260.0f, { 12, 23 },
      { { "深层回声", 74, 6, 10, 2, kStaggerBarElite },
        { "游荡以骸", 32, 5, 0, 1 }, { "游荡以骸", 32, 5, 0, 1 } }, 0 },
    { "以太沉积", NodeKind::Rest, 4, -10.0f, { 12, 23, 13 }, {}, 26 },
    { "幽邃断层", NodeKind::Battle, 4, 250.0f, { 23, 13 },
      { { "幽邃行者", 36, 6, 0, 1 }, { "幽邃行者", 36, 6, 0, 1 } }, 0 },

    // ---- row 5：两条战斗路，一密一硬。中间那一格是事件，不是战斗 ----
    // 三个节点横向拉到 ±260：中间插了一格之后，原来 ±170 的间距会让三块名字叠在一起。
    { "撕裂之井", NodeKind::Battle, 5, -260.0f, { 14, 15 },
      { { "井底游魂", 34, 4, 0, 1 }, { "井底游魂", 34, 4, 0, 1 }, { "井底游魂", 34, 4, 0, 1 } }, 0 },
    { "沉降前庭", NodeKind::Battle, 5, 260.0f, { 15, 16 },
      { { "前庭守卫", 38, 6, 8, 2 }, { "前庭守卫", 38, 6, 8, 2 } }, 0 },

    // ---- row 6：商店 / 战斗 / 整备。补给站，怎么配由玩家决定 ----
    { "北侧集散所", NodeKind::Shop, 6, -255.0f, { 17, 24 }, {}, 0 },
    { "中庭战场", NodeKind::Battle, 6, 0.0f, { 17, 24, 18 },
      { { "中庭游荡者", 38, 6, 0, 1 }, { "中庭游荡者", 38, 6, 0, 1 } }, 0 },
    { "静默回廊", NodeKind::Rest, 6, 255.0f, { 24, 18 }, {}, 28 },

    // ---- row 7：首领前最后一次赌。右边精英掉遗物，代价是半条命 ----
    // 中间是泉眼：不进战斗，只换血。走到这一层的人多半已经掉了一半。
    { "裂谷窄道", NodeKind::Battle, 7, -300.0f, { 19 },
      { { "裂谷行者", 44, 7, 10, 2 }, { "游荡以骸", 32, 5, 0, 1 }, { "游荡以骸", 32, 5, 0, 1 } }, 0 },
    { "回响之巅", NodeKind::Elite, 7, 300.0f, { 20 },
      { { "回响主宰", 78, 7, 0, 1, kStaggerBarElite },
        { "游荡以骸", 32, 5, 0, 1 }, { "游荡以骸", 32, 5, 0, 1 } }, 0 },

    // ---- row 8：决战前的最后一搏。整备补血，或者再打一场攒钱 ----
    // 两条路都只通向 row9 那一家店，所以这一步选的是「带什么去店里」。
    { "终场整备", NodeKind::Rest, 8, -110.0f, { 21 }, {}, 30 },
    { "巢穴门廊", NodeKind::Battle, 8, 110.0f, { 21 },
      { { "巢穴守卫", 40, 6, 8, 2 }, { "巢穴守卫", 40, 6, 8, 2 } }, 0 },

    // ---- row 9：合流点。全图唯一一家「关门不打烊」的店 ----
    // 玩家在这里把一路攒的金币换成最后的牌，空手进首领也不是不能打，
    // 但会明显更吃力 —— 强迫经过，不强迫消费。
    { "终末集散所", NodeKind::Shop, 9, 0.0f, { 22 }, {}, 0 },

    // ---- row 10：首领。三只一起上，主体每三回合举一次盾 ----
    // 首领的条 120 格，两只幼体仍是小怪的 40 —— 档位挂在敌人身上，不挂在节点上。
    { "以骸巢穴", NodeKind::Boss, 10, 0.0f, {},
      { { "巢穴守望者", 180, 8, 10, 3, kStaggerBarBoss },
        { "以骸幼体", 30, 3, 0, 1 }, { "以骸幼体", 30, 3, 0, 1 } }, 0 },

    // ---- 事件节点。只能在数组末尾追加 ----
    //
    // 中间那两格的编号必须是 23 和 24，因为 0~22 已经被存档用掉了。
    // 想再加一个事件，就继续往后加 25、26 —— 位置(x/row)随便挑，
    // 但编号不能动，动一次就是全服存档作废。
    { "坍塌的补给箱", NodeKind::Event, 5, 0.0f, { 14, 15 }, {}, 0, "cache" },
    { "渗水的泉眼", NodeKind::Event, 7, 0.0f, { 19, 20 }, {}, 0, "spring" },
};

const std::vector<MapNode>& rawNodes() {
    static const std::vector<MapNode> kList(std::begin(kNodes), std::end(kNodes));
    return kList;
}

}   // namespace

const std::vector<MapNode>& mapNodes() {
    static const std::vector<MapNode> kList = []() {
        std::vector<MapNode> list = rawNodes();
        // 调试开关：把入口换成商店，进游戏第一眼就能看货架。
        // 只改副本，不动原表 —— 关掉开关立刻恢复，模拟和测试走的还是正式那张图。
        // 注意 next 要留着：入口照样得能往下走，否则整张图从第一格就断了。
        if (kDebugShopAtEntrance && !list.empty()) {
            list.front().kind = NodeKind::Shop;
            list.front().name = "集散所·调试";
            list.front().foes.clear();
            list.front().healAmount = 0;
        }
        return list;
    }();
    return kList;
}

const std::array<MapFloor, kMapFloorCount>& mapFloors() {
    return kFloors;
}

int mapFloorForRow(int row) {
    for (int i = 0; i < kMapFloorCount; ++i) {
        if (kFloors[i].containsRow(row)) {
            return i;
        }
    }
    return -1;
}

int mapRowCount() {
    int rows = 0;
    for (const MapNode& node : mapNodes()) {
        rows = std::max(rows, node.row + 1);
    }
    return rows;
}

std::vector<int> mapEntrance() {
    std::vector<int> out;
    const std::vector<MapNode>& nodes = mapNodes();
    for (int i = 0; i < static_cast<int>(nodes.size()); ++i) {
        if (nodes[i].row == 0) {
            out.push_back(i);
        }
    }
    return out;
}

int mapDeepestNode() {
    // 从入口沿 next 往下走，记录能到达的最大 row。
    // 只做一遍深度优先，节点才 23 个，不值得写更聪明的东西。
    const std::vector<MapNode>& nodes = mapNodes();
    std::vector<char> seen(nodes.size(), 0);
    int deepest = -1;

    std::vector<int> stack = mapEntrance();
    while (!stack.empty()) {
        const int at = stack.back();
        stack.pop_back();
        if (at < 0 || at >= static_cast<int>(nodes.size()) || seen[at]) {
            continue;
        }
        seen[at] = 1;
        deepest = std::max(deepest, nodes[at].row);
        for (int nxt : nodes[at].next) {
            stack.push_back(nxt);
        }
    }
    return deepest;
}

const char* MapNode::kindLabel() const {
    switch (kind) {
        case NodeKind::Rest:  return "整备";
        case NodeKind::Elite: return "精英";
        case NodeKind::Shop:  return "商店";
        case NodeKind::Boss:  return "首领";
        case NodeKind::Event: return "事件";
        default:              return "战斗";
    }
}

const char* MapNode::glyph() const {
    switch (kind) {
        case NodeKind::Rest:  return "备";
        case NodeKind::Elite: return "精";
        case NodeKind::Shop:  return "店";
        case NodeKind::Boss:  return "首";
        case NodeKind::Event: return "遇";
        default:              return "战";
    }
}

std::string MapNode::foeSummary() const {
    if (foes.empty()) {
        return std::string();
    }

    // 同名的合并成 ×N，不同名的用 + 连起来。三个敌人也不会把标题撑爆。
    std::string out;
    int idx = 0;
    while (idx < static_cast<int>(foes.size())) {
        int run = 1;
        while (idx + run < static_cast<int>(foes.size()) && foes[idx + run].name == foes[idx].name) {
            ++run;
        }
        if (!out.empty()) {
            out += " + ";
        }
        out += foes[idx].name;
        if (run > 1) {
            out += " ×" + std::to_string(run);
        }
        idx += run;
    }
    return out;
}

}
