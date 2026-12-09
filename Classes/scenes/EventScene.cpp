#include "scenes/EventScene.h"

#include "scenes/MapScene.h"
#include "scenes/RunContext.h"
#include "scenes/StartScene.h"
#include "ui/CardView.h"
#include "ui/DeckList.h"
#include "ui/UIKit.h"
#include "ui/Theme.h"
#include "audio/AudioManager.h"

#include "core/CharacterTable.h"
#include "core/MapData.h"
#include "core/RelicTable.h"
#include "core/Rewards.h"
#include "core/RunState.h"

#include <algorithm>
#include <new>
#include <vector>

USING_NS_CC;

namespace {

const float kPanelW = 380.0f;
const float kPanelH = 240.0f;
const float kPanelY = 348.0f;      // 面板中心的高度
const float kPanelStep = 420.0f;   // 相邻两块中心的距离（380 + 40 的间隙）

const float kCardWidth = 200.0f;
const float kCardHeight = 270.0f;
const float kCardSpacing = 236.0f;
const float kCardY = 336.0f;

const Color4F kTeal(0.36f, 0.88f, 0.96f, 1.0f);
const Color4F kGold(0.94f, 0.68f, 0.30f, 1.0f);

Color4F toColor4F(const Color3B& c) {
    return Color4F(c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, 1.0f);
}

Color3B toColor3B(const Color4F& c) {
    auto channel = [](float v) -> unsigned char {
        if (v <= 0.0f) {
            return 0;
        }
        if (v >= 1.0f) {
            return 255;
        }
        return static_cast<unsigned char>(v * 255.0f);
    };
    return Color3B(channel(c.r), channel(c.g), channel(c.b));
}

}

Scene* EventScene::createScene(int nodeIndex) {
    EventScene* ret = new (std::nothrow) EventScene();
    if (ret == nullptr) {
        return nullptr;
    }
    ret->_nodeIndex = nodeIndex;
    if (ret->init()) {
        ret->autorelease();
        return ret;
    }
    delete ret;
    return nullptr;
}

