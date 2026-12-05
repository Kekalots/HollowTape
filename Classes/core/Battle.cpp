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
    bool hasStagger = false;
    for (const CardDef& card : _hand) {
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
    : _playerHp(playerMaxHp),
      _playerMaxHp(playerMaxHp),
      _mods(mods),
      _rng(seed) {
    // 每回合的手牌数和能量都是常数。以前可以由遗物直接改，
    // 现在八只邦布只做「一次性护盾 / 周期回能」这类加法，不动这两个底数 ——
    // 底数一变，整局的手感就跟着变，那不该是一只邦布能决定的事。
    _handSize = 5;
    _energyPerTurn = 3;

    for (const std::string& id : deckIds) {
        if (const CardDef* def = findCard(id)) {
            _drawPile.push_back(*def);
        }
    }
    _rng.shuffle(_drawPile);

    // 流派要在洗牌之前从原始牌组算 —— 洗牌不影响统计，但放在这里更清楚：
    // 它描述的是「这一局带进来的是什么」，跟抽牌顺序无关。
    // 用 focusOfDeck 而不是本地再推一遍：商店和遗物掉落也要认同一个结果。
    _focus = focusOfDeck(deckIds);
}

void Battle::addEnemy(const std::string& id, const std::string& name, int hp,
                      int attack, int guard, int cycle, int staggerThreshold) {
    EnemyState foe;
    foe.id = id;
    foe.name = name;
    foe.hp = hp;
    foe.maxHp = hp;
    foe.attack = attack;
    foe.guard = guard;
    foe.cycle = (cycle < 1) ? 1 : cycle;
    // 0 表示「没指定档位」，按小怪处理。精英和首领在 MapData 里显式写条长 ——
    // 档位是关卡数据的一部分，战斗规则不该反过来按血量去猜它是哪一档。
    foe.staggerThreshold = (staggerThreshold > 0) ? staggerThreshold : kStaggerBarNormal;
    _enemies.push_back(foe);
}

void Battle::setPlayerHp(int hp) {
    _playerHp = std::max(0, std::min(hp, _playerMaxHp));
}

void Battle::startBattle() {
    _turn = 1;
    for (int i = 0; i < static_cast<int>(_enemies.size()); ++i) {
        planIntent(i);
    }
    startTurn();

    // 鲨牙布的开场护盾。必须放在 startTurn 之后 ——
    // 护盾在每回合开头清零，给早了当场就被抹掉，等于这件邦布不存在。
    // 也正因为给在这里而不是 startTurn 里，它只在第一回合有，之后不再补。
    if (_mods.startBlock > 0 && !over()) {
        _playerBlock += _mods.startBlock;
        pushEvent(EventType::Block, kPlayerTarget, _mods.startBlock,
                  "鲨牙布 +" + std::to_string(_mods.startBlock));
    }
}

void Battle::startTurn() {
    _energy = _energyPerTurn;
    _playerBlock = 0;
    pushEvent(EventType::TurnStart, kPlayerTarget, _turn,
              "第 " + std::to_string(_turn) + " 回合");

    // 超级杰克：第 3、6、9… 回合额外回能。
    // 放在能量重置之后，否则这 1 点会被 _energy = 3 直接覆盖掉。
    // 用取模而不是计数器：回合数本来就是这一场唯一的时钟，
    // 再存一个「下次哪回合给」的字段只会多一个会写坏的状态。
    if (_mods.cycleEnergy > 0 && _mods.cycleTurns > 0 &&
        _turn % _mods.cycleTurns == 0) {
        _energy += _mods.cycleEnergy;
        pushEvent(EventType::Energy, kPlayerTarget, _mods.cycleEnergy,
                  "超级杰克 +" + std::to_string(_mods.cycleEnergy));
    }

    if (_mods.turnHeal > 0) {
        healPlayer(_mods.turnHeal);
    }

    drawCards(_handSize);
}

void Battle::drawCards(int count) {
    int drawn = 0;

    for (int i = 0; i < count; ++i) {
        if (_drawPile.empty()) {
            if (_discardPile.empty()) {
                break;
            }
            _drawPile = _discardPile;
            _discardPile.clear();
            _rng.shuffle(_drawPile);
            pushEvent(EventType::Log, kPlayerTarget, 0, "弃牌堆洗回牌库");
        }
        _hand.push_back(_drawPile.back());
        _drawPile.pop_back();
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

int Battle::keywordMod(Keyword keyword) const {
    const int slot = static_cast<int>(keyword);
    if (slot < 0 || slot >= static_cast<int>(Keyword::Count)) {
        return 0;
    }
    return _keywordMod[slot];
}

int Battle::effectiveCost(const CardDef& card) const {
    // X 费牌没有「降费」这回事：它吃的就是全部能量，减一费没有意义。
    if (card.cost == kCostX) {
        return kCostX;
    }
    const Effect* cut = effectOf(card, EffectKind::CostPerEmberBurst);
    if (cut == nullptr || cut->amount <= 0) {
        return card.cost;
    }
    const int reduced = card.cost - cut->amount * _emberBursts;
    return reduced < 0 ? 0 : reduced;
}

bool Battle::condNow(EffectCond cond) const {
    switch (cond) {
        case EffectCond::Always:
            return true;
        case EffectCond::KillThisCard:
            return _killedThisCard;
        case EffectCond::HandNoStaggerCard: {
            for (const CardDef& card : _hand) {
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

int Battle::outgoingDamage(int rawPerHit, bool targetStunned, bool fromCombo) const {
    // 云霓孤光：每打出一张连击牌，之后连击牌的每一段伤害 +1。
    // 加在 attackBonus 旁边而不是另算一条路径，是因为它对每段生效、吃倒地增伤、
    // 也吃护盾 —— 和遗物的攻击加成性质完全一样，只是来源不同。
    //
    // 非连击牌不吃（fromCombo 由调用方按 card.keyword 传），所以快剑、斩妄开天、
    // 归尘都不会被这条被动抬起来。这一点必须由调用方声明，不能让这里去猜
    // 「现在在结算哪张牌」—— 同一段代码也会被条件伤害、未来的中立伤害源调用。
    const int ramp = fromCombo ? _comboRamp : 0;
    const int withRelic = rawPerHit + _mods.attackBonus + ramp;
    if (!targetStunned || withRelic <= 0) {
        return withRelic;
    }
    // 向下取整：5 点变 7 点（7.5 落成 7）。多段伤害时每段各取整，
    // 少掉的那零点几是故意不补的 —— 补成「总量按 1.5 再分」会让连击流
    // 只靠增伤就白赚一两点，跟「+50%」这个说法对不上。
    return withRelic * (100 + kStaggerDamageBonusPct) / 100;
}

bool Battle::playCard(int handIndex, int targetIndex) {
    if (over()) {
        return false;
    }
    if (handIndex < 0 || handIndex >= static_cast<int>(_hand.size())) {
        return false;
    }

    const CardDef card = _hand[handIndex];

    // —— 费用 ——
    // X 费牌吃掉当前全部能量，付出去多少就是多少，这个数同时是「连击 X」的 X。
    // 一点能量都没有时不让打：付 0 换 0 段，等于白扔一张牌，还白占一次出牌机会。
    //
    // 非 X 费用走 effectiveCost：晦尽那种「本场每结算一次 -1 费」的牌，
    // 卡面写 4、这一局打到第三发时其实只要 1。判定只能有一个来源，
    // 否则手牌显示 3、实际扣 4 这种事迟早会发生。
    const int cost = effectiveCost(card);
    int paid = 0;
    if (card.cost == kCostX) {
        if (_energy <= 0) {
            return false;
        }
        paid = _energy;
    } else {
        if (cost > _energy) {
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
        _energy -= paid;
        pushEvent(EventType::Energy, kPlayerTarget, -paid,
                  "能量 -" + std::to_string(paid));
    }

    // 先离手，再结算。
    // 抽牌效果如果排在伤害前面，抽进来的新牌会把手牌下标往后挤 —— 以前的做法是
    // 所有效果算完之后才 erase，所以只能把抽牌硬性排在列表最后。现在牌先离开手牌，
    // 效果列表怎么写顺序都不会误删别的牌。
    //
    // card 是副本，erase 之后继续拿它结算，不会变成悬空引用。
    _hand.erase(_hand.begin() + handIndex);
    _discardPile.push_back(card);

    // 失衡牌计数：离手就算「打出去了」，结算在这一句之后。
    //
    // 迎宾踏垫自己不是失衡牌（它不推条），所以这里不会出现「它把自己的伤害算大」。
    // 写在效果之前是为了让整张牌内部的读数一致：以后要是有一张
    // 「先推条、再按牌数打伤害」的牌，它也会看到自己那一票。
    if (isStaggerCard(card)) {
        ++_staggerCardsPlayed;
    }

    // 这一张牌的三个「一次性」状态，出牌前清零。
    // 它们描述的都是「刚才这一下」：这张牌有没有收过烬痕、有没有打死人、
    // 音擎有没有发过奖励。跨牌残留会让下一张牌白吃一次奖励。
    _burstsThisCard = 0;
    _killedThisCard = false;
    _engineFiredThisCard = false;

    // 条件判定的快照：按「这张牌打出去之前」的状态算。
    //
    // 不这么做的话，「若目标有烬痕则追加一刀」会被自己前一段伤害造出来的烬痕点亮 ——
    // 一张牌自己创造条件再吃掉条件，那不是条件，是白送的增伤。
    // 「若目标倒地」同理：连击牌把敌人打倒地之后，后续段不该突然多一刀。
    //
    // 只有条件判定用快照。烬爆吃的是实时烬痕 —— 「先打一段攒烬痕、再结算」
    // 是这张牌内部的连招，是玩家写下去的意图，不该被快照抹掉。
    std::vector<CondState> condSnapshot;
    condSnapshot.reserve(_enemies.size());
    for (int i = 0; i < static_cast<int>(_enemies.size()); ++i) {
        condSnapshot.push_back(condAt(i));
    }

    for (const Effect& effect : card.effects) {
        applyEffect(card, effect, targetIndex, paid, condSnapshot);
    }

    // 结算计数：这一张牌里真的收过烬痕，才记一票。
    //
    // 逐张记、不逐只也不逐遍 —— 群体结算打三只算 1 次，双结算也只算 1 次。
    // 而且「打出一张结算牌」不等于「收到账」：手上没烬痕时结算牌是空过的，
    // 那一下不该给晦尽打折，否则 0 费的不灭热忱能白喂出十几点减费。
    if (_burstsThisCard > 0) {
        ++_emberBursts;
    }
    _burstsThisCard = 0;

    // 云霓孤光叠层：这张牌结算完之后才算一层，所以它自己不吃自己那一层。
    // 「用一张连击就加一点」如果说成「用这张牌时它已经享受了那一点」，那第一张
    // 连击牌就凭空多一层 —— 起手两回合就能超出这套机制的预算。
    //
    // 上限来自遗物的 value，没这件音擎时 cap 是 0，条件恒假，整个分支自然关掉，
    // 不需要另加一个「有没有被动」的开关。
    if (card.keyword == Keyword::Combo && _comboRamp < _mods.comboRampCap) {
        ++_comboRamp;
    }

    return true;
}

void Battle::applyEffect(const CardDef& card, const Effect& effect, int targetIndex,
                         int paidEnergy, const std::vector<CondState>& cond) {
    switch (effect.kind) {
        case EffectKind::Damage: {
            // 连击：同一张牌连续打 N 段，每一段单独扣护盾、单独飘字。
            // 不合并成「总伤害一次算」，是因为中间敌人可能被打死、护盾可能被耗尽，
            // 合并之后屏幕上那个数字会跟玩家数出来的段数对不上。
            //
            // 遗物的攻击加成按「每一段」加，这是有意的：连击流派的爽点就在乘法，
            // 以后设计「每段 +N」的遗物时这条规则直接成立，不必再改结构。
            // 关键字修正直接加在段数上：「本场所有连击牌 +1」就是每张连击牌多打一段。
            //
            // 下限锁死在 1 —— 「连击 -1」叠多了会把段数压成 0 甚至负数，
            // 那样这张牌打出去等于空过，玩家会以为是 bug。宁可它只打一段。
            // 原始段数为 0 的情况（X 费牌付 0 能量的退化）不参与修正，免得被拉起来。
            int hits = effectHits(effect, paidEnergy);

            // 「照影」加的是连击次数，所以只有带连击关键字的牌参与修正。
            // 这里不按 hits 多少再筛一遍：归尘以前带过 Combo 关键字，为了不让它的 40 点
            // 被加段，曾经写成「单段伤害豁免修正」—— 那是拿数值反推语义，判断依据是错的
            // （一张真写成「连击 1」的牌会被误判成单次结算）。归尘改成 None 之后，
            // 判断只剩一句话：这张牌是不是连击牌。
            if (hits > 0 && card.keyword == Keyword::Combo) {
                hits = comboHitsWithMod(hits, _keywordMod[static_cast<int>(Keyword::Combo)]);
            }

            // 这张牌会不会在敌人身上留烬痕。
            // 每一段单独记账（各按自己那一段的掉血量算 50%），而不是按三段总和算一次：
            // 段与段之间可能隔着护盾被耗尽，合计再打 5 折跟实际掉血对不上。
            const bool emberSource = (card.keyword == Keyword::Ember);

            // 同一张牌的所有段共用这两个身份，提到循环外算一次。
            const bool comboSource = (card.keyword == Keyword::Combo);

            // 段数算出来是 0：X-1 只付 1 点时就是这种情况。
            // 这一下确实什么都没打，但要留一句话 —— 否则玩家只看到「打出 飞光」，
            // 场上毫无变化，第一反应是这张牌坏了。悬停时那个灰色的「↓ 0」是给
            // 出牌前看的，打出去之后的日志才是他回头查账的地方。
            if (hits <= 0) {
                pushEvent(EventType::Log, kPlayerTarget, 0,
                          card.name + " 段数为 0，未造成伤害");
            }

            // 送客：条件不成立时牌照样打出去（0 费，打出来就是弃一张），
            // 但一点伤害都没有。留一句话 —— 否则玩家只看到「打出 送客」，
            // 场上毫无变化，会以为这张牌坏了。
            if (effect.cond == EffectCond::HandNoStaggerCard && hits > 0 &&
                !cond.empty() && !cond[0].handNoStaggerCard) {
                pushEvent(EventType::Log, kPlayerTarget, 0,
                          card.name + " 手牌中仍有失衡牌，未造成伤害");
            }

            for (int h = 0; h < hits; ++h) {
                if (card.aoe) {
                    // 快照一次长度：dealDamageToEnemy 只改状态，不改容器大小。
                    const int count = static_cast<int>(_enemies.size());
                    bool struck = false;
                    for (int i = 0; i < count; ++i) {
                        if (!_enemies[i].alive) {
                            continue;
                        }
                        // 条件按「每个敌人各自」判定。群体收割只该收割已经倒下的那几只，
                        // 还站着的不该跟着挨这一刀 —— 否则「若失衡」就成了免费的全体增伤。
                        if (!isConditionMet(effect.cond, cond[i])) {
                            continue;
                        }
                        dealDamageToEnemy(i, outgoingDamage(effect.amount, _enemies[i].isStunned(),
                                                            comboSource),
                                          emberSource);
                        struck = true;
                    }
                    if (!struck) {
                        break;   // 场上已经没有落点，剩下的段数没有意义
                    }
                } else {
                    // 单体连击不转移目标：打死了就停，剩下的段数落空。
                    // 自动换目标会让「连击」变成「清场」，那是另一种玩法。
                    if (targetIndex < 0 || targetIndex >= static_cast<int>(_enemies.size()) ||
                        !_enemies[targetIndex].alive) {
                        break;
                    }
                    if (!isConditionMet(effect.cond, cond[targetIndex])) {
                        break;   // 条件不成立：这段不结算，不是打个 0
                    }
                    dealDamageToEnemy(targetIndex,
                                      outgoingDamage(effect.amount,
                                                     _enemies[targetIndex].isStunned(),
                                                     comboSource),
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
            // 失衡点数吃本场的关键字修正 —— 跟连击段数走的是同一套机制：
            // 「本场所有失衡牌多推 2 点条」不需要再写一条特殊规则。
            int amount = effect.amount;
            if (card.keyword == Keyword::Stagger) {
                amount = staggerAmountWithMod(amount,
                                              _keywordMod[static_cast<int>(Keyword::Stagger)]);
            }
            if (amount <= 0) {
                break;   // 被负修正压到 0：这张牌推不动条，但仍然白占一次出牌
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
            // 石头：推条量按目标自己的条长算，所以必须逐个敌人分别求值 ——
            // 不能像普通失衡那样先算好一个 amount 再分发。
            //
            // 刻意不给它套 staggerAmountWithMod：「固定失衡」的意思是
            // 「不管本场失衡被加强了多少，这一下永远是条长的 1/4」。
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
            // 「无论现在什么状态，强制打满」。不走 addStagger，因为它的语义是
            // 「条满了才倒」，而这张牌的意思是「条满不满都要倒」。
            if (card.aoe) {
                const int count = static_cast<int>(_enemies.size());
                for (int i = 0; i < count; ++i) {
                    if (_enemies[i].alive) {
                        // 回能由 breakStagger 内部负责，这里不管 —— 它和
                        // 「普通推条推满」走的是同一个函数，触发点只能有一处。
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
            // 只对「已经倒地」的目标有意义。若允许对站着的人生效，
            // 它就等于一张便宜的强制失衡，把上面那张大牌彻底挤掉了。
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
            // 群体结算时每只各算各的烬痕 —— 不合并成总额。
            // 合并会让「三只各攒了 10」变成「一只吃 30」，那是另一种牌。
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
            // 条件走 condNow 而不是快照：抽牌/回能这类效果不指向敌人，
            // 「若击杀」只有结算到一半才知道（此行的奖励就在这里）。
            if (condNow(effect.cond)) {
                drawCards(effect.amount);
            }
            break;

        case EffectKind::DamageFromStaggerPct: {
            // 按目标自己的失衡值取 amount%，走真伤通道。
            //
            // 「无视护盾」和「不吃倒地增伤」是同一个决定的两种说法：这张牌的弹药
            // 就是条本身（120 格的首领倒地时读到 120），再乘一次 1.5 会让它变成
            // 一张能单杀首领的牌。条的成长已经写进这个数里了，不该再叠一层倍率。
            //
            // 读实时值而不是快照：它的语义是「我现在有多少条」，
            // 和烬爆读实时烬痕同一条规矩 —— 牌内部的连招不该被快照抹掉。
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
                // 梦游布的判据是「单次对敌造成 30 点以上」，它不关心那 30 点
                // 是普通伤害还是真伤 —— 烬爆也是这么接的。拒绝通话在首领身上
                // 打出的 60 点正该吃这一下，而它本身是真伤，不加这句就永远吃不到。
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
            // 护盾 = 目标当前的失衡值。倒地期间条是满的，所以这一下读到的是条长本身。
            // 它和拒绝通话是同一个数（条）的两种花法：一个换成伤害，一个换成命。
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
            // 数「场上失衡过半的敌人」。倒地目标也算 —— 条是满的，过半自然成立。
            int half = 0;
            for (const EnemyState& foe : _enemies) {
                if (foe.alive && staggerAboveHalf(foe.stagger, foe.staggerThreshold)) {
                    ++half;
                }
            }
            const int gain = half + effect.amount;
            if (gain > 0) {
                _energy += gain;
                pushEvent(EventType::Energy, kPlayerTarget, gain,
                          "能量 +" + std::to_string(gain));
            } else {
                pushEvent(EventType::Log, kPlayerTarget, 0, "场上没有失衡过半的敌人");
            }
            break;
        }

        case EffectKind::DamagePerStaggerCardPlayed: {
            // 伤害 = 本场打出过的失衡牌数 × amount。
            // 计数在 playCard 里、这张牌离手时就加过了 —— 但它自己不是失衡牌，
            // 所以这个数就是「在它之前推过多少次条」。
            if (targetIndex < 0 || targetIndex >= static_cast<int>(_enemies.size())) {
                break;
            }
            if (!_enemies[targetIndex].alive ||
                !isConditionMet(effect.cond, cond[targetIndex])) {
                break;
            }
            const int raw = _staggerCardsPlayed * effect.amount;
            if (raw <= 0) {
                pushEvent(EventType::Log, kPlayerTarget, 0,
                          "本场还没打出过失衡牌，这一下没有伤害");
                break;
            }
            dealDamageToEnemy(targetIndex,
                              outgoingDamage(raw, _enemies[targetIndex].isStunned(), false),
                              false);
            break;
        }

        case EffectKind::ReduceStagger: {
            // 全卡表唯一一条让条往回退的效果。不走 addStagger（负数塞进去
            // 会把「推条」和「退条」混成同一件事），自己扫一遍全场。
            if (effect.amount <= 0) {
                break;
            }
            const int count = static_cast<int>(_enemies.size());
            for (int i = 0; i < count; ++i) {
                EnemyState& foe = _enemies[i];
                if (!foe.alive || !isConditionMet(effect.cond, cond[i])) {
                    continue;
                }
                // 倒地期间条是满的（等于条长），减它等于偷偷缩短这一次倒地 ——
                // 那是「续控」该干的事，不该由一张回血牌顺手做掉。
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
                _energy += effect.amount;
                pushEvent(EventType::Energy, kPlayerTarget, effect.amount,
                          "能量 +" + std::to_string(effect.amount));
            }
            break;

        case EffectKind::SelfDamage: {
            // 自伤是「这张牌的价格」，所以直接扣血：
            // 不经过护盾（攒了盾也不能白嫖这张牌），也不吃艾丝弥的减伤
            // （那不是敌人打过来的一拳）。扣到 0 就是 0，over() 会接住这一局。
            if (effect.amount <= 0) {
                break;
            }
            const int before = _playerHp;
            _playerHp = std::max(0, _playerHp - effect.amount);
            // 用 Damage 而不是 Log：玩家头顶要飘出这个数字，
            // 否则「血怎么少了 5」只能靠血条倒推。
            pushEvent(EventType::Damage, kPlayerTarget, before - _playerHp,
                      card.name + " 自伤 -" + std::to_string(before - _playerHp));
            break;
        }

        case EffectKind::KeywordMod: {
            // 默认作用对象是这张牌自己的流派 —— 连击牌写「连击 +1」不用再指名，
            // 因为一张牌只可能属于一个流派。
            //
            // effect.keyword 非 None 时以它为准，给归尘这种「我不是连击牌，
            // 但我要让本场的连击都少一段」的牌留一条不借道关键字的写法。
            const Keyword own = (effect.keyword != Keyword::None) ? effect.keyword : card.keyword;
            const int slot = static_cast<int>(own);
            if (own == Keyword::None || slot < 0 || slot >= static_cast<int>(Keyword::Count)) {
                break;   // 通用牌没指定流派，等于没有对象可改
            }
            // 0 是「这条修正不存在」，不是「改成 0 点」。
            // 归尘的升级形态用它表示「去掉连击 -1」—— 这里直接跳过，
            // 不然战斗日志里会多出一行「连击 +0」。
            if (effect.amount == 0) {
                break;
            }
            _keywordMod[slot] += effect.amount;
            pushEvent(EventType::Log, kPlayerTarget, effect.amount,
                      std::string(keywordName(own)) +
                      (effect.amount >= 0 ? " +" : " ") + std::to_string(effect.amount));
            break;
        }

        // —— 烬痕流派的四个「直接动烬痕」的动作 ——
        //
        // 它们和前一批（结算、按条取值）的区别是：不动血、不动条，
        // 只改敌人身上那个数字。所以四条都不吃关键字修正、不看倒地增伤。

        case EffectKind::AddEmber: {
            // 无畏驰援：写死的点数，不看伤害、不看护盾 —— 它买的是「先点着火」。
            //
            // 上限压到目标血量上限，和烬痕条画满的那一格对齐：
            // 再多也只是屏幕外的一个数字，而「烬痕 ≥ 血量」已经代表可斩杀。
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
            // 曦生：把已经攒下的量放大，而不是再加一点。
            // 空手翻倍什么也得不到 —— 这是它和「执旌」那种稳定铺量的牌的分岔。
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
            // 此愿：把账本撕掉，不换成伤害。它扫全场，不选目标。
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
            // 本场结算次数是「这一局你收了几口」的读数 ——
            // 它让这张牌越打越强，也让「先收几发小的」成为一条真实的路。
            if (targetIndex < 0 || targetIndex >= static_cast<int>(_enemies.size())) {
                break;
            }
            EnemyState& foe = _enemies[targetIndex];
            if (!foe.alive || !isConditionMet(effect.cond, cond[targetIndex])) {
                break;
            }
            const int raw = effect.amount + effect.amount2 * _emberBursts;
            if (raw <= 0) {
                break;
            }
            dealDamageToEnemy(targetIndex,
                              outgoingDamage(raw, foe.isStunned(), false),
                              card.keyword == Keyword::Ember);
            break;
        }

        case EffectKind::BlockPerEmberBurst: {
            // 长暗终焉：基础护盾 + 每结算一次的增量。和上一张是同一个公式换了个出口。
            const int raw = effect.amount + effect.amount2 * _emberBursts;
            if (raw > 0 && condNow(effect.cond)) {
                gainBlock(raw);
            }
            break;
        }

        case EffectKind::CostPerEmberBurst:
            // 空分支：它不产生任何结算动作，只在 effectiveCost() 里被读。
            // 留着这一条是为了让「加了枚举忘了写分支」在阅读时一眼看得出来。
            break;
    }
}

void Battle::endTurn() {
    if (over()) {
        return;
    }

    // 手牌全部进弃牌堆。以前这里有一条「回响芯保留 1 张」的分支，
    // 那只遗物已经删掉了 —— 留着分支就等于留一条永远走不到的路。
    for (const CardDef& card : _hand) {
        _discardPile.push_back(card);
    }
    _hand.clear();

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
    startTurn();
}

void Battle::endTurnTrueDamage() {
    if (_mods.endTurnTrue <= 0) {
        return;
    }

    // 还活着的敌人里随机挑一只。用 _rng 而不是固定打第一个：
    // 固定打第一个会让这件邦布在群体战里退化成「补刀机器」，
    // 随机才读得出「战场上有只东西在替你乱咬」。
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
    dealTrueDamage(pick, _mods.endTurnTrue, "狮耶 -" + std::to_string(_mods.endTurnTrue));
}

bool Battle::over() const {
    if (_playerHp <= 0) {
        return true;
    }
    for (const EnemyState& foe : _enemies) {
        if (foe.alive) {
            return false;
        }
    }
    return true;
}

bool Battle::won() const {
    if (_playerHp <= 0) {
        return false;
    }
    for (const EnemyState& foe : _enemies) {
        if (foe.alive) {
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
            // 写在扣血的分支里而不是函数开头，是因为被盾全吃的那一下没打死任何人。
            _killedThisCard = true;
        }
        pushEvent(EventType::Damage, index, remain,
                  "-" + std::to_string(remain));

        // 烬痕按「真正掉的血」记账，而且只记活着的敌人 ——
        // 补最后一刀时它已经消散了，再留痕没有意义，还会让「可斩杀」的提示闪一下。
        if (recordsEmber && foe.alive) {
            const int gain = emberGainFromDamage(remain);
            if (gain > 0) {
                foe.ember += gain;
                // 飘字直接显示这条 text，所以只写「烬痕 +5」不带敌人名 ——
                // 它本来就已经飘在那只敌人头上了，名字再占两格反而看不清数字。
                pushEvent(EventType::Ember, index, gain,
                          "烬痕 +" + std::to_string(gain));
            }
        }

        // 梦游布：这一下够重就追加真伤。判在烬痕记账之后、目标还活着的时候 ——
        // 追加的 10 点不是这张牌打的，不该反过来被记成烬痕，也不该打在一具尸体上。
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
    // 于是护盾一点不减、芽芽的攻击加成和倒地增伤都不参与 ——
    // 「无视护盾」和「不吃任何加成」本来就是同一件事的两面，
    // 分成两条路径写，迟早会漏掉一边，变成「真伤也会被芽芽加成」。
    foe.hp -= amount;
    if (foe.hp <= 0) {
        foe.hp = 0;
        foe.alive = false;
        // 真伤也能构成「击杀」—— 烬爆打死的目标同样算这一张牌的战果。
        _killedThisCard = true;
    }
    // 用 Ember 事件类型：它只负责把字飘出来，颜色是真伤那一档暗橙。
    // 这里不推 EnemyDied —— 三个调用点各自有收尾，谁杀的多谁负责报丧。
    pushEvent(EventType::Ember, index, amount, label);
}

void Battle::applyBigHitBonus(int index, int dealt) {
    if (_mods.bigHitTrue <= 0 || _mods.bigHitThreshold <= 0) {
        return;
    }
    // 判「实际掉了多少血」而不是卡面数字：被盾吃掉的那部分没有打在身上，
    // 30 点的牌打在 20 点盾上也该只算 10。已经死掉的目标不追打。
    if (dealt < _mods.bigHitThreshold) {
        return;
    }
    if (index < 0 || index >= static_cast<int>(_enemies.size()) ||
        !_enemies[index].alive) {
        return;
    }

    dealTrueDamage(index, _mods.bigHitTrue,
                   "梦游 -" + std::to_string(_mods.bigHitTrue));
}

void Battle::applyEmberBurst(int index, int times) {
    EnemyState& foe = _enemies[index];
    if (!foe.alive || foe.ember <= 0) {
        return;
    }

    // 真的收到账了，才给这一张牌记一票（playCard 末尾统一加到 _emberBursts）。
    // 群体结算会走到这里三次，_burstsThisCard 变成 3 —— 但外面只加 1。
    ++_burstsThisCard;

    const int per = foe.ember;
    const int count = (times > 0) ? times : 1;

    // 一次结清：结算两次吃的是同一份烬痕，不是「第一次吃一半、第二次吃剩下」。
    // 那张牌的意思是「这份烬痕算两遍」，所以先清零再打，而不是边打边减。
    foe.ember = 0;
    pushEvent(EventType::Log, index, 0,
              foe.name + " 烬痕 " + std::to_string(per) + " 点结算");

    for (int t = 0; t < count && foe.alive; ++t) {
        dealTrueDamage(index, per, "烬 -" + std::to_string(per));

        // 梦游布：一发 30 点以上的结算也该算「单次伤害」——
        // 它本来就是给挽昼的巨额结算和琉音的倒地爆发准备的。
        // 放在结算之后、目标还活着的判断里，和普通伤害用同一把尺子。
        if (foe.alive) {
            applyBigHitBonus(index, per);
        }
    }

    if (!foe.alive) {
        pushEvent(EventType::EnemyDied, index, 0, foe.name + " 消散");
    }

    // 音擎（蜃炎梦火）：这次结算「够重」就给奖励。两条判据只算一次 ——
    //   ① 把它打死了；② 单次结算的点数达到 kEmberBigBurst。
    //
    // 第 ① 条只认烬痕致死，用普攻补最后一刀不算 —— 否则这道补偿就退化成
    // 「随便打死一个都有奖励」，不再是引导玩家「攒够了再结算」。
    // 第 ② 条是给 boss 战留的：击杀门槛是「烬痕 ≥ 剩余血量」，而烬痕只有掉血的一半，
    // 85 血的首领要走完三分之二的血条才追得上，在那之前她的音擎等于没有。
    //
    // 两条用 && 之外的关系写成「或」，但**不能各给一次**：一次结算同时满足两条时
    // （把一只 30 血的怪用 20 点结算打死）只结算一次，
    // 否则「打得越准，回得越多」，复利会从这里长出来。
    const bool bigBurst = (per >= kEmberBigBurst);
    // 一张牌只发一次奖励。群体结算逐只调用这个函数，不拦的话
    // 「筑万众之梦」打三只会回 3 能抽 6 张 —— 那已经不是奖励，是抽牌机器。
    // 逐只判而不是「先算总账」，是因为三只里可能只有一只够重：
    // 那一只该给，其余的不该因为「有人达标了」而被连坐或重复计。
    if (!_engineFiredThisCard && (!foe.alive || bigBurst)) {
        _engineFiredThisCard = true;
        if (_mods.emberKillEnergy > 0) {
            _energy += _mods.emberKillEnergy;
            pushEvent(EventType::Energy, kPlayerTarget, _mods.emberKillEnergy,
                      "烬痕回响 +" + std::to_string(_mods.emberKillEnergy));
        }
        if (_mods.emberKillDraw > 0) {
            drawCards(_mods.emberKillDraw);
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
        // 用 Log 而不是飘字：三只怪每回合各飘一个「-1」，屏幕上会糊成一片，
        // 而且这个数字玩家不需要当场读 —— 烬痕条的长度已经把答案画出来了。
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
    // 不拦的话每张推条牌都会重新触发一次「条满」：音擎会在同一个倒地窗口里
    // 反复回能，而玩家看到的是一条已经满格、却还在往上加的数字。
    if (foe.isStunned()) {
        pushEvent(EventType::Log, index, 0, foe.name + " 已倒地，失衡条已满");
        return;
    }

    foe.stagger += amount;
    // 飘字按「不超过条长」显示：一张失衡 12 打在 10 格的条上是 12/10，
    // 读起来像 bug。内部仍然保留真实累积值，breakStagger 会把它压回满格。
    const int shown = std::min(foe.stagger, foe.staggerThreshold);
    pushEvent(EventType::Stagger, index, amount,
              "失衡 " + std::to_string(shown) + "/" + std::to_string(foe.staggerThreshold));

    // 音擎不在这里回能 —— 它挂的是「条满倒地」那一刻，见 breakStagger()。
    // 跟着每一次推条回能会让能量在整回合里一直往上涨，而玩家要的是
    // 「推倒的那一下换成一张大牌」。两条曲线总量接近，但体感完全不同。

    // 打满即倒。用 if 不用 while：一张卡再猛也只换一次晕，
    // 免得以后出个「失衡 30」的卡变成连晕三回合。
    if (foe.stagger >= foe.staggerThreshold) {
        breakStagger(index);
    }
}

void Battle::triggerStaggerEnergy() {
    // 没这件音擎时 staggerEnergy 是 0，整个分支自然关掉 ——
    // 不需要另加一个「有没有被动」的开关，也不会在通用牌组里凭空多出能量。
    if (_mods.staggerEnergy <= 0) {
        return;
    }
    _energy += _mods.staggerEnergy;
    pushEvent(EventType::Energy, kPlayerTarget, _mods.staggerEnergy,
              "失衡回响 +" + std::to_string(_mods.staggerEnergy));
}

void Battle::breakStagger(int index) {
    EnemyState& foe = _enemies[index];

    // 已经倒地 = 这一次破条早就结算过了。再强制一次不该再飘一遍「失衡倒地」，
    // 更不该再回一次音擎的能量 —— 那会让两张「送客」在同一个倒地窗口里
    // 反复回能，把「先推倒再爆发」变成「原地刷能量」。想续回合请用 ExtendStagger。
    if (foe.isStunned()) {
        return;
    }

    // 条停在满格，不清零。
    // 「倒地时失衡值等于条长」于是天然成立 —— 以后「造成失衡值一半的伤害」
    // 这类牌在倒地窗口里读到的就是满额，不需要为它开一条特判。
    // 清零发生在站起来那一刻（recoverFromStagger），那才是「这一次失衡结算完了」。
    foe.stagger = foe.staggerThreshold;

    // 这里不再需要「已经倒着就不叠加」的判断 —— 上面已经提前返回了。
    foe.stunTurns = 1;

    pushEvent(EventType::Stunned, index, foe.stunTurns, foe.name + " 失衡倒地");

    // 音擎的唯一触发点：条推满、目标真的进入失衡状态。
    //
    // 放在这里而不是 addStagger，是因为「推条」是过程、「倒地」才是结果 ——
    // 琉音要的那笔能量，是拿来当场换一张大牌的，所以必须落在结果上。
    // 强制失衡也走这个函数，于是送客同样回能，不需要各写一份。
    triggerStaggerEnergy();
}

void Battle::recoverFromStagger(int index) {
    EnemyState& foe = _enemies[index];

    // 站起来的这一刻才清零 —— 上一次失衡的累积到这里才算结算完。
    foe.stagger = 0;

    // 条长折半，最多折 kMaxStaggerDecays 次。
    // 这是「同一条命里越来越容易被打倒」的全部来源：40 → 20 → 10。
    // 下一次打倒之后不再变短，否则小怪第三次就只剩 5 格，
    // 一场普通战会退化成「一张推条牌连晕到底」。
    if (foe.staggerDecays < kMaxStaggerDecays) {
        ++foe.staggerDecays;
        foe.staggerThreshold = std::max(1, foe.staggerThreshold / 2);
        // 用 Stagger 而不是 Log：这条变化要飘在敌人头上。
        // 条长缩了一半却只写在日志里的话，玩家下一次推条时会以为自己的牌变强了。
        pushEvent(EventType::Stagger, index, 0,
                  foe.name + " 失衡条缩短至 " + std::to_string(foe.staggerThreshold));
    }
}

void Battle::gainBlock(int amount) {
    if (amount <= 0) {
        return;
    }
    // 曾经这里有一层「锻铁衬 +2」的加成。那只遗物已经删了，
    // 现在没有任何邦布改「每张牌给多少盾」—— 所以直接加，不留一条空分支。
    _playerBlock += amount;
    pushEvent(EventType::Block, kPlayerTarget, amount,
              "护盾 +" + std::to_string(amount));
}

void Battle::healPlayer(int amount) {
    if (amount <= 0 || _playerHp <= 0) {
        return;
    }
    const int before = _playerHp;
    _playerHp = std::min(_playerMaxHp, _playerHp + amount);
    const int healed = _playerHp - before;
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

        // 敌人的护盾只保护「一个玩家回合」：它在自己的回合开始时清空，
        // 所以举盾加的那层盾刚好挡掉玩家下一次进攻，然后作废。
        // 不清空的话，举盾怪会一直滚雪球，到第六回合变成打不动的铁块。
        foe.block = 0;

        // 失衡倒地：跳过这回合的行动，醒来后照旧。
        // 计数的意义就在这里 —— 被「续控」推过的怪要连着站不起来两回合。
        if (foe.stunTurns > 0) {
            --foe.stunTurns;
            // 最后一格倒地数被消耗掉 = 它这一回合就要站起来。条清零、门槛折半
            // 都发生在这一刻，所以玩家会看到「倒地时 40/40 → 起身后 0/20」。
            if (foe.stunTurns == 0) {
                recoverFromStagger(i);
            }
            pushEvent(EventType::Stunned, i, foe.stunTurns, foe.name + " 行动被打断");
            planIntent(i);
            continue;
        }

        if (foe.intent.kind == Intent::Kind::Attack) {
            int remain = foe.intent.value;

            if (_playerBlock > 0) {
                const int absorbed = std::min(_playerBlock, remain);
                _playerBlock -= absorbed;
                remain -= absorbed;
                pushEvent(EventType::Block, kPlayerTarget, -absorbed,
                          "护盾抵消 " + std::to_string(absorbed));
            }

            if (remain > 0 && _mods.damageReduce > 0) {
                const int before = remain;
                remain = std::max(0, remain - _mods.damageReduce);
                if (remain < before) {
                    // 用 Log 而不是 Damage：飘一个「厚甲 减免 2」比飘一个负数好懂，
                    // 也不会被视图当成「掉了 2 点血」。
                    pushEvent(EventType::Log, kPlayerTarget, 0,
                              "厚甲 减免 " + std::to_string(before - remain));
                }
            }

            if (remain > 0) {
                _playerHp = std::max(0, _playerHp - remain);
                pushEvent(EventType::Damage, kPlayerTarget, remain,
                          foe.name + " 命中 -" + std::to_string(remain));
            }
        } else if (foe.intent.kind == Intent::Kind::Defend) {
            foe.block += foe.intent.value;
            pushEvent(EventType::Block, i, foe.intent.value,
                      foe.name + " 举盾 +" + std::to_string(foe.intent.value));
        }

        planIntent(i);
    }

    // 回合真正结束的那一刻，烬痕往下掉一格。放在所有敌人行动之后：
    // 它是「这一回合过去了」的后果，夹在敌人之间会让玩家看不清是谁抽走的。
    // 死亡的不掉（都已经不在场上了）。
    decayEmber();
}

void Battle::planIntent(int index) {
    EnemyState& foe = _enemies[index];

    if (foe.cycle <= 1 || foe.guard <= 0) {
        foe.intent.kind = Intent::Kind::Attack;
        foe.intent.value = foe.attack;
        foe.intent.label = "攻击 " + std::to_string(foe.attack);
        return;
    }

    // 用 (回合 + 下标) 让同一波敌人错开节奏：三只怪不会永远同时挥拳，
    // 玩家能看出「这只下回合要举盾，先打别的」。
    const int phase = (_turn + index) % foe.cycle;
    if (phase == foe.cycle - 1) {
        foe.intent.kind = Intent::Kind::Defend;
        foe.intent.value = foe.guard;
        foe.intent.label = "举盾 " + std::to_string(foe.guard);
    } else {
        foe.intent.kind = Intent::Kind::Attack;
        foe.intent.value = foe.attack;
        foe.intent.label = "攻击 " + std::to_string(foe.attack);
    }
}

void Battle::pushEvent(EventType type, int target, int value, const std::string& text) {
    GameEvent ev;
    ev.type = type;
    ev.target = target;
    ev.value = value;
    ev.text = text;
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
