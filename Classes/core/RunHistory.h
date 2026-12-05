#pragma once

#include "core/CardTable.h"

#include <cstdint>
#include <string>
#include <vector>

namespace ht {

// 一次已经结束的深潜（通关或阵亡）留下的一条记录。
//
// 它和 RunState 是两件东西，不要合并：
//   RunState    「正在进行的这一局」—— 读回来要继续打，所以存地图游标、HP 这些活状态。
//   RunRecord   「已经结束的那一局」—— 只读，只用来回顾，所以存的是结论：谁、几关、什么牌。
//
// 两者共存的时刻恰好是结束的那一瞬：先把 RunState 抄成一条记录，再把它销毁。
struct RunRecord {
    bool cleared = false;            // true = 打穿最深处；false = 倒在半路
    CharacterId character = CharacterId::None;
    int steps = 0;                   // 走完的关卡数（完成节点数，不是地图总关数）
    int hp = 0;                      // 结束时的生命（阵亡就是 0）
    int maxHp = 0;
    int coins = 0;
    std::vector<std::string> deck;   // 最终牌组，含升级形态的 id（"reflect+"）
    std::vector<std::string> relics; // 音擎 + 邦布，音擎在前
    std::int64_t time = 0;           // unix 秒，用来排序和显示日期
};

// 记录条数上限。超了丢最老的 ——
// 这一屏是「回顾」，不是战绩库；留着几百条只会让列表变成一条滚动条。
constexpr std::size_t kMaxRecords = 20;

// 把一条记录插到最前面（最近的排最上），并裁到上限。
void pushRecord(std::vector<RunRecord>& list, const RunRecord& record);

std::string serializeHistory(const std::vector<RunRecord>& list);

// 解析失败返回 false 并清空 out —— 宁可少一屏历史，也不要把半截脏数据画出来。
// 空串是合法的（没有任何记录），返回 true + 空列表。
bool deserializeHistory(const std::string& text, std::vector<RunRecord>* out);

// 牌组在记录里的显示形态：同一张牌合并计数，顺序按第一次出现的位置。
//
// 不按 id 排序：牌组是有「起手牌在前」这种含义的，打乱之后玩家看不出
// 「这一局是围绕哪几张组的」。升级形态单独算一条（照影+ 和照影不合并）——
// 它们确实是两张牌。
struct DeckEntry {
    std::string id;
    std::string name;    // 显示名，已带 '+'（"照影+"）；查不到时为 id
    int count = 0;
};
std::vector<DeckEntry> summarizeDeck(const std::vector<std::string>& deck);

}