bool EventScene::init() {
    if (!Scene::init()) {
        return false;
    }

    const Size visible = Director::getInstance()->getVisibleSize();
    const Vec2 origin = Director::getInstance()->getVisibleOrigin();
    const Vec2 center(origin.x + visible.width * 0.5f,
                      origin.y + visible.height * 0.5f);
    const float top = origin.y + visible.height;

    UIKit::addBackdrop(this, origin, visible, UIKit::Backdrop::Depths, 105);

    if (!RunContext::hasRun() ||
        _nodeIndex < 0 ||
        _nodeIndex >= static_cast<int>(ht::mapNodes().size())) {
        Director::getInstance()->replaceScene(StartScene::createScene());
        return true;
    }

    ht::RunState& run = RunContext::run();
    const ht::MapNode& node = ht::mapNodes()[_nodeIndex];
    _def = ht::findEvent(node.eventId);

    // 标题用地图节点上的名字。数据里写坏（Event 节点配了一个查不到的 eventId）时
    // 不崩、也不把玩家关在空房间里出不去：画一个只有「离开」的空房间。
    auto* title = UIKit::label(node.name, 40, Color3B(224, 232, 244));
    title->setPosition(Vec2(center.x, top - 88.0f));
    addChild(title, 5);

    auto* sub = UIKit::label(
        StringUtils::format("事件　·　HP %d / %d　·　¥ %d",
                            run.hp(), run.maxHp(), run.coins()),
        20, Color3B(112, 126, 146));
    sub->setPosition(Vec2(center.x, top - 132.0f));
    addChild(sub, 5);

    // 正文。\n 是数据里手工断好的，界面不改写 —— 调整文案时看到的就是最终那两行。
    // 位置贴着面板上沿留 40：正文多一行会往下压，所以别把这两行往上挪。
    auto* body = UIKit::label(
        (_def != nullptr) ? _def->body : std::string("这里什么也没有留下。"),
        20, Color3B(158, 172, 190));
    body->setHorizontalAlignment(TextHAlignment::CENTER);
    body->setPosition(Vec2(center.x, 514.0f));
    addChild(body, 5);

    _hint = UIKit::label("", 19, Color3B(120, 132, 150));
    _hint->setPosition(Vec2(center.x, 168.0f));
    addChild(_hint, 5);

    const int count = (_def != nullptr) ? static_cast<int>(_def->options.size()) : 0;
    _optionRelics.assign(count, std::string());

    // 遗物候选。
    //
    // 种子由「本局种子 + 节点下标」派生，所以同一格反复进出看到的是同一对遗物 ——
    // 否则退出重进就等于免费重摇，玩家会把换遗物当成刷初始。
    if (count > 0) {
        int relicNeeded = 0;
        for (const ht::EventOption& opt : _def->options) {
            if (opt.action == ht::EventAction::GainRelic) {
                ++relicNeeded;
            }
        }
        if (relicNeeded > 0) {
            const std::uint32_t seed = run.seed() +
                static_cast<std::uint32_t>(_nodeIndex + 1) * 405829u + 977u;

            const std::vector<std::string> rolled = ht::rollEventRelics(
                seed, run.relics(), relicNeeded);

            // 按顺序填给 GainRelic 选项。抽出来的比需要的少（池子见底）时，
            // 多出来的选项会是空 id —— 界面会把它压暗并说明原因，而不是给一件重复的。
            int next = 0;
            for (int i = 0; i < count; ++i) {
                if (_def->options[i].action != ht::EventAction::GainRelic) {
                    continue;
                }
                if (next < static_cast<int>(rolled.size())) {
                    _optionRelics[i] = rolled[next++];
                }
            }
        }

        // 「带走一张」的三张候选。池子和精英战同一档，因为在位置上它换掉的就是
        // 一场精英：不走战斗，拿战斗该给的那一档。
        bool wantsCard = false;
        for (const ht::EventOption& opt : _def->options) {
            if (opt.action == ht::EventAction::GainCard) {
                wantsCard = true;
                break;
            }
        }
        if (wantsCard) {
            const std::uint32_t seed = run.seed() +
                static_cast<std::uint32_t>(_nodeIndex + 1) * 660733u + 71u;
            _cards = ht::rollRewards(ht::rewardPoolFor(ht::NodeKind::Elite), seed, 3,
                                     run.character());
        }
    }

    _optionLayer = Node::create();
    addChild(_optionLayer, 6);

    buildOptions();

    // —— 离开 ——
    // 每个事件都必须能走开，所以它不写进数据表，由界面统一给。
    // 位置放在最下面中间：那几块面板是「做什么」，这个是「什么都不做」，
    // 分开摆才不会有人手滑。
    _leaveButton = UIKit::textButton("离开", Size(200.0f, 52.0f), [this]() {
        leave();
    });
    _leaveButton->setPosition(Vec2(center.x, origin.y + 92.0f));
    _optionLayer->addChild(_leaveButton, 10);

    // 默认提示：说明这一格能用掉一次，用完就走。
    // 有不能点的选项时，第一句就要说清为什么 —— 别让他先点一下再知道。
    std::string blocked;
    for (int i = 0; i < count; ++i) {
        if (!ht::eventOptionUsable(run, _def->options[i], _optionRelics[i])) {
            blocked = ht::eventOptionBlockedReason(run, _def->options[i], _optionRelics[i]);
            break;
        }
    }
    if (count == 0) {
        setHint("这一格什么也没有留下　·　直接离开", Color3B(120, 120, 120));
    } else if (!blocked.empty()) {
        setHint(blocked, Color3B(150, 138, 116));
    } else {
        setHint("只能选一项　·　选完这一格就结束了", Color3B(120, 132, 150));
    }

    setMode(Mode::Options);
    return true;
}

