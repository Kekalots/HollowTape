#include "core/EventTable.h"

#include "core/RelicTable.h"
#include "core/Rng.h"

#include <algorithm>

namespace ht {

namespace {

// 字段顺序：id, 事件名, 正文, 选项
//
// 数值的依据（和整备点放在一起看才有意义）：
//
//   整备点白给 24~30 点，代价是这一格不能用来锻牌；
//   泉眼白给 14 点，代价是这一格本来可以打一场仗（约 20 金币 + 一张牌）。
//
// 所以免费那一口刻意压得比整备点低一档：它没有「占了锻牌机会」这层成本，
// 给到 24 就变成「永远先走事件、整备点只用来锻牌」。14 点刚好是
// 「能让下一场多挨一刀」，但撑不起整条血条。
//
// 付费那一档 45 块换 34 点：45 约等于两场普通战的钱，34 点约等于半条命。
// 这个兑换率是照着「一张 B 牌 60 块」定的 —— 钱能买牌，也能换成命，
// 两条路的价格得在同一个量级，玩家才有得选。
const EventDef kEvents[] = {
    // —— 回血 ——
    {
        "spring", "渗水的泉眼",
        "岩缝里渗出一股温热的液体，闻起来像铁锈，也可能只是铁锈。\n"
        "你身上还带着几处没结痂的口子。",
        { { "掬一口", EventAction::Heal, 14, 0 },
          { "接满水囊", EventAction::PayHeal, 34, 45 } }
    },

    // —— 邦布 ——
    //
    // 两个选项都是 GainRelic，具体是哪两只由 rollEventRelics 决定。
    // 标签写成「这一件 / 那一件」而不是邦布名：面板标题已经是名字了，
    // 按钮上再写一遍只会让两块字挤成一块。
    {
        "cache", "坍塌的补给箱",
        "半截箱子压在碎石底下，锁头早就锈断了。\n"
        "还能用的只剩两件东西，而你的背包只装得下一样。",
        { { "取走这一件", EventAction::GainRelic },
          { "取走那一件", EventAction::GainRelic } }
    },
};

const int kEventCount = static_cast<int>(sizeof(kEvents) / sizeof(kEvents[0]));

}

const std::vector<EventDef>& eventTable() {
    static const std::vector<EventDef> table(kEvents, kEvents + kEventCount);
    return table;
}

const EventDef* findEvent(const std::string& id) {
    if (id.empty()) {
        return nullptr;
    }
    // 从 eventTable() 里找，不直接遍历 kEvents —— 理由和 findRelic 一样：
    // 两处各持一份数据时，「查到的就是表里那一条」这种断言会莫名其妙地失败。
    for (const EventDef& def : eventTable()) {
        if (def.id == id) {
            return &def;
        }
    }
    return nullptr;
}

std::vector<std::string> rollEventRelics(std::uint32_t seed,
                                         const std::vector<std::string>& owned,
                                         int count) {
    std::vector<std::string> out;
    if (count <= 0) {
        return out;
    }

    // 可用池：八只邦布去掉已经拿到的。音擎是角色自带的，不在这里出现。
    // 建池逻辑和普通掉落、换乘节点共用一份（availableBangboos）——
    // 三处各写一遍，迟早有一处忘了踢掉音擎。
    std::vector<std::string> pool = availableBangboos(owned);
    if (pool.empty()) {
        return out;
    }

    // 洗一遍再按顺序取满。顺序仍然只由 seed 决定 ——
    // 不能出现「同一格两次进来看见不同邦布」。
    Rng rng(seed);
    rng.shuffle(pool);
    for (const std::string& id : pool) {
        if (static_cast<int>(out.size()) >= count) {
            break;
        }
        out.push_back(id);
    }

    return out;
}

bool eventOptionUsable(const RunState& run, const EventOption& opt,
                       const std::string& relicId) {
    switch (opt.action) {
        case EventAction::Heal:
            return run.alive() && run.hp() < run.maxHp();
        case EventAction::PayHeal:
            // 满血时就算钱够也不该收钱，所以血量要一起判。
            return run.alive() && run.hp() < run.maxHp() && run.coins() >= opt.cost;
        case EventAction::GainRelic:
            return !relicId.empty() && findRelic(relicId) != nullptr &&
                   !run.hasRelic(relicId);
    }
    return false;
}

std::string eventOptionBlockedReason(const RunState& run, const EventOption& opt,
                                     const std::string& relicId) {
    switch (opt.action) {
        case EventAction::Heal:
        case EventAction::PayHeal:
            if (run.hp() >= run.maxHp()) {
                return "生命已满，这一项没有意义";
            }
            if (opt.action == EventAction::PayHeal && run.coins() < opt.cost) {
                return "金币不足　·　需要 " + std::to_string(opt.cost) + " 枚";
            }
            return "现在不能选这一项";
        case EventAction::GainRelic:
            if (relicId.empty() || findRelic(relicId) == nullptr) {
                // 池子见底有两种原因，给的话不一样：
                // 八只全拿到了，还是这一格只抽得出这么几只。
                // 前者玩家能理解（我已经收齐了），后者会让他以为出了 bug。
                if (availableBangboos(run.relics()).empty()) {
                    return "已获得全部邦布　·　这里没有可拿的了";
                }
                return "这里已经没有能拿走的东西";
            }
            return "这只邦布你已经有了";
    }
    return "现在不能选这一项";
}

EventOutcome applyEventOption(RunState& run, const EventOption& opt,
                              const std::string& relicId) {
    EventOutcome out;

    switch (opt.action) {
        case EventAction::Heal: {
            if (!run.alive()) {
                return out;
            }
            const int before = run.hp();
            run.heal(opt.heal);
            out.healed = run.hp() - before;
            out.ok = true;
            out.message = (out.healed > 0)
                ? "生命恢复 " + std::to_string(out.healed)
                : "生命已满，什么也没发生";
            break;
        }

        case EventAction::PayHeal: {
            if (!run.alive()) {
                return out;
            }
            // 先判满血再判钱：顺序反过来的话，满血且没钱会报「金币不足」，
            // 那是一句错话 —— 真正的原因是不需要这笔治疗。
            if (run.hp() >= run.maxHp()) {
                out.message = "生命已满，不必再花这笔钱";
                return out;
            }
            if (!run.spendCoins(opt.cost)) {
                out.message = "金币不足";
                return out;
            }
            out.paid = opt.cost;
            const int before = run.hp();
            run.heal(opt.heal);
            out.healed = run.hp() - before;
            out.ok = true;
            out.message = "支付 " + std::to_string(out.paid) + " 金　·　生命恢复 " +
                          std::to_string(out.healed);
            break;
        }

        case EventAction::GainRelic: {
            const RelicDef* relic = findRelic(relicId);
            if (relic == nullptr) {
                return out;
            }
            if (!run.addRelic(relicId)) {
                out.message = "这件遗物你已经有了";
                return out;
            }
            out.relicId = relicId;
            out.ok = true;
            out.message = "拾得「" + relic->name + "」";
            break;
        }
    }

    return out;
}

}
