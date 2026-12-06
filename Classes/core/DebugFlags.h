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
// 打开后整张地图换成只有一格：「回声当铺」。
// 起始牌组同时被循环填到上限 22 张，所以进门就能验这条：
//
//   点「带走一张」→ 三张候选（牌组已满，面板上先写着「先删一张再放入」）
//   → 点一张 → 摊开牌组清单「先删一张」→ 删掉一张
//   → 刚才那张自动进牌组 → 这一格结束
//
// 顺带也能验另外两项（拿钱、忘掉一张）和那个「返回」：在删牌清单里
// 按返回会回到三张候选，换一张再删。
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
