#include "core/Battle.h"

#include <algorithm>

namespace ht {

namespace {

// 把「这个敌人此刻的状态」翻译成条件判定要的那几个布尔值。
// 手牌那一项在 condAt 里补 —— 它不属于敌人，但和敌人条件共用一个结构体。
inline CondState condOfEnemy(const EnemyState& foe) {
    CondState state;
    state.targetStunned = foe.isStunned();
    state.targetHasEmber = foe.ember > 0;
    state.targetStaggerAboveHalf = staggerAboveHalf(foe.stagger, foe.staggerThreshold);
    return state;
}

}

CondState Battle::condAt(int index) const {
    CondState state;
    if (index >= 0 && index < static_cast<int>(_enemies.size())) {
        state = condOfEnemy(_enemies[index]);
    }
    // 手牌里还有没有能推条的牌。判的是「此刻的手牌」，牌在结算前就已经离手，
    // 所以正在打出的这一张不在里面 —— 送客的条件因此永远不会被自己点亮。
    const PlayerState& p = _players[_activePlayer];
    bool hasStagger = false;
    for (const CardDef& card : p.hand) {
        if (isStaggerCard(card)) {
            hasStagger = true;
            break;
        }
    }
    state.handNoStaggerCard = !hasStagger;
    return state;
}

Battle::Battle(int playerMaxHp, const std::vector<std::string>& deckIds,
               const RelicMods& mods, std::uint32_t seed)
    : Battle(std::vector<int>{playerMaxHp},
             std::vector<std::vector<std::string>>{deckIds},
             std::vector<RelicMods>{mods}, seed) {}

Battle::Battle(const std::vector<int>& playerMaxHps,
               const std::vector<std::vector<std::string>>& deckIds,
               const std::vector<RelicMods>& mods, std::uint32_t seed)
    : _rng(seed) {
    // 每回合的手牌数和能量都是常数。以前可以由遗物直接改，
    // 现在八只邦布只做「一次性护盾 / 周期回能」这类加法，不动这两个底数 ——
    // 底数一变，整局的手感就跟着变，那不该是一只邦布能决定的事。
    // 这两个底数落在 PlayerState 的默认值（handSize=5 / energyPerTurn=3）上。

    const std::size_t n = playerMaxHps.size();
    _players.resize(n);
    _endedThisRound.assign(n, 0);
    for (std::size_t i = 0; i < n; ++i) {
        PlayerState& p = _players[i];
        p.maxHp = playerMaxHps[i];
        p.hp = playerMaxHps[i];

        if (i < mods.size()) {
            p.mods = mods[i];
        }

        if (i < deckIds.size()) {
            for (const std::string& id : deckIds[i]) {
                if (const CardDef* def = findCard(id)) {
                    p.drawPile.push_back(*def);
                }
            }
            _rng.shuffle(p.drawPile);

            // 流派要在洗牌之前从原始牌组算 —— 洗牌不影响统计，但放在这里更清楚：
            // 它描述的是「这一局带进来的是什么」，跟抽牌顺序无关。
            // 用 focusOfDeck 而不是本地再推一遍：商店和遗物掉落也要认同一个结果。
            p.focus = focusOfDeck(deckIds[i]);
        }
    }
}

void Battle::addEnemy(const std::string& id, const std::string& name, int hp,
                      int attack, int guard, int cycle, int staggerThreshold,
                      bool aoe) {
    EnemyState foe;
    foe.id = id;
    foe.name = name;
    foe.hp = hp;
    foe.maxHp = hp;
    foe.attack = attack;
    foe.guard = guard;
    foe.cycle = (cycle < 1) ? 1 : cycle;
    foe.aoe = aoe;
    // 0 表示「没指定档位」，按小怪处理。精英和首领在 MapData 里显式写条长 ——
    // 档位是关卡数据的一部分，战斗规则不该反过来按血量去猜它是哪一档。
    foe.staggerThreshold = (staggerThreshold > 0) ? staggerThreshold : kStaggerBarNormal;
    _enemies.push_back(foe);
}

void Battle::setPlayerHp(int hp, int playerIndex) {
    PlayerState& p = _players[playerIndex];
    p.hp = std::max(0, std::min(hp, p.maxHp));
}

void Battle::startBattle() {
    _turn = 1;
    _activePlayer = 0;
    for (int i = 0; i < static_cast<int>(_enemies.size()); ++i) {
        planIntent(i);
    }
    beginRound();

    // 鲨牙布的开场护盾。必须放在 beginRound 之后 ——
    // 护盾在每回合开头清零，给早了当场就被抹掉，等于这件邦布不存在。
    // 也正因为给在这里而不是 startTurn 里，它只在第一回合有，之后不再补。
    if (!over()) {
        for (std::size_t i = 0; i < _players.size(); ++i) {
            PlayerState& pl = _players[i];
            if (pl.mods.startBlock > 0) {
                pl.block += pl.mods.startBlock;
                pushEvent(EventType::Block, kPlayerTarget, pl.mods.startBlock,
                          "鲨牙布 +" + std::to_string(pl.mods.startBlock),
                          static_cast<int>(i));
            }
        }
    }
}

void Battle::beginRound() {
    // 每个还活着的玩家各抽各的牌、各回各的能量。
    // 双人时这里就是「两个人都摸牌」，单人时是「唯一那个玩家摸牌」—— 同一条路径。
    for (int i = 0; i < static_cast<int>(_players.size()); ++i) {
        if (_players[i].hp <= 0) {
            continue;
        }
        _activePlayer = i;
        startTurn();
    }
    _activePlayer = 0;
}

void Battle::startTurn() {
    PlayerState& p = _players[_activePlayer];
    p.energy = p.energyPerTurn;
    p.block = 0;

    // 「第 N 回合」一条就够。双人时每个玩家都要重置能量和手牌，
    // 但回合数是这一轮共用的，让两个人都报一次会在界面上刷两条一样的字。
    if (_activePlayer == 0) {
        pushEvent(EventType::TurnStart, kPlayerTarget, _turn,
                  "第 " + std::to_string(_turn) + " 回合");
    }

    // 超级杰克：第 3、6、9… 回合额外回能。
    // 放在能量重置之后，否则这 1 点会被 _energy = 3 直接覆盖掉。
    // 用取模而不是计数器：回合数本来就是这一场唯一的时钟，
    // 再存一个「下次哪回合给」的字段只会多一个会写坏的状态。
    if (p.mods.cycleEnergy > 0 && p.mods.cycleTurns > 0 &&
        _turn % p.mods.cycleTurns == 0) {
        p.energy += p.mods.cycleEnergy;
        pushEvent(EventType::Energy, kPlayerTarget, p.mods.cycleEnergy,
                  "超级杰克 +" + std::to_string(p.mods.cycleEnergy));
    }

    if (p.mods.turnHeal > 0) {
        healPlayer(p.mods.turnHeal);
    }

    drawCards(p.handSize);
}

void Battle::drawCards(int count) {
    PlayerState& p = _players[_activePlayer];
    int drawn = 0;

    for (int i = 0; i < count; ++i) {
        if (p.drawPile.empty()) {
            if (p.discardPile.empty()) {
                break;
            }
            p.drawPile = p.discardPile;
            p.discardPile.clear();
            _rng.shuffle(p.drawPile);
            pushEvent(EventType::Log, kPlayerTarget, 0, "弃牌堆洗回牌库");
        }
        p.hand.push_back(p.drawPile.back());
        p.drawPile.pop_back();
        ++drawn;
    }

    if (drawn > 0) {
        pushEvent(EventType::Draw, kPlayerTarget, drawn, "抽 " + std::to_string(drawn) + " 张");
    }
}

int Battle::firstAliveEnemy() const {
    for (int i = 0; i < static_cast<int>(_enemies.size()); ++i) {
        if (_enemies[i].alive) {
            return i;
        }
    }
    return -1;
}

int Battle::keywordMod(Keyword keyword, int playerIndex) const {
    const int slot = static_cast<int>(keyword);
    if (slot < 0 || slot >= static_cast<int>(Keyword::Count)) {
        return 0;
    }
    return _players[playerIndex].keywordMod[slot];
}

int Battle::effectiveCost(const CardDef& card, int playerIndex) const {
    // X 费牌没有「降费」这回事：它吃的就是全部能量，减一费没有意义。
    if (card.cost == kCostX) {
        return kCostX;
    }
    const Effect* cut = effectOf(card, EffectKind::CostPerEmberBurst);
    if (cut == nullptr || cut->amount <= 0) {
        return card.cost;
    }
    const int reduced = card.cost - cut->amount * _players[playerIndex].emberBursts;
    return reduced < 0 ? 0 : reduced;
}

bool Battle::condNow(EffectCond cond) const {
    switch (cond) {
        case EffectCond::Always:
            return true;
        case EffectCond::KillThisCard:
            return _killedThisCard;
        case EffectCond::HandNoStaggerCard: {
            const PlayerState& p = _players[_activePlayer];
            for (const CardDef& card : p.hand) {
                if (isStaggerCard(card)) {
                    return false;
                }
            }
            return true;
        }
        default:
            // 需要具体某个敌人的条件（若失衡、若有烬痕……）落在不指向敌人的效果上，
            // 没有可判的对象，一律当不成立 —— 漏写的牌会安静地少生效，不会白送。
            return false;
    }
}

int Battle::outgoingDamage(int rawPerHit, bool targetStunned, bool fromCombo,
                           int playerIndex) const {
    // 云霓孤光：每打出一张连击牌，之后连击牌的每一段伤害 +1。
    // 加在 attackBonus 旁边而不是另算一条路径，是因为它对每段生效、吃倒地增伤、
    // 也吃护盾 —— 和遗物的攻击加成性质完全一样，只是来源不同。
    //
    // 非连击牌不吃（fromCombo 由调用方按 card.keyword 传），所以快剑、斩妄开天、
    // 归尘都不会被这条被动抬起来。这一点必须由调用方声明，不能让这里去猜
    // 「现在在结算哪张牌」—— 同一段代码也会被条件伤害、未来的中立伤害源调用。
    const PlayerState& p = _players[playerIndex];
    const int ramp = fromCombo ? p.comboRamp : 0;
    const int withRelic = rawPerHit + p.mods.attackBonus + ramp;
    if (!targetStunned || withRelic <= 0) {
        return withRelic;
    }
    // 向下取整：5 点变 7 点（7.5 落成 7）。多段伤害时每段各取整，
    // 少掉的那零点几是故意不补的 —— 补成「总量按 1.5 再分」会让连击流
    // 只靠增伤就白赚一两点，跟「+50%」这个说法对不上。
    return withRelic * (100 + kStaggerDamageBonusPct) / 100;
}

bool Battle::playCard(int handIndex, int targetIndex, int playerIndex) {
    if (over()) {
        return false;
    }

    // 谁在出这张牌。单机（含全部旧测试）传 -1，等价于「唯一那个玩家」。
    // 双人时由调用方传自己的下标；同一轮里已经结束回合的人不许再出。
    const int actor = (playerIndex < 0) ? _activePlayer : playerIndex;
    if (actor < 0 || actor >= static_cast<int>(_players.size())) {
        return false;
    }
    if (_players[actor].hp <= 0 || hasEndedTurn(actor)) {
        return false;
    }

    // 从这里往下全部按 _activePlayer 索引 —— 把「动作发起人」写进它，
    // 出牌这条链路上的规则代码一行都不用改（事件归属、能量、手牌、流派强度都跟着走）。
    _activePlayer = actor;

    PlayerState& p = _players[_activePlayer];

    if (handIndex < 0 || handIndex >= static_cast<int>(p.hand.size())) {
        return false;
    }

    const CardDef card = p.hand[handIndex];

    // —— 费用 ——
    // X 费牌吃掉当前全部能量，付出去多少就是多少，这个数同时是「连击 X」的 X。
    // 一点能量都没有时不让打：付 0 换 0 段，等于白扔一张牌，还白占一次出牌机会。
    //
    // 非 X 费用走 effectiveCost：晦尽那种「本场每结算一次 -1 费」的牌，
    // 卡面写 4、这一局打到第三发时其实只要 1。判定只能有一个来源，
    // 否则手牌显示 3、实际扣 4 这种事迟早会发生。
    const int cost = effectiveCost(card, _activePlayer);
    int paid = 0;
    if (card.cost == kCostX) {
        if (p.energy <= 0) {
            return false;
        }
        paid = p.energy;
    } else {
        if (cost > p.energy) {
            return false;
        }
        paid = cost;
    }

    // 选目标这件事只有在「单体伤害类」卡上才成立。
    // AoE 会自己扫全场，纯防御/抽牌卡根本不需要目标。
    const bool targeted = needsTarget(card);
    if (targeted) {
        if (targetIndex < 0 || targetIndex >= static_cast<int>(_enemies.size())) {
            return false;
        }
        if (!_enemies[targetIndex].alive) {
            return false;
        }
    } else if (card.aoe && firstAliveEnemy() < 0) {
        return false;
    }

    pushEvent(EventType::Log, kPlayerTarget, 0, "打出 " + card.name);

    if (paid > 0) {
        p.energy -= paid;
        pushEvent(EventType::Energy, kPlayerTarget, -paid,
                  "能量 -" + std::to_string(paid));
    }

    // 先离手，再结算。
    // 抽牌效果如果排在伤害前面，抽进来的新牌会把手牌下标往后挤 —— 以前的做法是
    // 所有效果算完之后才 erase，所以只能把抽牌硬性排在列表最后。现在牌先离开手牌，
    // 效果列表怎么写顺序都不会误删别的牌。
    //
    // card 是副本，erase 之后继续拿它结算，不会变成悬空引用。
    p.hand.erase(p.hand.begin() + handIndex);
    p.discardPile.push_back(card);

    // 失衡牌计数：离手就算「打出去了」，结算在这一句之后。
    if (isStaggerCard(card)) {
        ++p.staggerCardsPlayed;
    }

    // 这一张牌的三个「一次性」状态，出牌前清零。
    _burstsThisCard = 0;
    _killedThisCard = false;
    _engineFiredThisCard = false;

    // 条件判定的快照：按「这张牌打出去之前」的状态算。
    std::vector<CondState> condSnapshot;
    condSnapshot.reserve(_enemies.size());
    for (int i = 0; i < static_cast<int>(_enemies.size()); ++i) {
        condSnapshot.push_back(condAt(i));
    }

    for (const Effect& effect : card.effects) {
        applyEffect(card, effect, targetIndex, paid, condSnapshot);
    }

    // 结算计数：这一张牌里真的收过烬痕，才记一票。
    if (_burstsThisCard > 0) {
        ++p.emberBursts;
    }
    _burstsThisCard = 0;

    // 云霓孤光叠层：这张牌结算完之后才算一层，所以它自己不吃自己那一层。
    if (card.keyword == Keyword::Combo && p.comboRamp < p.mods.comboRampCap) {
        ++p.comboRamp;
    }

    return true;
}

void Battle::applyEffect(const CardDef& card, const Effect& effect, int targetIndex,
                         int paidEnergy, const std::vector<CondState>& cond) {
    PlayerState& p = _players[_activePlayer];

    switch (effect.kind) {
        case EffectKind::Damage: {
            // 连击：同一张牌连续打 N 段，每一段单独扣护盾、单独飘字。
            int hits = effectHits(effect, paidEnergy);

            // 「照影」加的是连击次数，所以只有带连击关键字的牌参与修正。
            if (hits > 0 && card.keyword == Keyword::Combo) {
                hits = comboHitsWithMod(hits, p.keywordMod[static_cast<int>(Keyword::Combo)]);
            }

            // 这张牌会不会在敌人身上留烬痕。
            const bool emberSource = (card.keyword == Keyword::Ember);

            // 同一张牌的所有段共用这两个身份，提到循环外算一次。
            const bool comboSource = (card.keyword == Keyword::Combo);

            if (hits <= 0) {
                pushEvent(EventType::Log, kPlayerTarget, 0,
                          card.name + " 段数为 0，未造成伤害");
            }

            // 送客：条件不成立时牌照样打出去，但一点伤害都没有。
            if (effect.cond == EffectCond::HandNoStaggerCard && hits > 0 &&
                !cond.empty() && !cond[0].handNoStaggerCard) {
                pushEvent(EventType::Log, kPlayerTarget, 0,
                          card.name + " 手牌中仍有失衡牌，未造成伤害");
            }

            for (int h = 0; h < hits; ++h) {
                if (card.aoe) {
                    const int count = static_cast<int>(_enemies.size());
                    bool struck = false;
                    for (int i = 0; i < count; ++i) {
                        if (!_enemies[i].alive) {
                            continue;
                        }
                        if (!isConditionMet(effect.cond, cond[i])) {
                            continue;
                        }
                        dealDamageToEnemy(i, outgoingDamage(effect.amount, _enemies[i].isStunned(),
                                                            comboSource, _activePlayer),
                                          emberSource);
                        struck = true;
                    }
                    if (!struck) {
                        break;
                    }
                } else {
                    if (targetIndex < 0 || targetIndex >= static_cast<int>(_enemies.size()) ||
                        !_enemies[targetIndex].alive) {
                        break;
                    }
                    if (!isConditionMet(effect.cond, cond[targetIndex])) {
                        break;
                    }
                    dealDamageToEnemy(targetIndex,
                                      outgoingDamage(effect.amount,
                                                     _enemies[targetIndex].isStunned(),
                                                     comboSource, _activePlayer),
                                      emberSource);
                }
            }
            break;
        }

        case EffectKind::Block:
            if (condNow(effect.cond)) {
                gainBlock(effect.amount);
            }
            break;

        case EffectKind::Stagger: {
            // 失衡点数吃本场的关键字修正。
            int amount = effect.amount;
            if (card.keyword == Keyword::Stagger) {
                amount = staggerAmountWithMod(amount,
                                              p.keywordMod[static_cast<int>(Keyword::Stagger)]);
            }
            if (amount <= 0) {
                break;
            }

            if (card.aoe) {
                const int count = static_cast<int>(_enemies.size());
                for (int i = 0; i < count; ++i) {
                    if (_enemies[i].alive && isConditionMet(effect.cond, cond[i])) {
                        addStagger(i, amount);
                    }
                }
            } else if (targetIndex >= 0 && targetIndex < static_cast<int>(_enemies.size()) &&
                       _enemies[targetIndex].alive &&
                       isConditionMet(effect.cond, cond[targetIndex])) {
                addStagger(targetIndex, amount);
            }
            break;
        }

        case EffectKind::StaggerPct: {
            // 石头：推条量按目标自己的条长算，所以必须逐个敌人分别求值。
            if (card.aoe) {
                const int count = static_cast<int>(_enemies.size());
                for (int i = 0; i < count; ++i) {
                    if (_enemies[i].alive && isConditionMet(effect.cond, cond[i])) {
                        addStagger(i, staggerPctAmount(_enemies[i].staggerThreshold,
                                                       effect.amount));
                    }
                }
            } else if (targetIndex >= 0 && targetIndex < static_cast<int>(_enemies.size()) &&
                       _enemies[targetIndex].alive &&
                       isConditionMet(effect.cond, cond[targetIndex])) {
                addStagger(targetIndex, staggerPctAmount(_enemies[targetIndex].staggerThreshold,
                                                         effect.amount));
            }
            break;
        }

        case EffectKind::ForceStagger: {
            // 「无论现在什么状态，强制打满」。
            if (card.aoe) {
                const int count = static_cast<int>(_enemies.size());
                for (int i = 0; i < count; ++i) {
                    if (_enemies[i].alive) {
                        breakStagger(i);
                    }
                }
            } else if (targetIndex >= 0 && targetIndex < static_cast<int>(_enemies.size()) &&
                       _enemies[targetIndex].alive) {
                breakStagger(targetIndex);
            }
            break;
        }

        case EffectKind::ExtendStagger: {
            // 只对「已经倒地」的目标有意义。
            const int extra = (effect.amount > 0) ? effect.amount : 1;

            if (card.aoe) {
                const int count = static_cast<int>(_enemies.size());
                for (int i = 0; i < count; ++i) {
                    if (_enemies[i].alive && _enemies[i].isStunned()) {
                        _enemies[i].stunTurns += extra;
                        pushEvent(EventType::Stunned, i, _enemies[i].stunTurns,
                                  _enemies[i].name + " 倒地 +" + std::to_string(extra));
                    }
                }
            } else if (targetIndex >= 0 && targetIndex < static_cast<int>(_enemies.size()) &&
                       _enemies[targetIndex].alive && _enemies[targetIndex].isStunned()) {
                _enemies[targetIndex].stunTurns += extra;
                pushEvent(EventType::Stunned, targetIndex, _enemies[targetIndex].stunTurns,
                          _enemies[targetIndex].name + " 倒地 +" + std::to_string(extra));
            }
            break;
        }

        case EffectKind::EmberBurst: {
            // 群体结算时每只各算各的烬痕。
            if (card.aoe) {
                const int count = static_cast<int>(_enemies.size());
                for (int i = 0; i < count; ++i) {
                    if (_enemies[i].alive && isConditionMet(effect.cond, cond[i])) {
                        applyEmberBurst(i, effect.amount);
                    }
                }
            } else if (targetIndex >= 0 && targetIndex < static_cast<int>(_enemies.size()) &&
                       _enemies[targetIndex].alive &&
                       isConditionMet(effect.cond, cond[targetIndex])) {
                applyEmberBurst(targetIndex, effect.amount);
            }
            break;
        }

        case EffectKind::Draw:
            // 条件走 condNow 而不是快照：抽牌/回能这类效果不指向敌人。
            if (condNow(effect.cond)) {
                drawCards(effect.amount);
            }
            break;

        case EffectKind::DamageFromStaggerPct: {
            // 按目标自己的失衡值取 amount%，走真伤通道。
            const int count = static_cast<int>(_enemies.size());
            for (int i = 0; i < count; ++i) {
                EnemyState& foe = _enemies[i];
                if (!foe.alive || !isConditionMet(effect.cond, cond[i])) {
                    continue;
                }
                const int dmg = foe.stagger * effect.amount / 100;
                if (dmg <= 0) {
                    pushEvent(EventType::Log, i, 0,
                              foe.name + " 没有失衡积累，这一下没有伤害");
                    continue;
                }
                dealTrueDamage(i, dmg, "真伤 -" + std::to_string(dmg));
                if (foe.alive) {
                    applyBigHitBonus(i, dmg);
                }
                if (!foe.alive) {
                    pushEvent(EventType::EnemyDied, i, 0, foe.name + " 消散");
                }
            }
            break;
        }

        case EffectKind::BlockFromTargetStagger: {
            // 护盾 = 目标当前的失衡值。
            if (targetIndex < 0 || targetIndex >= static_cast<int>(_enemies.size())) {
                break;
            }
            EnemyState& foe = _enemies[targetIndex];
            if (!foe.alive || !isConditionMet(effect.cond, cond[targetIndex])) {
                break;
            }
            if (foe.stagger <= 0) {
                pushEvent(EventType::Log, kPlayerTarget, 0,
                          foe.name + " 没有失衡积累，未获得护盾");
                break;
            }
            gainBlock(foe.stagger);
            break;
        }

        case EffectKind::EnergyPerHalfStaggered: {
            // 数「场上失衡过半的敌人」。
            int half = 0;
            for (const EnemyState& foe : _enemies) {
                if (foe.alive && staggerAboveHalf(foe.stagger, foe.staggerThreshold)) {
                    ++half;
                }
            }
            const int gain = half + effect.amount;
            if (gain > 0) {
                p.energy += gain;
                pushEvent(EventType::Energy, kPlayerTarget, gain,
                          "能量 +" + std::to_string(gain));
            } else {
                pushEvent(EventType::Log, kPlayerTarget, 0, "场上没有失衡过半的敌人");
            }
            break;
        }

        case EffectKind::DamagePerStaggerCardPlayed: {
            // 伤害 = 本场打出过的失衡牌数 × amount。
            if (targetIndex < 0 || targetIndex >= static_cast<int>(_enemies.size())) {
                break;
            }
            if (!_enemies[targetIndex].alive ||
                !isConditionMet(effect.cond, cond[targetIndex])) {
                break;
            }
            const int raw = p.staggerCardsPlayed * effect.amount;
            if (raw <= 0) {
                pushEvent(EventType::Log, kPlayerTarget, 0,
                          "本场还没打出过失衡牌，这一下没有伤害");
                break;
            }
            dealDamageToEnemy(targetIndex,
                              outgoingDamage(raw, _enemies[targetIndex].isStunned(), false,
                                             _activePlayer),
                              false);
            break;
        }

        case EffectKind::ReduceStagger: {
            // 全卡表唯一一条让条往回退的效果。
            if (effect.amount <= 0) {
                break;
            }
            const int count = static_cast<int>(_enemies.size());
            for (int i = 0; i < count; ++i) {
                EnemyState& foe = _enemies[i];
                if (!foe.alive || !isConditionMet(effect.cond, cond[i])) {
                    continue;
                }
                if (foe.isStunned()) {
                    pushEvent(EventType::Log, i, 0, foe.name + " 已倒地，失衡条不受影响");
                    continue;
                }
                if (foe.stagger <= 0) {
                    continue;
                }
                foe.stagger = std::max(0, foe.stagger - effect.amount);
                pushEvent(EventType::Stagger, i, -effect.amount,
                          "失衡 " + std::to_string(foe.stagger) + "/" +
                          std::to_string(foe.staggerThreshold));
            }
            break;
        }

        case EffectKind::Heal:
            if (condNow(effect.cond)) {
                healPlayer(effect.amount);
            }
            break;

        case EffectKind::Energy:
            if (condNow(effect.cond) && effect.amount > 0) {
                p.energy += effect.amount;
                pushEvent(EventType::Energy, kPlayerTarget, effect.amount,
                          "能量 +" + std::to_string(effect.amount));
            }
            break;

        case EffectKind::SelfDamage: {
            // 自伤是「这张牌的价格」，所以直接扣血。
            if (effect.amount <= 0) {
                break;
            }
            const int before = p.hp;
            p.hp = std::max(0, p.hp - effect.amount);
            pushEvent(EventType::Damage, kPlayerTarget, before - p.hp,
                      card.name + " 自伤 -" + std::to_string(before - p.hp));
            break;
        }

        case EffectKind::KeywordMod: {
            // 默认作用对象是这张牌自己的流派。
            const Keyword own = (effect.keyword != Keyword::None) ? effect.keyword : card.keyword;
            const int slot = static_cast<int>(own);
            if (own == Keyword::None || slot < 0 || slot >= static_cast<int>(Keyword::Count)) {
                break;
            }
            if (effect.amount == 0) {
                break;
            }
            p.keywordMod[slot] += effect.amount;
            pushEvent(EventType::Log, kPlayerTarget, effect.amount,
                      std::string(keywordName(own)) +
                      (effect.amount >= 0 ? " +" : " ") + std::to_string(effect.amount));
            break;
        }

        // —— 烬痕流派的四个「直接动烬痕」的动作 ——

        case EffectKind::AddEmber: {
            // 无畏驰援：写死的点数，不看伤害、不看护盾。
            if (effect.amount <= 0 || targetIndex < 0 ||
                targetIndex >= static_cast<int>(_enemies.size())) {
                break;
            }
            EnemyState& foe = _enemies[targetIndex];
            if (!foe.alive || !isConditionMet(effect.cond, cond[targetIndex])) {
                break;
            }
            const int room = foe.maxHp - foe.ember;
            if (room <= 0) {
                pushEvent(EventType::Log, targetIndex, 0, foe.name + " 的烬痕已满");
                break;
            }
            const int gain = std::min(effect.amount, room);
            foe.ember += gain;
            pushEvent(EventType::Ember, targetIndex, gain,
                      "烬痕 +" + std::to_string(gain));
            break;
        }

        case EffectKind::DoubleEmber: {
            // 曦生：把已经攒下的量放大。
            if (targetIndex < 0 || targetIndex >= static_cast<int>(_enemies.size())) {
                break;
            }
            EnemyState& foe = _enemies[targetIndex];
            if (!foe.alive || !isConditionMet(effect.cond, cond[targetIndex])) {
                break;
            }
            if (foe.ember <= 0) {
                pushEvent(EventType::Log, targetIndex, 0,
                          foe.name + " 没有烬痕，翻倍没有效果");
                break;
            }
            const int before = foe.ember;
            foe.ember = std::min(foe.maxHp, foe.ember * 2);
            pushEvent(EventType::Ember, targetIndex, foe.ember - before,
                      "烬痕 " + std::to_string(before) + " → " + std::to_string(foe.ember));
            break;
        }

        case EffectKind::ClearEmber: {
            // 此愿：把账本撕掉，不换成伤害。
            int cleared = 0;
            const int count = static_cast<int>(_enemies.size());
            for (int i = 0; i < count; ++i) {
                EnemyState& foe = _enemies[i];
                if (!foe.alive || foe.ember <= 0 || !isConditionMet(effect.cond, cond[i])) {
                    continue;
                }
                cleared += foe.ember;
                foe.ember = 0;
                pushEvent(EventType::Ember, i, 0, "烬痕清零");
            }
            if (cleared <= 0) {
                pushEvent(EventType::Log, kPlayerTarget, 0, "场上没有烬痕可清");
            }
            break;
        }

        case EffectKind::DamagePerEmberBurst: {
            // 永昼之炬：基础伤害 + 每结算一次的增量。
            if (targetIndex < 0 || targetIndex >= static_cast<int>(_enemies.size())) {
                break;
            }
            EnemyState& foe = _enemies[targetIndex];
            if (!foe.alive || !isConditionMet(effect.cond, cond[targetIndex])) {
                break;
            }
            const int raw = effect.amount + effect.amount2 * p.emberBursts;
            if (raw <= 0) {
                break;
            }
            dealDamageToEnemy(targetIndex,
                              outgoingDamage(raw, foe.isStunned(), false, _activePlayer),
                              card.keyword == Keyword::Ember);
            break;
        }

        case EffectKind::BlockPerEmberBurst: {
            // 长暗终焉：基础护盾 + 每结算一次的增量。
            const int raw = effect.amount + effect.amount2 * p.emberBursts;
            if (raw > 0 && condNow(effect.cond)) {
                gainBlock(raw);
            }
            break;
        }

        case EffectKind::CostPerEmberBurst:
            // 空分支：它不产生任何结算动作，只在 effectiveCost() 里被读。
            break;
    }
}

void Battle::endTurn(int playerIndex) {
    if (over()) {
        return;
    }

    // 谁在收手。单机传 -1（等于 0），双人传自己的下标。
    const int actor = (playerIndex < 0) ? _activePlayer : playerIndex;
    if (actor < 0 || actor >= static_cast<int>(_players.size())) {
        return;
    }
    // 已经收过手的人再点一次「结束回合」不该有任何副作用 ——
    // 否则全员收手那一刻会把他的手牌再弃一遍，牌数越打越多。
    if (_endedThisRound[actor]) {
        return;
    }

    _activePlayer = actor;
    _endedThisRound[actor] = 1;

    // 手牌这里先不动。
    //
    // 旧写法是「自己一收手就把手牌塞进弃牌堆」。单机看不出来 —— 一个人结束就是
    // 全员结束，同一帧里立刻又把新牌抽回手上。双人时不一样：「我结束了、队友还在
    // 打」可能有几秒，那几秒里我这半边的牌会整片消失，看起来像误操作。
    // 所以清手牌挪到全员收手那一刻（下面），这段时间手牌留在手上，由视图压暗。
    //
    // 还有人没收手：让他继续出牌，敌人不动。
    for (int i = 0; i < static_cast<int>(_endedThisRound.size()); ++i) {
        if (_players[i].hp > 0 && !_endedThisRound[i]) {
            return;
        }
    }

    // 全员收手，这一轮才真正收尾：所有手牌一次性进弃牌堆。
    // 放在这里而不是各人收手时立刻清，理由见上；单机只有一个玩家，
    // 一个玩家结束就是全员结束，弃牌时机与旧版逐字节一致。
    // 死人的手牌也一起弃掉：没人会再抽它，留着只会让弃牌堆计数越算越糊涂。
    for (PlayerState& pl : _players) {
        for (const CardDef& card : pl.hand) {
            pl.discardPile.push_back(card);
        }
        pl.hand.clear();
    }

    // 狮耶在敌人行动之前结算。放在 resolveEnemies 之前不是为了赶时间，
    // 是为了「如果它把最后一只打死，玩家这一回合就不该再挨打」。
    endTurnTrueDamage();
    if (over()) {
        return;
    }

    resolveEnemies();
    if (over()) {
        return;
    }

    ++_turn;

    // 新的一轮：所有人重新抽牌、回能，「已收手」标记全部清零。
    for (std::size_t i = 0; i < _endedThisRound.size(); ++i) {
        _endedThisRound[i] = 0;
    }
    beginRound();
}

bool Battle::hasEndedTurn(int playerIndex) const {
    if (playerIndex < 0 || playerIndex >= static_cast<int>(_endedThisRound.size())) {
        return true;   // 下标非法当作「已经收手」，免得调用方误判成能出牌
    }
    // 倒下的人等同于「这一轮已经收手」：他没有牌可出，也不该挡住另一个人
    // 结束回合 —— 否则双人里队友一死，活着那个点结束就永远推不进敌人回合。
    if (_players[playerIndex].hp <= 0) {
        return true;
    }
    return _endedThisRound[playerIndex] != 0;
}

void Battle::endTurnTrueDamage() {
    // 每个玩家的狮耶各结算一次（双人合作时两边可能各带一只）。
    // 倒下的人不再结算：他的回合已经不存在了，遗物不该替他继续打伤害。
    for (std::size_t pi = 0; pi < _players.size(); ++pi) {
        const PlayerState& p = _players[pi];
        if (p.hp <= 0) {
            continue;
        }
        if (p.mods.endTurnTrue <= 0) {
            continue;
        }

        // 还活着的敌人里随机挑一只。
        std::vector<int> alive;
        for (int i = 0; i < static_cast<int>(_enemies.size()); ++i) {
            if (_enemies[i].alive) {
                alive.push_back(i);
            }
        }
        if (alive.empty()) {
            return;
        }

        const int pick = alive[_rng.range(0, static_cast<int>(alive.size()) - 1)];
        dealTrueDamage(pick, p.mods.endTurnTrue,
                       "狮耶 -" + std::to_string(p.mods.endTurnTrue));
    }
}

bool Battle::over() const {
    return defeated() || won();
}

bool Battle::won() const {
    // 先确认还有人站着，再看敌人。顺序无所谓，写在一起只是为了读起来顺：
    // 「人都倒了」在这种局面下不可能算赢，哪怕怪也被同归于尽了。
    bool anyAlive = false;
    for (const PlayerState& p : _players) {
        if (p.hp > 0) {
            anyAlive = true;
            break;
        }
    }
    if (!anyAlive) {
        return false;
    }
    for (const EnemyState& foe : _enemies) {
        if (foe.alive) {
            return false;
        }
    }
    return true;
}

bool Battle::defeated() const {
    for (const PlayerState& p : _players) {
        if (p.hp > 0) {
            return false;
        }
    }
    return true;
}

void Battle::dealDamageToEnemy(int index, int amount, bool recordsEmber) {
    EnemyState& foe = _enemies[index];
    int remain = amount;

    if (foe.block > 0) {
        const int absorbed = std::min(foe.block, remain);
        foe.block -= absorbed;
        remain -= absorbed;
        pushEvent(EventType::Block, index, -absorbed,
                  foe.name + " 盾抵消 " + std::to_string(absorbed));
    }

    if (remain > 0) {
        foe.hp -= remain;
        if (foe.hp <= 0) {
            foe.hp = 0;
            foe.alive = false;
            // 记下「这一次出手真的打死了人」—— 此行的击杀奖励只认这一句。
            _killedThisCard = true;
        }
        pushEvent(EventType::Damage, index, remain,
                  "-" + std::to_string(remain));

        // 烬痕按「真正掉的血」记账，而且只记活着的敌人。
        if (recordsEmber && foe.alive) {
            const int gain = emberGainFromDamage(remain);
            if (gain > 0) {
                foe.ember += gain;
                pushEvent(EventType::Ember, index, gain,
                          "烬痕 +" + std::to_string(gain));
            }
        }

        // 梦游布：这一下够重就追加真伤。
        if (foe.alive) {
            applyBigHitBonus(index, remain);
        }
    }

    if (!foe.alive) {
        pushEvent(EventType::EnemyDied, index, 0, foe.name + " 消散");
    }
}

void Battle::dealTrueDamage(int index, int amount, const std::string& label) {
    if (amount <= 0 || index < 0 || index >= static_cast<int>(_enemies.size())) {
        return;
    }

    EnemyState& foe = _enemies[index];
    if (!foe.alive) {
        return;
    }

    // 真伤的唯一通道：直接扣血，不走 dealDamageToEnemy。
    foe.hp -= amount;
    if (foe.hp <= 0) {
        foe.hp = 0;
        foe.alive = false;
        // 真伤也能构成「击杀」。
        _killedThisCard = true;
    }
    pushEvent(EventType::Ember, index, amount, label);
}

void Battle::applyBigHitBonus(int index, int dealt) {
    PlayerState& p = _players[_activePlayer];
    if (p.mods.bigHitTrue <= 0 || p.mods.bigHitThreshold <= 0) {
        return;
    }
    // 判「实际掉了多少血」而不是卡面数字。
    if (dealt < p.mods.bigHitThreshold) {
        return;
    }
    if (index < 0 || index >= static_cast<int>(_enemies.size()) ||
        !_enemies[index].alive) {
        return;
    }

    dealTrueDamage(index, p.mods.bigHitTrue,
                   "梦游 -" + std::to_string(p.mods.bigHitTrue));
}

void Battle::applyEmberBurst(int index, int times) {
    EnemyState& foe = _enemies[index];
    if (!foe.alive || foe.ember <= 0) {
        return;
    }

    // 真的收到账了，才给这一张牌记一票。
    ++_burstsThisCard;

    const int per = foe.ember;
    const int count = (times > 0) ? times : 1;

    // 一次结清：结算两次吃的是同一份烬痕。
    foe.ember = 0;
    pushEvent(EventType::Log, index, 0,
              foe.name + " 烬痕 " + std::to_string(per) + " 点结算");

    for (int t = 0; t < count && foe.alive; ++t) {
        dealTrueDamage(index, per, "烬 -" + std::to_string(per));

        if (foe.alive) {
            applyBigHitBonus(index, per);
        }
    }

    if (!foe.alive) {
        pushEvent(EventType::EnemyDied, index, 0, foe.name + " 消散");
    }

    // 音擎（蜃炎梦火）：这次结算「够重」就给奖励。
    const bool bigBurst = (per >= kEmberBigBurst);
    PlayerState& p = _players[_activePlayer];
    if (!_engineFiredThisCard && (!foe.alive || bigBurst)) {
        _engineFiredThisCard = true;
        if (p.mods.emberKillEnergy > 0) {
            p.energy += p.mods.emberKillEnergy;
            pushEvent(EventType::Energy, kPlayerTarget, p.mods.emberKillEnergy,
                      "烬痕回响 +" + std::to_string(p.mods.emberKillEnergy));
        }
        if (p.mods.emberKillDraw > 0) {
            drawCards(p.mods.emberKillDraw);
        }
    }
}

void Battle::decayEmber() {
    for (int i = 0; i < static_cast<int>(_enemies.size()); ++i) {
        EnemyState& foe = _enemies[i];
        if (!foe.alive || foe.ember <= 0) {
            continue;
        }
        const int before = foe.ember;
        foe.ember = std::max(0, foe.ember - kEmberDecayPerTurn);
        // 用 Log 而不是飘字：三只怪每回合各飘一个「-1」，屏幕上会糊成一片。
        pushEvent(EventType::Log, i, 0,
                  foe.name + " 烬痕消退 " + std::to_string(before - foe.ember));
    }
}

void Battle::addStagger(int index, int amount) {
    if (amount <= 0) {
        return;
    }

    EnemyState& foe = _enemies[index];

    // 倒地期间条是满的（见 breakStagger），推不进去。
    if (foe.isStunned()) {
        pushEvent(EventType::Log, index, 0, foe.name + " 已倒地，失衡条已满");
        return;
    }

    foe.stagger += amount;
    const int shown = std::min(foe.stagger, foe.staggerThreshold);
    pushEvent(EventType::Stagger, index, amount,
              "失衡 " + std::to_string(shown) + "/" + std::to_string(foe.staggerThreshold));

    // 打满即倒。用 if 不用 while：一张卡再猛也只换一次晕。
    if (foe.stagger >= foe.staggerThreshold) {
        breakStagger(index);
    }
}

void Battle::triggerStaggerEnergy() {
    // 没这件音擎时 staggerEnergy 是 0，整个分支自然关掉。
    PlayerState& p = _players[_activePlayer];
    if (p.mods.staggerEnergy <= 0) {
        return;
    }
    p.energy += p.mods.staggerEnergy;
    pushEvent(EventType::Energy, kPlayerTarget, p.mods.staggerEnergy,
              "失衡回响 +" + std::to_string(p.mods.staggerEnergy));
}

void Battle::breakStagger(int index) {
    EnemyState& foe = _enemies[index];

    // 已经倒地 = 这一次破条早就结算过了。
    if (foe.isStunned()) {
        return;
    }

    // 条停在满格，不清零。
    foe.stagger = foe.staggerThreshold;

    foe.stunTurns = 1;

    pushEvent(EventType::Stunned, index, foe.stunTurns, foe.name + " 失衡倒地");

    // 音擎的唯一触发点：条推满、目标真的进入失衡状态。
    triggerStaggerEnergy();
}

void Battle::recoverFromStagger(int index) {
    EnemyState& foe = _enemies[index];

    // 站起来的这一刻才清零。
    foe.stagger = 0;

    // 条长折半，最多折 kMaxStaggerDecays 次。
    if (foe.staggerDecays < kMaxStaggerDecays) {
        ++foe.staggerDecays;
        foe.staggerThreshold = std::max(1, foe.staggerThreshold / 2);
        pushEvent(EventType::Stagger, index, 0,
                  foe.name + " 失衡条缩短至 " + std::to_string(foe.staggerThreshold));
    }
}

void Battle::gainBlock(int amount) {
    if (amount <= 0) {
        return;
    }
    PlayerState& p = _players[_activePlayer];
    p.block += amount;
    pushEvent(EventType::Block, kPlayerTarget, amount,
              "护盾 +" + std::to_string(amount));
}

void Battle::healPlayer(int amount) {
    if (amount <= 0) {
        return;
    }
    PlayerState& p = _players[_activePlayer];
    if (p.hp <= 0) {
        return;
    }
    const int before = p.hp;
    p.hp = std::min(p.maxHp, p.hp + amount);
    const int healed = p.hp - before;
    if (healed > 0) {
        pushEvent(EventType::Heal, kPlayerTarget, healed,
                  "回复 +" + std::to_string(healed));
    }
}

void Battle::resolveEnemies() {
    for (int i = 0; i < static_cast<int>(_enemies.size()); ++i) {
        EnemyState& foe = _enemies[i];
        if (!foe.alive) {
            continue;
        }

        // 敌人的护盾只保护「一个玩家回合」：它在自己的回合开始时清空。
        foe.block = 0;

        // 失衡倒地：跳过这回合的行动，醒来后照旧。
        if (foe.stunTurns > 0) {
            --foe.stunTurns;
            if (foe.stunTurns == 0) {
                recoverFromStagger(i);
            }
            pushEvent(EventType::Stunned, i, foe.stunTurns, foe.name + " 行动被打断");
            planIntent(i);
            continue;
        }

        if (foe.intent.kind == Intent::Kind::Attack) {
            if (foe.aoe) {
                // 全体攻击：每个还活着的玩家各吃一份，各用各的盾抵。
                // 目标不再是 planIntent 里挑的那个人 —— 那个字段对全体攻击没有意义。
                for (int pi = 0; pi < static_cast<int>(_players.size()); ++pi) {
                    if (_players[pi].hp > 0) {
                        enemyHitPlayer(pi, foe.intent.value, foe.name);
                    }
                }
            } else {
                // 打谁：planIntent 里按种子挑好的目标玩家。
                enemyHitPlayer(foe.intent.targetPlayer, foe.intent.value, foe.name);
            }
        } else if (foe.intent.kind == Intent::Kind::Defend) {
            foe.block += foe.intent.value;
            pushEvent(EventType::Block, i, foe.intent.value,
                      foe.name + " 举盾 +" + std::to_string(foe.intent.value));
        }

        planIntent(i);
    }

    // 回合真正结束的那一刻，烬痕往下掉一格。
    decayEmber();
}

void Battle::enemyHitPlayer(int playerIndex, int amount, const std::string& sourceName) {
    if (playerIndex < 0 || playerIndex >= static_cast<int>(_players.size())) {
        return;
    }
    PlayerState& victim = _players[playerIndex];
    int remain = amount;

    if (victim.block > 0) {
        const int absorbed = std::min(victim.block, remain);
        victim.block -= absorbed;
        remain -= absorbed;
        pushEvent(EventType::Block, kPlayerTarget, -absorbed,
                  "护盾抵消 " + std::to_string(absorbed), playerIndex);
    }

    if (remain > 0 && victim.mods.damageReduce > 0) {
        const int before = remain;
        remain = std::max(0, remain - victim.mods.damageReduce);
        if (remain < before) {
            pushEvent(EventType::Log, kPlayerTarget, 0,
                      "厚甲 减免 " + std::to_string(before - remain), playerIndex);
        }
    }

    if (remain > 0) {
        victim.hp = std::max(0, victim.hp - remain);
        pushEvent(EventType::Damage, kPlayerTarget, remain,
                  sourceName + " 命中 -" + std::to_string(remain), playerIndex);
    }
}

void Battle::planIntent(int index) {
    EnemyState& foe = _enemies[index];

    // 全体攻击不挑人：目标字段对它没意义，也不该消耗随机数 ——
    // 两边只要有一只怪走了这条分支，随机数序列就不能有一丝差别。
    const std::string hitAll = foe.aoe ? "（全体）" : "";

    if (foe.cycle <= 1 || foe.guard <= 0) {
        foe.intent.kind = Intent::Kind::Attack;
        foe.intent.value = foe.attack;
        foe.intent.label = "攻击 " + std::to_string(foe.attack) + hitAll;
        foe.intent.targetPlayer = foe.aoe ? 0 : pickRandomAlivePlayer();
        return;
    }

    // 用 (回合 + 下标) 让同一波敌人错开节奏。
    const int phase = (_turn + index) % foe.cycle;
    if (phase == foe.cycle - 1) {
        foe.intent.kind = Intent::Kind::Defend;
        foe.intent.value = foe.guard;
        foe.intent.label = "举盾 " + std::to_string(foe.guard);
        foe.intent.targetPlayer = 0;
    } else {
        foe.intent.kind = Intent::Kind::Attack;
        foe.intent.value = foe.attack;
        foe.intent.label = "攻击 " + std::to_string(foe.attack) + hitAll;
        foe.intent.targetPlayer = foe.aoe ? 0 : pickRandomAlivePlayer();
    }
}

int Battle::pickRandomAlivePlayer() {
    const int n = static_cast<int>(_players.size());
    if (n <= 1) {
        // 单人：不消耗随机数，保持与原版逐字节一致。
        return 0;
    }
    std::vector<int> alive;
    for (int i = 0; i < n; ++i) {
        if (_players[i].hp > 0) {
            alive.push_back(i);
        }
    }
    if (alive.empty()) {
        // 保底：over() 会拦住，正常情况下到不了这里。
        return 0;
    }
    return alive[_rng.range(0, static_cast<int>(alive.size()) - 1)];
}

void Battle::pushEvent(EventType type, int target, int value, const std::string& text,
                       int playerIndex) {
    GameEvent ev;
    ev.type = type;
    ev.target = target;
    ev.value = value;
    ev.text = text;
    ev.player = (playerIndex >= 0) ? playerIndex : _activePlayer;
    _events.push_back(ev);
}

std::string intentText(const EnemyState& foe) {
    if (!foe.alive) {
        return std::string();
    }
    if (foe.isStunned()) {
        // core 不准 include 引擎头文件，所以这里用 std::to_string 拼字符串。
        return foe.stunTurns > 1
            ? ("无法行动 ×" + std::to_string(foe.stunTurns))
            : std::string("无法行动");
    }
    return foe.intent.label;
}

}
