#include "scenes/RunContext.h"

#include "core/DebugFlags.h"

#include "cocos2d.h"

#include <ctime>
#include <vector>

USING_NS_CC;

namespace {

const char* kHistoryKey = "hollowtape.history.v1";

// 存档位。沙盘另开一个 key，不和正式局共用 ——
//
// 两格沙盘的 path 只有 0 / 1，正式局可能是任何下标。共用同一个 key 的话，
// 打开沙盘跑一次就把玩家正在打的那一局覆盖了，而他只是想来验一下界面。
// 分开之后：沙盘随便开、随便清，关掉开关，正式进度原样躺在那儿。
const char* kSaveKey = ht::kDebugTestArena ? "hollowtape.run.arena"
                                           : "hollowtape.run.v1";

ht::RunState& sharedRun() {
    static ht::RunState kRun;
    return kRun;
}

bool& sharedHasRun() {
    static bool kHasRun = false;
    return kHasRun;
}

std::vector<ht::RunRecord>& sharedHistory() {
    static std::vector<ht::RunRecord> kHistory;
    return kHistory;
}

bool& sharedHistoryLoaded() {
    static bool kLoaded = false;
    return kLoaded;
}

void clearDisk() {
    UserDefault::getInstance()->deleteValueForKey(kSaveKey);
    UserDefault::getInstance()->flush();
}

// 历史只在第一次用到时读盘。它是只读数据，没必要跟着每次 saveRun 走一遍。
// 读坏了就清空：一屏显示不出来的记录，比一屏乱码强。
void ensureHistoryLoaded() {
    if (sharedHistoryLoaded()) {
        return;
    }
    sharedHistoryLoaded() = true;

    const std::string text =
        UserDefault::getInstance()->getStringForKey(kHistoryKey, "");
    std::vector<ht::RunRecord> loaded;
    if (!ht::deserializeHistory(text, &loaded)) {
        sharedHistory().clear();
        UserDefault::getInstance()->deleteValueForKey(kHistoryKey);
        UserDefault::getInstance()->flush();
        return;
    }
    sharedHistory() = loaded;
}

void persistHistory() {
    UserDefault::getInstance()->setStringForKey(kHistoryKey,
                                                ht::serializeHistory(sharedHistory()));
    UserDefault::getInstance()->flush();
}

}

namespace RunContext {

ht::RunState& run() {
    return sharedRun();
}

bool hasRun() {
    return sharedHasRun();
}

void beginNewRun(ht::CharacterId ch) {
    const std::uint32_t seed = static_cast<std::uint32_t>(std::time(nullptr));
    // 角色由选人界面传进来。它同时决定起始牌组和后面所有发牌池（奖励、商店），
    // 所以是开局参数，不能等进了战斗再从牌组反推 —— 那时候牌组已经被玩家改过了。
    //
    // 只有调试路径会传 None（单卡验收之类），那时按 DebugFlags 里的数字开。
    if (ch == ht::CharacterId::None) {
        ch = static_cast<ht::CharacterId>(ht::kDebugCharacter);
    }
    sharedRun() = ht::RunState::newRun(seed, ch);
    // 调试期：第一关就是商店，不带钱进去只能看见一排点不动的灰卡，
    // 所以给一笔启动金币。DebugFlags.h 里关掉开关就恢复正常开局。
    if (ht::kDebugShopAtEntrance) {
        sharedRun().addCoins(ht::kDebugStartCoins);
    }
    // 单卡验收：牌组整个换成一张，地图和敌人一概不动。
    // 放在这里而不是 RunState::newRun，是为了不波及测试里那些 newRun 断言。
    if (ht::kDebugSingleCardDeck) {
        sharedRun().debugReplaceDeck({ ht::kDebugSingleCardId });
    }
    // 临时验收沙盘：把这一局的起手牌循环填到上限。
    //
    // 不能直接用 addCard 填 —— 那要走 8 次「合法牌判定」，而且到 22 就停，
    // 恰好是上限，看不出「满」和「差一张」的区别。这里一次性替换整副牌，
    // 8 张基础牌循环：8 → 16 → 22，最后一轮只取前 6 张。
    //
    // 用基础牌而不是随便塞 S 牌：满牌组换一张的时候，
    // 玩家得能一眼认出「我删掉的是哪一张、换进来的是哪一张」。
    if (ht::kDebugTestArena) {
        const std::vector<std::string> base = sharedRun().deck();
        std::vector<std::string> fat;
        if (!base.empty()) {
            while (static_cast<int>(fat.size()) < ht::RunState::kMaxDeckSize) {
                fat.push_back(base[fat.size() % base.size()]);
            }
        }
        sharedRun().debugReplaceDeck(fat);
    }
    sharedHasRun() = true;
    saveRun();
}

void saveRun() {
    if (!sharedHasRun()) {
        return;
    }
    UserDefault::getInstance()->setStringForKey(kSaveKey, sharedRun().serialize());
    UserDefault::getInstance()->flush();
}

void abandonRun() {
    sharedRun() = ht::RunState();
    sharedHasRun() = false;
    clearDisk();
}

void endRun(bool cleared, int finalHp) {
    if (!sharedHasRun()) {
        return;
    }

    // 先抄快照，再删档。抄的顺序就是显示的顺序（音擎在前，因为它开局就在身上）。
    ht::RunRecord rec;
    rec.cleared = cleared;
    rec.character = sharedRun().character();
    rec.steps = sharedRun().stepsTaken();
    rec.hp = finalHp;
    rec.maxHp = sharedRun().maxHp();
    rec.coins = sharedRun().coins();
    rec.deck = sharedRun().deck();
    rec.relics = sharedRun().relics();
    rec.time = static_cast<std::int64_t>(std::time(nullptr));

    ensureHistoryLoaded();
    ht::pushRecord(sharedHistory(), rec);
    persistHistory();

    sharedRun() = ht::RunState();
    sharedHasRun() = false;
    clearDisk();
}

const std::vector<ht::RunRecord>& history() {
    ensureHistoryLoaded();
    return sharedHistory();
}

void loadFromDisk() {
    const std::string text = UserDefault::getInstance()->getStringForKey(kSaveKey, "");

    ht::RunState loaded;
    if (text.empty() || !ht::RunState::deserialize(text, &loaded)) {
        sharedRun() = ht::RunState();
        sharedHasRun() = false;
        clearDisk();
        return;
    }

    // 已死的存档和已通关的存档都算「没有进行中的深潜」。
    if (!loaded.alive() || loaded.finished()) {
        sharedRun() = ht::RunState();
        sharedHasRun() = false;
        clearDisk();
        return;
    }

    // 算不出角色的档一律作废。
    //
    // 只有一种情况会走到这里：更早的版本里存在一套「通用牌组」（斩击 / 招架 /
    // 电弧横斩那 11 张），它不属于任何角色，读回来 character() 是 None。
    // 那套牌已经从游戏里删掉了 —— 继续跑下去，奖励池、专属遗物、敌人资源条
    // 都会查不到归属，等于在玩一个不存在的人。宁可让他重开一局。
    if (loaded.character() == ht::CharacterId::None) {
        sharedRun() = ht::RunState();
        sharedHasRun() = false;
        clearDisk();
        return;
    }

    sharedRun() = loaded;
    sharedHasRun() = true;
}

}