void EventScene::setMode(Mode mode) {
    _mode = mode;

    // 可见性不代表可点：三块面板和牌组清单摆在同一片区域，
    // 不挂起的话，点清单上的一行会同时触发底下的选项。
    //
    // 恢复必须显式调 resume —— recursive 的挂起连子节点的监听一起停，
    // 再 pause 一次只会更停，解不开。
    auto* dispatcher = Director::getInstance()->getEventDispatcher();

    if (_optionLayer != nullptr) {
        _optionLayer->setVisible(mode == Mode::Options);
        if (mode == Mode::Options) {
            dispatcher->resumeEventListenersForTarget(_optionLayer, true);
        } else {
            dispatcher->pauseEventListenersForTarget(_optionLayer, true);
        }
    }
    if (_purgeList != nullptr) {
        _purgeList->setActive(mode == Mode::Purge);
    }
    if (_swapList != nullptr) {
        _swapList->setActive(mode == Mode::Swap);
    }
    if (_takeLayer != nullptr) {
        _takeLayer->setVisible(mode == Mode::Take);
        if (mode == Mode::Take) {
            dispatcher->resumeEventListenersForTarget(_takeLayer, true);
        } else {
            dispatcher->pauseEventListenersForTarget(_takeLayer, true);
        }
    }

    // 清单铺到 y≈82，事件那条提示行在 168 —— 会正好压在行中间。
    if (_hint != nullptr) {
        _hint->setVisible(mode != Mode::Purge && mode != Mode::Swap);
    }
}

void EventScene::buildOptions() {
    if (_def == nullptr) {
        return;
    }

    ht::RunState& run = RunContext::run();
    const Size visible = Director::getInstance()->getVisibleSize();
    const Vec2 origin = Director::getInstance()->getVisibleOrigin();
    const Vec2 center(origin.x + visible.width * 0.5f,
                      origin.y + visible.height * 0.5f);

    const int count = static_cast<int>(_def->options.size());

    // 三块以内都按同一套间距排（两块就是左右各一，三块居中展开）。
    for (int i = 0; i < count; ++i) {
        const ht::EventOption& opt = _def->options[i];
        const std::string& relicId = _optionRelics[i];
        const bool usable = ht::eventOptionUsable(run, opt, relicId);

        std::string panelTitle;
        std::string line1;
        std::string line2;
        Color4F accent = kTeal;

        switch (opt.action) {
            case ht::EventAction::Heal: {
                panelTitle = opt.label;
                accent = kTeal;
                line1 = StringUtils::format("回复 %d 点生命", opt.heal);
                line2 = StringUtils::format(
                    "HP %d → %d", run.hp(),
                    std::min(run.maxHp(), run.hp() + opt.heal));
                break;
            }
            case ht::EventAction::PayHeal: {
                panelTitle = opt.label;
                accent = kGold;
                line1 = StringUtils::format("支付 %d 金　·　回复 %d 点生命",
                                            opt.cost, opt.heal);
                line2 = StringUtils::format(
                    "HP %d → %d　·　¥ %d → %d", run.hp(),
                    std::min(run.maxHp(), run.hp() + opt.heal),
                    run.coins(), std::max(0, run.coins() - opt.cost));
                break;
            }
            case ht::EventAction::GainRelic: {
                const ht::RelicDef* relic = ht::findRelic(relicId);
                if (relic != nullptr) {
                    // 面板标题就是邦布名：这一屏要回答的问题是「带哪一只」，
                    // 名字不给足，玩家就得先在脑子里对一遍别的界面。
                    panelTitle = relic->name;
                    accent = toColor4F(CardView::rarityColor(relic->tier));
                    line1 = StringUtils::format("邦布　·　%s", relic->glyph.c_str());
                    line2 = relic->text;
                } else {
                    panelTitle = opt.label;
                    line1 = "这里已经没有能拿走的东西";
                    line2 = "";
                }
                break;
            }
            case ht::EventAction::GainCoins: {
                panelTitle = opt.label;
                accent = kGold;
                line1 = StringUtils::format("获得 %d 金币", opt.coins);
                line2 = StringUtils::format("¥ %d → %d", run.coins(),
                                            run.coins() + opt.coins);
                break;
            }
            case ht::EventAction::PurgeCard: {
                panelTitle = opt.label;
                accent = kTeal;
                line1 = "从牌组里删掉一张牌";
                line2 = StringUtils::format("牌组 %d 张　·　删完更薄", run.deckSize());
                break;
            }
            case ht::EventAction::GainCard: {
                panelTitle = opt.label;
                accent = toColor4F(CardView::rarityColor(ht::Rarity::Rare));
                line1 = "三张里挑一张加入牌组";
                // 牌组满的时候不压暗，但必须在点进去之前就说清楚会发生什么 ——
                // 玩家点了「带走一张」再发现要删牌，和一开始就知道，是两种心情。
                line2 = (run.deckSize() >= ht::RunState::kMaxDeckSize)
                    ? std::string("牌组已满　·　先删一张再放入")
                    : std::string("档位同精英战　·　A / S");
                break;
            }
        }

        const float cx = center.x +
            (static_cast<float>(i) - (static_cast<float>(count) - 1.0f) * 0.5f) * kPanelStep;

        Node* panel = makePanel(cx, panelTitle, line1, line2, usable, accent,
                                [this, i]() {
            choose(i);
        });
        _optionLayer->addChild(panel, 0);
    }
}

