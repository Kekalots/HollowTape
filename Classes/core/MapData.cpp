#include "core/MapData.h"

#include "core/Battle.h"
#include "core/DebugFlags.h"

#include <algorithm>
#include <cstddef>

namespace ht {

namespace {

// 三张图，各自 9 行。
//
// 「三层」不是把一张图切成三屏显示，而是三次独立的深潜：
// 每张图自己是一个完整的 DAG，末尾有自己的首领；打完首领不是通关，
// 而是换乘到下一张图的第 0 行 —— 那个节点会回满血，再让玩家挑一次东西。
//
// 行号在全局连续编号（0~8 / 9~17 / 18~26），因为这个数组是同一份。
// 好处是所有既有机制原地成立：节点下标全局唯一、path 是一串全局下标、
// 画图时只要按 containsRow 过滤一遍，跨图不需要任何换算。
constexpr std::array<MapFloor, kMapFloorCount> kFloors = {{
    { "外围潜航", 0, 9 },
    { "沉降回廊", 9, 18 },
    { "以骸巢域", 18, 27 },
}};

// 字段顺序：name, kind, row, x, next, foes, healAmount, eventId
//
// 画这三张图时守的规矩：
//
//   1) 每一处分叉都要问一个真问题。不是「左边 8 点伤害、右边 9 点伤害」那种
//      换个皮的选择，而是「要不要为了一件遗物把血拼掉」——两个答案的代价不同类。
//   2) 分叉的后果要能结算。打完精英掉钱掉牌，紧接着就有一个商店能花，
//      玩家才会记住「刚才那个选择是对的」，而不是把两件事当成巧合。
//   3) 越深处，分叉越少。第一张给三个选择的地方，第三张只给一个 ——
//      到巢域那一段，剩下的只有「一路打到巢心」。
//
// 每张图的骨架（9 行）：
//
//   row 0   入口（第 1 图是战斗；第 2/3 图是换乘节点，回满血 + 二选一）
//   row 1   两场普通战：一密（三只脆皮）一硬（一只举盾）
//   row 2   整备 / 战斗 / 精英：第一次真取舍，血够不够
//   row 3   商店 / 战斗：精英的钱当场能花掉
//   row 4   精英 / 整备 / 战斗：第二次取舍
//   row 5   战斗 / 事件：事件换掉的是「一场仗的钱和牌」
//   row 6   战斗 / 精英：赌一把拿遗物
//   row 7   商店（强制合流）：打首领前清空钱包
//   row 8   首领
//
// 第二张图在第 7 行分叉、第三张图在第 6 行之后就开始合流 ——
// 三张图骨架相近但收尾不同，第三张的最后一程是单线。
//
// 敌人数值的方向是「血厚、攻弱」：血往上走（小怪 30→50→52，精英 70→114→148，
// 首领 180→272→316），攻击只有 4~7、首领 8~9。目的是让一场仗能打到七八回合，
// 流派转起来，而不是两边互秒 —— 八十点血挨得起十八下，就敢把牌留在手里攒连段。
//
// 第二、三张图在第一版的基础上各上调了约一成五：第一版打第三图的精英时，
// 两回合就能收掉，攒了半天的烬痕还没结算完就打完了，「血厚」这件事没兑现。
// 攻击一格都没动 —— 难的是「打不死」，不是「挨不住」。
const MapNode kNodes[] = {
    // ================= 第 1 图 · 外围潜航 =================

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
    { "断壁回响", NodeKind::Elite, 2, 240.0f, { 6, 7 },
      { { "回声猎手", 70, 6, 0, 1, kStaggerBarElite },
        { "游荡以骸", 30, 4, 0, 1 }, { "游荡以骸", 30, 4, 0, 1 } }, 0 },

    // ---- row 3：从精英下来正好撞见商店，钱有地方花 ----
    // 这一行只有两格：左边永远是店，右边永远是仗。选的是「先补牌还是先补钱」。
    { "集散所", NodeKind::Shop, 3, -150.0f, { 8, 9 }, {}, 0 },
    { "碎岩隧道", NodeKind::Battle, 3, 150.0f, { 9, 10 },
      { { "碎岩幼体", 32, 4, 0, 1 }, { "碎岩幼体", 32, 4, 0, 1 }, { "碎岩幼体", 32, 4, 0, 1 } }, 0 },

    // ---- row 4：第二次取舍。左精英给 A/S 牌，右路只要一条命 ----
    { "断壁深处", NodeKind::Elite, 4, -260.0f, { 11 },
      { { "深层回声", 74, 6, 10, 2, kStaggerBarElite },
        { "游荡以骸", 32, 5, 0, 1 }, { "游荡以骸", 32, 5, 0, 1 } }, 0 },
    { "以太沉积", NodeKind::Rest, 4, -10.0f, { 11, 12 }, {}, 26 },
    { "幽邃断层", NodeKind::Battle, 4, 250.0f, { 12 },
      { { "幽邃行者", 36, 6, 0, 1 }, { "幽邃行者", 36, 6, 0, 1 } }, 0 },

    // ---- row 5：一仗一遇。走事件就没有金币和三选一，换来不挨打和一件确定的遗物 ----
    { "撕裂之井", NodeKind::Battle, 5, -220.0f, { 13 },
      { { "井底游魂", 34, 4, 0, 1 }, { "井底游魂", 34, 4, 0, 1 }, { "井底游魂", 34, 4, 0, 1 } }, 0 },
    { "坍塌的补给箱", NodeKind::Event, 5, 220.0f, { 13, 14 }, {}, 0, "cache" },

    // ---- row 6：首领前最后一次赌。右边精英掉遗物，代价是半条命 ----
    { "沉降前庭", NodeKind::Battle, 6, -170.0f, { 15 },
      { { "前庭守卫", 38, 6, 8, 2 }, { "前庭守卫", 38, 6, 8, 2 } }, 0 },
    { "回响之巅", NodeKind::Elite, 6, 170.0f, { 15 },
      { { "回响主宰", 78, 7, 0, 1, kStaggerBarElite },
        { "游荡以骸", 32, 5, 0, 1 }, { "游荡以骸", 32, 5, 0, 1 } }, 0 },

    // ---- row 7：合流点。全图唯一一家「关门不打烊」的店 ----
    // 玩家在这里把一路攒的金币换成最后的牌，空手进首领也不是不能打，
    // 但会明显更吃力 —— 强迫经过，不强迫消费。
    { "终末集散所", NodeKind::Shop, 7, 0.0f, { 16 }, {}, 0 },

    // ---- row 8：首领。三只一起上，主体每三回合举一次盾 ----
    // next 指向下一张图的换乘节点 —— 打完不是通关，是换乘。
    { "外围巢眼", NodeKind::Boss, 8, 0.0f, { 17 },
      { { "巢穴守望者", 180, 8, 10, 3, kStaggerBarBoss },
        { "以骸幼体", 30, 3, 0, 1 }, { "以骸幼体", 30, 3, 0, 1 } }, 0 },

    // ================= 第 2 图 · 沉降回廊 =================
    //
    // 从这一张起，第 0 行是换乘节点：血回满，然后挑一样东西带走。
    // 之后的行结构与第一张同形，但敌人换了整批 —— 锈蚀、悬索、钟摆。

    // ---- row 9：换乘 ----
    { "沉降站台", NodeKind::Passage, 9, 0.0f, { 18, 19 }, {}, 0 },

    // ---- row 10 ----
    { "塌陷栈桥", NodeKind::Battle, 10, -170.0f, { 20, 21 },
      { { "锈斑游魂", 50, 5, 0, 1 }, { "锈斑游魂", 50, 5, 0, 1 } }, 0 },
    { "悬锁回廊", NodeKind::Battle, 10, 170.0f, { 21, 22 },
      { { "悬锁拾荒者", 58, 5, 0, 1 }, { "悬锁拾荒者", 58, 5, 0, 1 },
        { "悬锁拾荒者", 58, 5, 0, 1 } }, 0 },

    // ---- row 11 ----
    { "静默水舱", NodeKind::Rest, 11, -260.0f, { 23, 48 }, {}, 26 },
    { "锈斑浅滩", NodeKind::Battle, 11, -20.0f, { 23, 24 },
      { { "锈斑游魂", 50, 5, 0, 1 }, { "灰潮漫游者", 56, 6, 0, 1 } }, 0 },
    { "钟摆廊柱", NodeKind::Elite, 11, 240.0f, { 24, 48 },
      { { "钟摆傀儡", 114, 7, 0, 1, kStaggerBarElite },
        { "锈斑游魂", 44, 3, 0, 1 }, { "锈斑游魂", 44, 3, 0, 1 } }, 0 },

    // ---- row 12 ----
    { "拾荒市集", NodeKind::Shop, 12, -150.0f, { 25, 26 }, {}, 0 },
    { "无声甬道", NodeKind::Battle, 12, 150.0f, { 26, 27 },
      { { "灰潮漫游者", 56, 6, 0, 1 }, { "灰潮漫游者", 56, 6, 0, 1 } }, 0 },

    // ---- row 13 ----
    { "断链深井", NodeKind::Elite, 13, -260.0f, { 28 },
      { { "断链守卫长", 116, 7, 12, 2, kStaggerBarElite },
        { "锈斑游魂", 44, 3, 0, 1 }, { "锈斑游魂", 44, 3, 0, 1 } }, 0 },
    { "缓流祭坛", NodeKind::Rest, 13, -10.0f, { 28, 29 }, {}, 28 },
    { "灰潮闸口", NodeKind::Battle, 13, 250.0f, { 29 },
      { { "断链守卫", 66, 5, 12, 2 }, { "断链守卫", 66, 5, 12, 2 } }, 0 },

    // ---- row 14：一仗一遇 ----
    { "失声廊道", NodeKind::Battle, 14, -220.0f, { 30 },
      { { "悬锁拾荒者", 58, 5, 0, 1 }, { "塌陷残骸", 64, 4, 10, 2 } }, 0 },
    { "渗水的泉眼", NodeKind::Event, 14, 220.0f, { 30, 31 }, {}, 0, "spring" },

    // ---- row 15：首领前最后一次赌 ----
    { "沉降闸门", NodeKind::Battle, 15, -170.0f, { 32 },
      { { "塌陷残骸", 64, 4, 10, 2 }, { "塌陷残骸", 64, 4, 10, 2 } }, 0 },
    { "无声合唱", NodeKind::Elite, 15, 170.0f, { 32 },
      { { "无声合唱", 122, 6, 0, 1, kStaggerBarElite },
        { "锈斑游魂", 44, 3, 0, 1 }, { "锈斑游魂", 44, 3, 0, 1 } }, 0 },

    // ---- row 16：合流点 ----
    { "沉降门厅", NodeKind::Shop, 16, 0.0f, { 33 }, {}, 0 },

    // ---- row 17：首领。举盾的周期从 3 缩到 2，所以它的血更值钱 ----
    { "回响主母邸", NodeKind::Boss, 17, 0.0f, { 34 },
      { { "回响主母", 272, 9, 12, 2, kStaggerBarBoss },
        { "沉降幼体", 50, 3, 0, 1 }, { "沉降幼体", 50, 3, 0, 1 } }, 0 },

    // ================= 第 3 图 · 以骸巢域 =================
    //
    // 越深分叉越少：这张图前段还给三选一，到了第 6 行之后基本是单线。
    // 最后一程是「通道 → 集市 → 前庭 → 巢心」，没有岔路可以绕。

    // ---- row 18：换乘 ----
    { "巢域站台", NodeKind::Passage, 18, 0.0f, { 35, 36 }, {}, 0 },

    // ---- row 19 ----
    { "孵化前庭", NodeKind::Battle, 19, -170.0f, { 37, 38 },
      { { "巢域幼虫", 52, 4, 0, 1 }, { "巢域幼虫", 52, 4, 0, 1 },
        { "巢域幼虫", 52, 4, 0, 1 } }, 0 },
    { "灰白甬道", NodeKind::Battle, 19, 170.0f, { 38, 39 },
      { { "灰白噬影", 70, 6, 0, 1 }, { "灰白噬影", 70, 6, 0, 1 } }, 0 },

    // ---- row 20 ----
    { "残响祭坛", NodeKind::Rest, 20, -260.0f, { 40 }, {}, 28 },
    { "腐殖浅滩", NodeKind::Battle, 20, -20.0f, { 40, 41 },
      { { "腐殖窠主", 74, 5, 14, 2 }, { "腐殖窠主", 74, 5, 14, 2 } }, 0 },
    { "噬影巢壁", NodeKind::Elite, 20, 240.0f, { 41 },
      { { "巢壁守卫", 148, 8, 0, 1, kStaggerBarElite },
        { "巢域幼虫", 46, 3, 0, 1 }, { "巢域幼虫", 46, 3, 0, 1 } }, 0 },

    // ---- row 21 ----
    { "巢域集市", NodeKind::Shop, 21, -150.0f, { 42, 43 }, {}, 0 },
    { "熔核甬道", NodeKind::Battle, 21, 150.0f, { 43 },
      { { "熔核行者", 68, 6, 10, 2 }, { "熔核行者", 68, 6, 10, 2 } }, 0 },

    // ---- row 22：最后一次真正意义上的取舍（精英还是直路） ----
    { "孵巢深井", NodeKind::Elite, 22, -170.0f, { 44 },
      { { "孵母", 152, 8, 0, 1, kStaggerBarElite },
        { "巢域幼虫", 46, 3, 0, 1 }, { "巢域幼虫", 46, 3, 0, 1 } }, 0 },
    { "灰烬回廊", NodeKind::Battle, 22, 170.0f, { 44 },
      { { "灰白噬影", 70, 6, 0, 1 }, { "灰白噬影", 70, 6, 0, 1 } }, 0 },

    // ---- row 23~25：单线。巢域的最后一段没有岔路可以绕 ----
    { "巢腹通道", NodeKind::Battle, 23, 0.0f, { 45 },
      { { "巢腹残响", 76, 6, 0, 1 }, { "巢腹残响", 76, 6, 0, 1 } }, 0 },
    { "巢心前庭", NodeKind::Rest, 24, 0.0f, { 46 }, {}, 40 },
    { "终末集市", NodeKind::Shop, 25, 0.0f, { 47 }, {}, 0 },

    // ---- row 26：最终首领。next 为空 —— 只有这一个节点算通关 ----
    { "以骸之核", NodeKind::Boss, 26, 0.0f, {},
      { { "以骸之核", 316, 9, 14, 3, kStaggerBarBoss },
        { "巢核幼体", 56, 3, 0, 1 }, { "巢核幼体", 56, 3, 0, 1 } }, 0 },

    // ---- 追加：row 12 的偶遇点（下标 48）----
    //
    // 摆在数组末尾而不是 row 12 那一段，是因为下标进存档（run._path 就是一串下标）。
    // 插在中间会让正在跑的那一局整体错位一格，读回来会站到别的节点上。
    // 这张表按行排是给人读的，按行排的代价只能让给存档兼容 —— AB 两项取 A。
    //
    // 位置上是「商店 / 偶遇 / 战斗」三选一：这一行本来就有两家，
    // 中间补一格偶遇，玩家在这一层第一次面对「花金币还是换东西」。
    { "回声当铺", NodeKind::Event, 12, 0.0f, { 25, 26 }, {}, 0, "pawnshop" },
};

const std::vector<MapNode>& rawNodes() {
    static const std::vector<MapNode> kList(std::begin(kNodes), std::end(kNodes));
    return kList;
}

}   // namespace

const std::vector<MapNode>& mapNodes() {
    static const std::vector<MapNode> kList = []() {
        // 临时验收沙盘：两格图，只为了验「满牌组换牌」和「换乘邦布二选一」。
        //
        // 整张切除而不是在原表上加几格，是因为验收要的是「第一场就是普通战」——
        // 留着原图的话，玩家还要先走到第二行才碰得到战斗。
        // 敌人的血量和攻击都压到最低：这两格是来看界面的，不是来打的。
        if (kDebugTestArena) {
            std::vector<MapNode> arena;
            arena.push_back({ "调试战斗", NodeKind::Battle, 0, 0.0f, { 1 },
                              { { "调试木桩", 24, 1, 0, 1 },
                                { "调试木桩", 24, 1, 0, 1 } }, 0 });
            arena.push_back({ "调试换乘", NodeKind::Passage, 1, 0.0f, {}, {}, 0 });
            return arena;
        }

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
    const int firstRow = kFloors[0].firstRow;
    for (int i = 0; i < static_cast<int>(nodes.size()); ++i) {
        if (nodes[i].row == firstRow) {
            out.push_back(i);
        }
    }
    return out;
}

int mapDeepestNode() {
    // 从入口沿 next 往下走，记录能到达的最大 row。
    // 只做一遍深度优先，节点才几十个，不值得写更聪明的东西。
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
        case NodeKind::Rest:    return "整备";
        case NodeKind::Elite:   return "精英";
        case NodeKind::Shop:    return "商店";
        case NodeKind::Boss:    return "首领";
        case NodeKind::Event:   return "事件";
        case NodeKind::Passage: return "换乘";
        default:                return "战斗";
    }
}

const char* MapNode::glyph() const {
    switch (kind) {
        case NodeKind::Rest:    return "备";
        case NodeKind::Elite:   return "精";
        case NodeKind::Shop:    return "店";
        case NodeKind::Boss:    return "首";
        case NodeKind::Event:   return "遇";
        case NodeKind::Passage: return "梯";
        default:                return "战";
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
