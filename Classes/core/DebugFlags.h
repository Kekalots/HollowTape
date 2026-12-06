#pragma once

// 调试开关。发布前确保两项都是 false / 0。
//
// 上一轮为了验收商店排版开过一阵子：入口直接换成集散所，新局带一笔启动金币。
// 商店已经验收过了，现在两项都关掉 —— 不然一进游戏是个白送钱的商店，
// 整张分叉图根本露不出来。
//
// 要再看商店排版，把第一项改回 true 即可；只改副本，不动正式那张图。
namespace ht {

constexpr bool kDebugShopAtEntrance = false;
constexpr int kDebugStartCoins = 0;

// 兜底角色。正常流程不会看它 —— 选人界面会把具体的人传给 beginNewRun。
// 只有调试路径（beginNewRun 收到 None，比如单卡验收）才会退回用这个数字。
// 1 = 叶瞬光，2 = 琉音，3 = 挽昼。
// 没有 0 —— 三个角色三套牌，开局必须是一个具体的人。
constexpr int kDebugCharacter = 3;

// 单卡牌组：新局只发一张指定的牌，用来单独验收某张牌的机制。
//
// 只换牌组，地图和敌人一概不动 —— 想验哪张就改 kDebugSingleCardId。
// 牌组里只有一张时，回合结束它进弃牌堆，下回合抽牌堆空了会洗回来，
// 所以一回合打一张、连着验几回合都成立。
constexpr bool kDebugSingleCardDeck = false;
constexpr const char* kDebugSingleCardId = "combo_x_probe";

// —— 临时验收沙盘 ——
//
// 打开后这一局的三张图换掉，只留两格：
//   row 0  普通战斗（两只 24 血的木桩，两下就死）
//   row 1  换乘节点（回满血 + 升级一张 / 领一只邦布）
//
// 起始牌组也会被循环填到上限 22 张，所以第一场打赢之后，
// 奖励三选一必然走「先删一张再把新的放进来」那条支线。
//
// 一次只验两件事：
//   1) 满牌组点三选一 → 有没有让你删牌 → 删完那张新的在不在牌组里
//   2) 换乘点「领一只邦布」→ 有没有弹出左右两张卡
//
// 验完把这里改回 false，地图和牌组立刻恢复正式配置。
//
// 测试构建（build\_build_tests.bat，编译时带 /DHT_TEST_BUILD）会把它当作 false：
// 那 20 组断言全部是按三张图写的，跑测试时永远看到正式地图，
// 不受这个开关影响 —— 否则「开沙盘验收」和「跑测试」就没法同时成立。
#ifdef HT_TEST_BUILD
constexpr bool kDebugTestArena = false;
#else
constexpr bool kDebugTestArena = true;
#endif

}