void EventScene::openPurge() {
    if (_busy || !RunContext::hasRun()) {
        return;
    }
    if (_purgeList == nullptr) {
        buildPurge();
    }
    if (_purgeList == nullptr) {
        return;
    }
    setMode(Mode::Purge);
}

void EventScene::buildPurge() {
    ht::RunState& run = RunContext::run();
    _purgeList = ht::DeckList::create(
        ht::DeckList::Action::Remove, run, "忘掉一张",
        StringUtils::format("牌组 %d 张　·　HP %d / %d", run.deckSize(),
                            run.hp(), run.maxHp()));
    if (_purgeList == nullptr) {
        return;
    }

    // 事件里给一个返回：这里的三个选项是并列的待遇，不该因为点了「忘掉一张」
    // 就再也看不到另外两项。换乘节点那边相反 —— 那里是二选一，点了就是承诺。
    _purgeList->setOnCancel([this]() {
        setMode(Mode::Options);
        setHint("只能选一项　·　选完这一格就结束了", Color3B(120, 132, 150));
    });
    _purgeList->setOnDone([this](const std::string& message) {
        finish(message, Color3B(150, 220, 180));
    });

    addChild(_purgeList, 7);
}

void EventScene::openTake() {
    if (_busy || !RunContext::hasRun()) {
        return;
    }
    if (_cards.empty()) {
        setHint("这里没有可以带走的东西", Color3B(150, 138, 116));
        return;
    }
    if (_takeLayer == nullptr) {
        buildTake();
    }
    if (_takeLayer == nullptr) {
        return;
    }
    setMode(Mode::Take);
    const bool deckFull =
        RunContext::run().deckSize() >= ht::RunState::kMaxDeckSize;
    setHint(deckFull ? "牌组已满　·　挑一张，再删一张"
                     : "三张里挑一张加入牌组",
            Color3B(120, 132, 150));
}

