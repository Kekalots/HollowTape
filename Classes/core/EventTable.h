#pragma once

#include "core/CardTable.h"
#include "core/RunState.h"

#include <cstdint>
#include <string>
#include <vector>

namespace ht {

// 事件 = 地图上「不打架的一格」，但它和整备点不是同一种东西：
//
//   整备点  给你的是一套固定服务（回血 / 锻牌），选哪个是你的判断；
//   事件    给你的是一段带条件的处境，选项本身就在描述代价。
//
// 分开做的理由是：整备点的选项永远只跟这一局的血量和牌组有关，
// 而事件的选项可以跟金币、遗物、甚至后面要加的「牌组里有几张 C」有关。
// 塞进整备点里，那个面板迟早会长成一个什么都装的大杂烩。
//
// 数据放这里而不是散在场景里，是为了让测试能直接验数值 ——
// 「付 45 块到底回多少血」不该只能靠跑起来点一遍才知道。

enum class EventAction {
    Heal,       // 直接回血
    PayHeal,    // 先付金币，再回更多血
    GainRelic,  // 拿走一件遗物（具体是哪件由 rollEventRelics 决定）
    GainCoins,  // 直接给一笔金币（金额写在 EventOption::coins）
    PurgeCard,  // 从牌组里删掉一张 —— 删哪张由界面上的清单决定，这里只判「能不能删」
    GainCard,   // 三选一加一张牌 —— 拿哪张由界面决定，池子同精英战
};

struct EventOption {
    std::string label;   // 面板标题，四个字以内
    EventAction action = EventAction::Heal;
    int heal = 0;        // Heal / PayHeal 的回血量
    int cost = 0;        // PayHeal 的价格
    // 必须放在末尾：上面的字段是全表聚合初始化的位置，
    // 往中间插一个会静默改掉后面每一条的语义。
    int coins = 0;       // GainCoins 的金额
};

struct EventDef {
    std::string id;

    // 事件名。地图节点上写的是同一个字符串 —— 测试会盯着这一条，
    // 免得以后改了一处、地图上还挂着旧名字。
    std::string title;

    std::string body;    // 正文，\n 分行（手工断句，界面不改写）

    // 只放「做点什么」的选项。「离开」不写进表：
    // 它不需要数值，也不该占掉一条数据 —— 每个事件都必须能走开，
    // 这件事写进代码是规则，写进数据只是十份重复的抄写。
    std::vector<EventOption> options;
};

const std::vector<EventDef>& eventTable();
const EventDef* findEvent(const std::string& id);

// 遗物事件的两个候选。
//
// 只从邦布里抽：不重复、不含已经拿到的、不含任何音擎。
// 邦布现在是同一个等级，所以不需要再「先定档再抽」——
// 任意两只摆开就是平等的二选一，玩家只能靠读效果做判断。
//
// seed 由调用方从「本局种子 + 节点下标」派生，所以同一格反复进出结果一致，
// 退出重进刷不出新邦布。
std::vector<std::string> rollEventRelics(std::uint32_t seed,
                                         const std::vector<std::string>& owned,
                                         int count);

// 这个选项此刻能不能点。不能点时界面压暗它，并把原因写在提示行上 ——
// 点了没反应是最难查的一种「bug」。
bool eventOptionUsable(const RunState& run, const EventOption& opt,
                       const std::string& relicId);

// 点不动的原因，一句给人看的话；能点时不要调它。
// 和 eventOptionUsable 成对存在：判据和措辞分开写的话，
// 迟早出现「按钮是亮的，提示却说金币不足」。
std::string eventOptionBlockedReason(const RunState& run, const EventOption& opt,
                                     const std::string& relicId);

// 结算一个选项的结果。ok=false 表示什么都没发生（钱不够 / 遗物已有等），
// 调用方不该在 ok=false 之后结束这一格。
//
// PurgeCard / GainCard 也不在这里结算：它们要先把牌组摊开让玩家挑一张，
// 挑完由界面调 RunState::removeCard / addCard。所以这两项会回 ok=false ——
// 那是「这一格还没结束」，不是「出错了」。
struct EventOutcome {
    bool ok = false;
    int healed = 0;
    int paid = 0;
    int earned = 0;        // GainCoins 到手的金币
    std::string relicId;
    std::string message;   // 给界面的一句话
};

EventOutcome applyEventOption(RunState& run, const EventOption& opt,
                              const std::string& relicId);

}
