// Balance probe: play the whole ten-row map with a greedy bot.
// Not part of the game build - it only answers "is the new map too hard".
#include "core/Battle.h"
#include "core/CardTable.h"
#include "core/Economy.h"
#include "core/MapData.h"
#include "core/RelicTable.h"
#include "core/Rewards.h"
#include "core/RunState.h"
#include "core/Rng.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

using namespace ht;

namespace {

int pickCard(const Battle& battle) {
    const std::vector<CardDef>& hand = battle.hand();
    int best = -1;
    int bestScore = -1;
    for (int i = 0; i < static_cast<int>(hand.size()); ++i) {
        if (hand[i].cost > battle.energy()) {
            continue;
        }
        const ht::Effect* dmg = ht::effectOf(hand[i], ht::EffectKind::Damage);
        const ht::Effect* blk = ht::effectOf(hand[i], ht::EffectKind::Block);
        const ht::Effect* drw = ht::effectOf(hand[i], ht::EffectKind::Draw);
        const int score = (dmg ? dmg->amount : 0) * 2 + (blk ? blk->amount : 0) +
                          (drw ? drw->amount : 0);
        if (score > bestScore) {
            bestScore = score;
            best = i;
        }
    }
    return best;
}

int pickTarget(const Battle& battle) {
    int best = -1;
    int lowest = 1 << 30;
    for (int i = 0; i < static_cast<int>(battle.enemies().size()); ++i) {
        const EnemyState& foe = battle.enemies()[i];
        if (foe.alive && foe.hp < lowest) {
            lowest = foe.hp;
            best = i;
        }
    }
    return best;
}

bool fight(RunState& run, const MapNode& node, std::uint32_t seed) {
    Battle battle(run.maxHp(), run.deck(), buildRelicMods(run.relics()), seed);
    battle.setPlayerHp(run.hp());
    for (const FoeSpec& foe : node.foes) {
        battle.addEnemy(foe.name, foe.name, foe.hp, foe.attack, foe.guard, foe.cycle);
    }
    battle.startBattle();

    while (!battle.over() && battle.turn() <= 40) {
        int guard = 0;
        while (!battle.over() && guard++ < 40) {
            const int idx = pickCard(battle);
            if (idx < 0) {
                break;
            }
            battle.playCard(idx, pickTarget(battle));
        }
        if (battle.over()) {
            break;
        }
        battle.endTurn();
    }

    run.writeBackHp(battle.playerHp());
    return battle.won();
}

void afterWin(RunState& run, const MapNode& node, int index) {
    const std::uint32_t base = run.seed()
        + static_cast<std::uint32_t>(index + 1) * 104729u;

    run.addCoins(coinReward(node.kind, base + 13u));

    const std::string relic = rollRelicDrop(node.kind, base + 31u, run.relics());
    if (!relic.empty()) {
        run.addRelic(relic);
    }

    const std::vector<std::string> options =
        rollRewards(rewardPoolFor(node.kind), base + 7u, 3, run.character());
    if (!options.empty() && run.deckSize() < RunState::kMaxDeckSize) {
        run.addCard(options.front());
    }
}

void atRest(RunState& run, const MapNode& node) {
    // 低于六成血就回，否则锻牌。和玩家的直觉一致。
    if (run.hp() * 10 < run.maxHp() * 6) {
        run.heal(node.healAmount);
        return;
    }
    for (int i = 0; i < run.deckSize(); ++i) {
        if (run.canUpgrade(i)) {
            run.upgradeCard(i);
            return;
        }
    }
    run.heal(node.healAmount);
}

void atShop(RunState& run, int index) {
    const std::uint32_t seed = run.seed()
        + static_cast<std::uint32_t>(index + 1) * 104729u + 13u;
    const std::vector<ShopItem> stock = rollShopStock(seed, 3, run.character());
    for (const ShopItem& item : stock) {
        if (run.deckSize() >= RunState::kMaxDeckSize) {
            break;
        }
        if (run.coins() >= item.price && run.spendCoins(item.price)) {
            run.addCard(item.id);
            break;
        }
    }
}

// mode 0 = 随机走 / 1 = 总选最左边 / 2 = 总选最右边
int playOne(std::uint32_t seed, int mode, bool verbose) {
    RunState run = RunState::newRun(seed);
    const std::vector<MapNode>& nodes = mapNodes();
    Rng rng(seed ^ 0x9e3779b9u);

    int steps = 0;
    while (!run.nextOptions().empty() && steps < 30) {
        const std::vector<int> options = run.nextOptions();
        int index = options.front();
        if (mode == 0) {
            index = options[rng.range(0, static_cast<int>(options.size()) - 1)];
        } else if (mode == 2) {
            index = options.back();
        }

        run.enterNode(index);
        const MapNode& node = nodes[index];

        if (node.isCombat()) {
            if (!fight(run, node, seed + static_cast<std::uint32_t>(index) * 7919u)) {
                if (verbose) {
                    std::printf("  死在 %s（HP %d）\n", node.name.c_str(), run.hp());
                }
                return 0;
            }
            if (node.kind != NodeKind::Boss) {
                afterWin(run, node, index);
            }
        } else if (node.kind == NodeKind::Rest) {
            atRest(run, node);
        } else if (node.kind == NodeKind::Shop) {
            atShop(run, index);
        }

        if (verbose) {
            std::printf("  %-12s %-6s HP %2d/%2d  ◈%3d  牌%2d  遗物%d\n",
                        node.name.c_str(), node.kindLabel(),
                        run.hp(), run.maxHp(), run.coins(),
                        run.deckSize(), static_cast<int>(run.relics().size()));
        }

        run.completeNode();
        ++steps;
    }

    return run.finished() ? 1 : 0;
}

}

int main() {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif

    const int kRuns = 400;
    const char* names[3] = { "随机走", "总选最左", "总选最右" };

    std::printf("=== 十一层分叉图通关率（每档 %d 局）===\n", kRuns);
    for (int mode = 0; mode < 3; ++mode) {
        int wins = 0;
        for (int i = 0; i < kRuns; ++i) {
            wins += playOne(20261203u + static_cast<std::uint32_t>(i) * 7919u,
                            mode, false);
        }
        std::printf("  %-8s  %d / %d  = %.1f%%\n", names[mode], wins, kRuns,
                    100.0 * wins / kRuns);
    }

    std::printf("\n=== 一条完整路线（随机走，种子 20261203）===\n");
    playOne(20261203u, 0, true);

    return 0;
}