void EventScene::buildTake() {
    const int count = static_cast<int>(_cards.size());
    if (count <= 0) {
        return;
    }

    _takeLayer = Node::create();
    addChild(_takeLayer, 7);

    const Size visible = Director::getInstance()->getVisibleSize();
    const Vec2 origin = Director::getInstance()->getVisibleOrigin();
    const Vec2 center(origin.x + visible.width * 0.5f,
                      origin.y + visible.height * 0.5f);

    ht::RunState& run = RunContext::run();

    for (int i = 0; i < count; ++i) {
        const ht::CardDef* card = ht::findCard(_cards[i]);
        if (card == nullptr) {
            continue;
        }

        const float x = center.x +
            (static_cast<float>(i) - (static_cast<float>(count) - 1.0f) * 0.5f) * kCardSpacing;

        Node* face = CardView::create(*card, Size(kCardWidth, kCardHeight), false);
        face->setAnchorPoint(Vec2(0.5f, 0.5f));
        face->setPosition(Vec2(x, kCardY));
        _takeLayer->addChild(face, 2);

        // 品质写在卡上面：「这是 A 还是 S」比卡面任何一行都更能决定要不要拿。
        const Color3B accent = CardView::rarityColor(card->rarity);
        auto* rarityLabel = UIKit::label(
            StringUtils::format("%s 级　·　%s", ht::rarityLetter(card->rarity),
                                ht::rarityName(card->rarity)),
            card->rarity == ht::Rarity::Legendary ? 26 : 24, accent);
        rarityLabel->setPosition(Vec2(x, kCardY + kCardHeight * 0.5f + 34.0f));
        _takeLayer->addChild(rarityLabel, 2);

        const int owned = run.countCard(_cards[i]);
        auto* ownedLabel = UIKit::label(
            owned > 0 ? StringUtils::format("牌组中已有 ×%d", owned)
                      : std::string("牌组中没有"),
            18, owned > 0 ? Color3B(126, 140, 158) : Color3B(98, 116, 108));
        ownedLabel->setPosition(Vec2(x, kCardY - kCardHeight * 0.5f - 26.0f));
        _takeLayer->addChild(ownedLabel, 2);

        auto* listener = EventListenerTouchOneByOne::create();
        listener->setSwallowTouches(true);
        listener->onTouchBegan = [face](Touch* touch, Event*) {
            const Vec2 local = face->convertToNodeSpace(touch->getLocation());
            if (!Rect(0.0f, 0.0f, kCardWidth, kCardHeight).containsPoint(local)) {
                return false;
            }
            face->setScale(1.03f);
            return true;
        };
        listener->onTouchEnded = [this, face, i](Touch* touch, Event*) {
            face->setScale(1.0f);
            const Vec2 local = face->convertToNodeSpace(touch->getLocation());
            if (Rect(0.0f, 0.0f, kCardWidth, kCardHeight).containsPoint(local)) {
                takeCard(i);
            }
        };
        listener->onTouchCancelled = [face](Touch*, Event*) {
            face->setScale(1.0f);
        };
        Director::getInstance()->getEventDispatcher()
            ->addEventListenerWithSceneGraphPriority(listener, face);
    }

    auto* back = UIKit::textButton("返回", Size(180.0f, 48.0f), [this]() {
        if (_busy) {
            return;
        }
        setMode(Mode::Options);
        setHint("只能选一项　·　选完这一格就结束了", Color3B(120, 132, 150));
    });
    back->setPosition(Vec2(center.x, origin.y + 56.0f));
    _takeLayer->addChild(back, 10);
}

void EventScene::takeCard(int index) {
    if (_busy || _mode != Mode::Take) {
        return;
    }
    if (index < 0 || index >= static_cast<int>(_cards.size())) {
        return;
    }

    ht::RunState& run = RunContext::run();

    // 牌组满了：先让玩家删一张腾位置，删完再把这张放进去。
    //
    // 早先是直接拒绝（「牌组已满 · 带不走了」）。但战斗结算后的三选一
    // 已经是「先删再加」，同一个动作在两个入口给出两种待遇，玩家会当成 bug。
    if (run.deckSize() >= ht::RunState::kMaxDeckSize) {
        _pendingCard = _cards[index];
        openSwap();
        return;
    }

    const ht::CardDef* card = ht::findCard(_cards[index]);
    const std::string name = card ? card->name : std::string("牌");
    if (!run.addCard(_cards[index])) {
        setHint("这张牌没能放进牌组", Color3B(190, 130, 120));
        return;
    }

    finish(StringUtils::format("「%s」已收入牌组", name.c_str()),
           Color3B(150, 220, 180));
}

void EventScene::openSwap() {
    if (_busy || !RunContext::hasRun() || _pendingCard.empty()) {
        return;
    }
    if (_swapList == nullptr) {
        buildSwap();
    }
    if (_swapList == nullptr) {
        // 建不出来就别把玩家关在这一屏：直接收下，addCard 自己会判上限。
        const std::string picked = _pendingCard;
        _pendingCard.clear();
        const ht::CardDef* card = ht::findCard(picked);
        if (!picked.empty() && RunContext::run().addCard(picked) && card != nullptr) {
            finish(StringUtils::format("「%s」已收入牌组", card->name.c_str()),
                   Color3B(150, 220, 180));
        } else {
            finish("牌组还是满的　·　这张没能收下", Color3B(190, 130, 120));
        }
        return;
    }
    setMode(Mode::Swap);
    // 提示走清单自己那条：这一屏的事件提示行是隐藏的（清单会压到它上面）。
    _swapList->setHint("先删掉一张，删完这张新牌就进来", Color3B(150, 138, 116));
}

