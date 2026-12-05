#pragma once

#include "core/RunHistory.h"
#include "core/RunState.h"

namespace RunContext {

// 场景切换会销毁场景对象，所以跑图状态必须活在场景之外。
// 这是整个游戏里唯一的全局状态，别往里加第二个。
ht::RunState& run();
bool hasRun();

// 开一局新的。角色由选人界面传进来 —— 它同时决定起始牌组、起始音擎，
// 以及后面所有发牌池，所以必须在开局这一刻就定死，不能等进了战斗再反推。
//
// 传 None 时退回 DebugFlags::kDebugCharacter：这是给「单卡验收」这类调试路径留的，
// 正常流程（选人界面）永远传具体的人。
void beginNewRun(ht::CharacterId ch = ht::CharacterId::None);
void saveRun();
void abandonRun();

// 这一局到此为止，留下一条记录，然后删档。
//
// 只有「通关」和「阵亡」走这里 —— 主界面的「放弃当前进度」仍然用 abandonRun：
// 那是玩家自己把局丢掉，不是战绩。两者都删档，区别只在历史里留不留痕。
//
// finalHp 由调用方给：阵亡时是 0，通关时是真正带出去的那个数。
// 不在这里读 run.hp() 是因为战斗里的掉血还没写回跑图状态。
void endRun(bool cleared, int finalHp);

// 全部历史记录，最近的在前。第一次访问时从磁盘读一次。
const std::vector<ht::RunRecord>& history();

// 启动时读一次；存档坏了就当作没有存档，不让脏数据流进游戏。
void loadFromDisk();

}