void EventScene::buildSwap() {
    ht::RunState& run = RunContext::run();
    _swapList = ht::DeckList::create(
        ht::DeckList::Action::Remove, run, "先删一张",
        StringUtils::format("牌组 %d 张　·　删完就把新牌放进去", run.deckSize()));
    if (_swapList == nullptr) {
        return;
    }

    // 这里给返回：选中的那张还没定下来，玩家随时可以回去换一张别的。
    _swapList->setOnCancel([this]() {
        _pendingCard.clear();
        setMode(Mode::Take);
        setHint("三张里挑一张加入牌组", Color3B(120, 132, 150));
    });
    _swapList->setOnDone([this](const std::string& message) {
        ht::RunState& run = RunContext::run();
        const std::string picked = _pendingCard;
        _pendingCard.clear();

        const ht::CardDef* card = picked.empty() ? nullptr : ht::findCard(picked);
        if (card == nullptr) {
            // 没有待换的牌：说明这是纯粹「忘掉一张」那条路（用不到这里，
            // 但两条路共用同一个回调形状时，兜底比假设安全）。
            finish(message, Color3B(150, 220, 180));
            return;
        }
        if (!run.addCard(picked)) {
            finish("牌组还是满的　·　这张没能收下", Color3B(190, 130, 120));
            return;
        }
        finish(StringUtils::format("「%s」已收入牌组　·　%s",
                                   card->name.c_str(), message.c_str()),
               Color3B(150, 220, 180));
    });

    addChild(_swapList, 8);
}

Node* EventScene::makePanel(float cx,
                            const std::string& title,
                            const std::string& line1,
                            const std::string& line2,
                            bool enabled,
                            const Color4F& accent,
                            const std::function<void()>& onClick) {
    auto* panel = Node::create();
    panel->setContentSize(Size(kPanelW, kPanelH));
    panel->setAnchorPoint(Vec2(0.0f, 0.0f));
    panel->setPosition(Vec2(cx - kPanelW * 0.5f, kPanelY - kPanelH * 0.5f));

    auto* bg = DrawNode::create();
    const Color4F fill = enabled ? Color4F(0.075f, 0.090f, 0.115f, 1.0f)
                                 : Color4F(0.050f, 0.055f, 0.065f, 1.0f);
    const Color4F stroke = enabled ? Color4F(accent.r * 0.55f, accent.g * 0.55f,
                                             accent.b * 0.55f, 1.0f)
                                   : Color4F(0.14f, 0.15f, 0.17f, 1.0f);
    // 圆角面板 + 右下投影；顶部色带只圆顶角，和卡牌是同一套语言。
    UIKit::drawPanel(bg, Vec2(0.0f, 0.0f), Size(kPanelW, kPanelH), fill, 14.0f,
                     stroke, 1.5f, Color4F(0.0f, 0.0f, 0.0f, 0.30f), 3.0f);
    UIKit::drawTopPanel(bg, Vec2(0.0f, kPanelH - 5.0f), Size(kPanelW, 5.0f),
                        enabled ? accent : Color4F(stroke.r, stroke.g, stroke.b, 1.0f),
                        14.0f);
    panel->addChild(bg, 0);

    const Color3B titleColor = enabled ? Color3B(232, 240, 250) : Color3B(96, 102, 112);
    const Color3B line1Color = enabled ? toColor3B(accent) : Color3B(82, 88, 98);
    const Color3B line2Color = enabled ? Color3B(150, 164, 182) : Color3B(78, 84, 94);

    auto* titleLabel = UIKit::label(title, 32, titleColor);
    titleLabel->setPosition(Vec2(kPanelW * 0.5f, 172.0f));
    panel->addChild(titleLabel, 2);

    auto* l1 = UIKit::label(line1, 19, line1Color);
    l1->setPosition(Vec2(kPanelW * 0.5f, 118.0f));
    panel->addChild(l1, 2);

    auto* l2 = UIKit::label(line2, 19, line2Color);
    l2->setPosition(Vec2(kPanelW * 0.5f, 74.0f));
    panel->addChild(l2, 2);

    auto* listener = EventListenerTouchOneByOne::create();
    listener->setSwallowTouches(true);
    listener->onTouchBegan = [panel](Touch* touch, Event*) {
        const Vec2 local = panel->convertToNodeSpace(touch->getLocation());
        return Rect(0.0f, 0.0f, kPanelW, kPanelH).containsPoint(local);
    };
    listener->onTouchEnded = [panel, onClick](Touch* touch, Event*) {
        const Vec2 local = panel->convertToNodeSpace(touch->getLocation());
        // 压暗的选项也接这一下：不推进流程，但要说清楚为什么点不动。
        if (Rect(0.0f, 0.0f, kPanelW, kPanelH).containsPoint(local) && onClick) {
            onClick();
        }
    };
    Director::getInstance()->getEventDispatcher()
        ->addEventListenerWithSceneGraphPriority(listener, panel);

    return panel;
}

void EventScene::choose(int optionIndex) {
    // _mode 这一层判断是兜底：面板已经挂起了，但挂起逻辑只要有一处漏写，
    // 点击就会在子界面底下把这一格用掉 —— 那种 bug 从画面上完全看不出来。
    if (_busy || _mode != Mode::Options || _def == nullptr) {
        return;
    }
    if (optionIndex < 0 || optionIndex >= static_cast<int>(_def->options.size())) {
        return;
    }

    ht::RunState& run = RunContext::run();
    const ht::EventOption& opt = _def->options[optionIndex];
    const std::string& relicId = _optionRelics[optionIndex];

    // 判据和「压暗」用的是同一个函数：界面说能点、这里却拒绝，
    // 才是真正难查的那种不一致。
    if (!ht::eventOptionUsable(run, opt, relicId)) {
        setHint(ht::eventOptionBlockedReason(run, opt, relicId), Color3B(150, 138, 116));
        return;
    }

    // 这两项要玩家先挑一张牌，挑完才结算 —— 不能走下面那条「结算即结束」的路。
    if (opt.action == ht::EventAction::PurgeCard) {
        openPurge();
        return;
    }
    if (opt.action == ht::EventAction::GainCard) {
        openTake();
        return;
    }

    const ht::EventOutcome outcome = ht::applyEventOption(run, opt, relicId);
    if (!outcome.ok) {
        setHint(outcome.message, Color3B(168, 140, 130));
        return;
    }

    // 两处治疗选项（掬一口 / 接满水囊）共用这一个结算出口。
    if (opt.action == ht::EventAction::Heal || opt.action == ht::EventAction::PayHeal) {
        AudioManager::playHeal();
    }

    finish(outcome.message, Color3B(150, 220, 180));
}

void EventScene::leave() {
    if (_busy) {
        return;
    }
    finish("你离开了这里", Color3B(140, 150, 165));
}

void EventScene::finish(const std::string& message, const Color3B& color) {
    if (_busy) {
        return;
    }
    _busy = true;

    setHint(message, color);

    ht::RunState& run = RunContext::run();
    run.completeNode();
    RunContext::saveRun();

    // 停一拍再走。玩家需要看见「这一下换到了什么」，
    // 立刻切场景会让那一下点击像是没生效。
    runAction(Sequence::create(
        DelayTime::create(0.9f),
        CallFunc::create([]() {
            Director::getInstance()->replaceScene(MapScene::createScene());
        }),
        nullptr));
}

void EventScene::setHint(const std::string& text, const Color3B& color) {
    if (_hint == nullptr) {
        return;
    }
    _hint->setString(text);
    _hint->setColor(color);
}
