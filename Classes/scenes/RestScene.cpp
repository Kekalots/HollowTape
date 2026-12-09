#include "scenes/RestScene.h"

#include "scenes/MapScene.h"
#include "scenes/RunContext.h"
#include "scenes/StartScene.h"
#include "ui/CardView.h"
#include "ui/UIKit.h"
#include "ui/Theme.h"
#include "audio/AudioManager.h"

#include "core/CardTable.h"
#include "core/MapData.h"
#include "core/RunState.h"

#include <algorithm>
#include <functional>
#include <new>
#include <vector>

USING_NS_CC;

namespace {

const float kPanelW = 400.0f;
const float kPanelH = 300.0f;
const float kPanelY = 370.0f;
const float kPanelGap = 470.0f;   // 两个面板中心之间的距离

// 锻打列表的一行。23 行 × 460 宽的清单比 22 张小卡清楚得多：
// 玩家在这一屏要看的不是「长什么样」，而是「换了之后多多少」。
const float kRowW = 500.0f;
const float kRowH = 46.0f;
const float kRowStep = 49.0f;
const float kColGap = 40.0f;
const int kRowsPerColMax = 11;

const float kGridCenterY = 350.0f;

const Color4F kTeal(0.36f, 0.88f, 0.96f, 1.0f);
const Color4F kGold(0.94f, 0.68f, 0.30f, 1.0f);

}

Scene* RestScene::createScene(int nodeIndex) {
    RestScene* ret = new (std::nothrow) RestScene();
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

bool RestScene::init() {
    if (!Scene::init()) {
        return false;
    }

    const Size visible = Director::getInstance()->getVisibleSize();
    UIKit::addBackdrop(this, Director::getInstance()->getVisibleOrigin(), visible,
                       UIKit::Backdrop::Depths, 110);

    if (!RunContext::hasRun() ||
        _nodeIndex < 0 ||
        _nodeIndex >= static_cast<int>(ht::mapNodes().size())) {
        Director::getInstance()->replaceScene(StartScene::createScene());
        return true;
    }

    _choiceLayer = Node::create();
    addChild(_choiceLayer, 1);
    _forgeLayer = Node::create();
    _forgeLayer->setVisible(false);
    addChild(_forgeLayer, 2);

    buildChoice();
    return true;
}

void RestScene::buildChoice() {
    _mode = Mode::Choice;
    _pending = -1;

    const Size visible = Director::getInstance()->getVisibleSize();
    const Vec2 origin = Director::getInstance()->getVisibleOrigin();
    const Vec2 center(origin.x + visible.width * 0.5f,
                      origin.y + visible.height * 0.5f);
    const float top = origin.y + visible.height;

    ht::RunState& run = RunContext::run();
    const ht::MapNode& node = ht::mapNodes()[_nodeIndex];

    auto* title = UIKit::label(node.name, 44, Color3B(220, 232, 244));
    title->setPosition(Vec2(center.x, top - 96.0f));
    _choiceLayer->addChild(title, 5);

    auto* sub = UIKit::label(
        StringUtils::format("整备点　·　HP %d / %d　·　只能选一项",
                            run.hp(), run.maxHp()),
        22, Color3B(112, 126, 146));
    sub->setPosition(Vec2(center.x, top - 148.0f));
    _choiceLayer->addChild(sub, 5);

    const bool hpFull = (run.hp() >= run.maxHp());
    const bool canForge = run.hasUpgradable();

    // 满血且没牌可锻：整备点本来就是空的，两个选项都得能点，
    // 否则玩家会被卡在一个什么都不能做的房间里。
    const bool restEnabled = !hpFull || !canForge;
    const bool forgeEnabled = canForge;

    // ---- 左：静修 ----
    {
        const std::string line2 = hpFull
            ? StringUtils::format("HP %d / %d　已满", run.hp(), run.maxHp())
            : StringUtils::format("HP %d → %d", run.hp(),
                                  std::min(run.maxHp(), run.hp() + node.healAmount));

        Node* panel = makePanel(center.x - kPanelGap * 0.5f, "静修", "恢复生命", line2,
                                restEnabled, kTeal, [this, restEnabled]() {
            if (!restEnabled) {
                setHint("生命已满　·　去锻打一张牌吧", Color3B(150, 138, 116));
                return;
            }
            chooseRest();
        });
        _choiceLayer->addChild(panel, 5);
    }

    // ---- 右：锻打 ----
    {
        int upgradable = 0;
        const std::vector<std::string>& deck = run.deck();
        for (int i = 0; i < static_cast<int>(deck.size()); ++i) {
            if (run.canUpgrade(i)) {
                ++upgradable;
            }
        }
        const std::string line2 = canForge
            ? StringUtils::format("可锻造 %d 张", upgradable)
            : std::string("所有牌都已锻过");

        Node* panel = makePanel(center.x + kPanelGap * 0.5f, "锻打", "强化牌组中的一张牌", line2,
                                forgeEnabled, kGold, [this, forgeEnabled]() {
            if (!forgeEnabled) {
                setHint("所有牌都锻过了　·　只能静修", Color3B(150, 138, 116));
                return;
            }
            openForge();
        });
        _choiceLayer->addChild(panel, 5);
    }

    _choiceHint = UIKit::label("", 20, Color3B(120, 132, 150));
    _choiceHint->setPosition(Vec2(center.x, origin.y + 140.0f));
    _choiceLayer->addChild(_choiceHint, 5);
    setHint(hpFull ? "生命已满　·　把这次整备换成一次锻打"
                   : "回血还是锻牌　·　这一项用完，整备点就结束了",
            Color3B(120, 132, 150));
}

// 一块 400×300 的选项面板。返回的 Node 以左下角为原点，
// 触区就是整块面板 —— 玩家会点中间那几个字，不会去点边框。
Node* RestScene::makePanel(float cx,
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
    const Color3B line1Color = enabled ? Color3B(150, 164, 182) : Color3B(80, 86, 96);
    const Color3B line2Color = enabled
        ? Color3B(static_cast<unsigned char>(accent.r * 255.0f),
                  static_cast<unsigned char>(accent.g * 255.0f),
                  static_cast<unsigned char>(accent.b * 255.0f))
        : Color3B(78, 82, 90);

    auto* titleLabel = UIKit::label(title, 40, titleColor);
    titleLabel->setPosition(Vec2(kPanelW * 0.5f, 205.0f));
    panel->addChild(titleLabel, 2);

    auto* l1 = UIKit::label(line1, 21, line1Color);
    l1->setPosition(Vec2(kPanelW * 0.5f, 122.0f));
    panel->addChild(l1, 2);

    auto* l2 = UIKit::label(line2, 20, line2Color);
    l2->setPosition(Vec2(kPanelW * 0.5f, 66.0f));
    panel->addChild(l2, 2);

    auto* listener = EventListenerTouchOneByOne::create();
    listener->setSwallowTouches(true);
    listener->onTouchBegan = [panel](Touch* touch, Event*) {
        const Vec2 local = panel->convertToNodeSpace(touch->getLocation());
        if (!Rect(0.0f, 0.0f, kPanelW, kPanelH).containsPoint(local)) {
            return false;
        }
        return true;
    };
    listener->onTouchEnded = [panel, onClick](Touch* touch, Event*) {
        const Vec2 local = panel->convertToNodeSpace(touch->getLocation());
        // 压暗的选项也接这一下：不推进流程，但要说清楚为什么点不动。
        // 点了没反应，玩家只会以为是 bug。
        if (Rect(0.0f, 0.0f, kPanelW, kPanelH).containsPoint(local) && onClick) {
            onClick();
        }
    };
    Director::getInstance()->getEventDispatcher()
        ->addEventListenerWithSceneGraphPriority(listener, panel);

    return panel;
}

void RestScene::chooseRest() {
    if (_busy) {
        return;
    }

    ht::RunState& run = RunContext::run();
    const ht::MapNode& node = ht::mapNodes()[_nodeIndex];

    const int before = run.hp();
    run.heal(node.healAmount);
    const int healed = run.hp() - before;

    if (healed > 0) {
        AudioManager::playHeal();
        finish(StringUtils::format("生命恢复 %d　·　继续下潜", healed),
               Color3B(150, 220, 180));
    } else {
        // 满血还把整备点用掉，等于白走一格。不拦着，但必须让他看清楚这件事。
        finish("生命已满　·　这次整备空耗", Color3B(150, 150, 150));
    }
}

void RestScene::openForge() {
    if (_busy || !RunContext::hasRun()) {
        return;
    }

    _mode = Mode::Forge;
    _pending = -1;

    if (!_forgeBuilt) {
        buildForge();
        _forgeBuilt = true;
    }

    // 升级牌的名字会变（斩击 → 斩击+），上一轮锻完再进来时得重新刷一遍。
    for (int i = 0; i < static_cast<int>(_rowNames.size()); ++i) {
        refreshRow(i);
    }
    redrawRows();

    _choiceLayer->setVisible(false);
    // 挂起选择屏的监听。引擎的事件分发不看节点是否可见
    // （EventDispatcher 只过滤 enabled / paused / registered），
    // 不挂起的话，锻打界面底下那两块「静修 / 锻打」面板照样会接住点击 ——
    // 在锻打界面空白处点一下，就会莫名其妙地把这一格用掉。
    Director::getInstance()->getEventDispatcher()
        ->pauseEventListenersForTarget(_choiceLayer, true);

    _forgeLayer->setVisible(true);
    // 兜底：万一这一层在别处被挂起过，进来也必须能点 ——
    // 这一屏没有返回键，点不动的结果就是把整备点变成死局。
    Director::getInstance()->getEventDispatcher()
        ->resumeEventListenersForTarget(_forgeLayer, true);

    setHint("点一张牌看变化，再点一次锻成　·　锻完这一格就结束",
            Color3B(120, 132, 150));
}

void RestScene::buildForge() {
    const Size visible = Director::getInstance()->getVisibleSize();
    const Vec2 origin = Director::getInstance()->getVisibleOrigin();
    const Vec2 center(origin.x + visible.width * 0.5f,
                      origin.y + visible.height * 0.5f);
    const float top = origin.y + visible.height;

    ht::RunState& run = RunContext::run();
    _deckCount = run.deckSize();

    const int cols = (_deckCount > kRowsPerColMax) ? 2 : 1;
    _rowsPerCol = (_deckCount + cols - 1) / cols;
    if (_rowsPerCol < 1) {
        _rowsPerCol = 1;
    }

    auto* title = UIKit::label("锻打", 40, Color3B(238, 218, 178));
    title->setPosition(Vec2(center.x, top - 44.0f));
    _forgeLayer->addChild(title, 5);

    auto* sub = UIKit::label(
        StringUtils::format("牌组 %d 张　·　HP %d / %d", _deckCount, run.hp(), run.maxHp()),
        20, Color3B(104, 116, 134));
    sub->setPosition(Vec2(center.x, top - 82.0f));
    _forgeLayer->addChild(sub, 5);

    // 这一屏没有「返回」：点下锻打就是一次承诺。
    // 能退回去的话，玩家可以先进来看一眼牌组有什么可锻的，再回去静修 ——
    // 于是"回血还是锻牌"这个二选一就没有成本了，整备点变成白送。
    // 真要反悔也只是换个行重新点，不影响「这一格只能做一件事」。

    _rowBg = DrawNode::create();
    _forgeLayer->addChild(_rowBg, 1);

    const std::vector<std::string>& deck = run.deck();
    for (int i = 0; i < _deckCount; ++i) {
        const Vec2 bl = rowOrigin(i);
        const ht::CardDef* card = ht::findCard(deck[i]);

        auto* name = UIKit::label(card ? card->name : deck[i], 21, Color3B(226, 236, 248));
        name->setAnchorPoint(Vec2(0.0f, 0.5f));
        name->setPosition(Vec2(bl.x + 18.0f, bl.y + kRowH * 0.5f));
        _forgeLayer->addChild(name, 3);
        _rowNames.push_back(name);

        auto* delta = UIKit::label("", 18, Color3B(140, 150, 165));
        delta->setAnchorPoint(Vec2(1.0f, 0.5f));
        delta->setPosition(Vec2(bl.x + kRowW - 14.0f, bl.y + kRowH * 0.5f));
        _forgeLayer->addChild(delta, 3);
        _rowDeltas.push_back(delta);

        refreshRow(i);
    }

    _forgeHint = UIKit::label("", 20, Color3B(120, 132, 150));
    _forgeHint->setPosition(Vec2(center.x, origin.y + 40.0f));
    _forgeLayer->addChild(_forgeHint, 5);

    // 一个监听器管整张清单，不为 22 行各建一个 —— 行会随牌组内容变，
    // 每行挂一个监听器的话，锻完一张还得去改那一行的回调。
    //
    // 挂在场景本身而不是 _forgeLayer 上：挂在层上会被
    // pauseEventListenersForTarget 一并挂起，而这一屏又没有返回键，
    // 一旦挂住就彻底点不动、无路可走。挂场景上是常驻的，
    // 靠 _mode 判断该不该响应，任何隐藏 / 挂起都影响不到它。
    auto* listener = EventListenerTouchOneByOne::create();
    listener->setSwallowTouches(true);
    listener->onTouchBegan = [this](Touch* touch, Event*) {
        if (_mode != Mode::Forge || _busy) {
            return false;
        }
        const Vec2 p = _forgeLayer->convertToNodeSpace(touch->getLocation());
        for (int i = 0; i < _deckCount; ++i) {
            const Vec2 bl = rowOrigin(i);
            if (Rect(bl.x, bl.y, kRowW, kRowH).containsPoint(p)) {
                clickRow(i);
                return true;
            }
        }
        return false;
    };
    Director::getInstance()->getEventDispatcher()
        ->addEventListenerWithSceneGraphPriority(listener, this);
}

Vec2 RestScene::rowOrigin(int deckIndex) const {
    const Size visible = Director::getInstance()->getVisibleSize();
    const Vec2 origin = Director::getInstance()->getVisibleOrigin();
    const float centerX = origin.x + visible.width * 0.5f;

    const int cols = (_deckCount > kRowsPerColMax) ? 2 : 1;
    const int col = (cols > 1) ? (deckIndex / _rowsPerCol) : 0;
    const int row = (cols > 1) ? (deckIndex % _rowsPerCol) : deckIndex;

    const float totalW = (cols > 1) ? (kRowW * 2.0f + kColGap) : kRowW;
    const float left = centerX - totalW * 0.5f;

    const float height = static_cast<float>(_rowsPerCol - 1) * kRowStep + kRowH;
    const float gridTop = kGridCenterY + height * 0.5f;

    return Vec2(left + static_cast<float>(col) * (kRowW + kColGap),
                gridTop - kRowH - static_cast<float>(row) * kRowStep);
}

void RestScene::redrawRows() {
    if (_rowBg == nullptr) {
        return;
    }
    _rowBg->clear();

    ht::RunState& run = RunContext::run();
    const std::vector<std::string>& deck = run.deck();

    for (int i = 0; i < _deckCount; ++i) {
        const Vec2 bl = rowOrigin(i);
        const Vec2 tr(bl.x + kRowW, bl.y + kRowH);

        const bool upgraded = (i < static_cast<int>(deck.size())) &&
                              ht::isUpgradedCard(deck[i]);
        const bool picked = (i == _pending);

        Color4F fill(0.075f, 0.085f, 0.105f, 1.0f);
        Color4F stroke(0.16f, 0.19f, 0.22f, 1.0f);
        if (upgraded) {
            fill = Color4F(0.055f, 0.055f, 0.06f, 1.0f);
            stroke = Color4F(0.15f, 0.14f, 0.12f, 1.0f);
        } else if (picked) {
            fill = Color4F(0.17f, 0.13f, 0.06f, 1.0f);
            stroke = kGold;
        }

        _rowBg->drawSolidRect(bl, tr, fill);
        _rowBg->drawRect(bl, tr, stroke);

        // 左边一条品质色，和卡面上的色带对得上，不靠颜色区分就只能读名字。
        const ht::CardDef* card = (i < static_cast<int>(deck.size()))
            ? ht::findCard(deck[i]) : nullptr;
        if (card != nullptr) {
            const Color3B c = CardView::rarityColor(card->rarity);
            _rowBg->drawSolidRect(Vec2(bl.x, bl.y), Vec2(bl.x + 4.0f, tr.y),
                                  upgraded ? Color4F(c.r / 255.0f * 0.45f,
                                                     c.g / 255.0f * 0.45f,
                                                     c.b / 255.0f * 0.45f, 1.0f)
                                           : Color4F(c.r / 255.0f, c.g / 255.0f,
                                                     c.b / 255.0f, 1.0f));
        }
    }
}

void RestScene::refreshRow(int deckIndex) {
    if (deckIndex < 0 || deckIndex >= static_cast<int>(_rowNames.size())) {
        return;
    }

    ht::RunState& run = RunContext::run();
    const std::vector<std::string>& deck = run.deck();
    if (deckIndex >= static_cast<int>(deck.size())) {
        return;
    }

    const std::string& id = deck[deckIndex];
    const ht::CardDef* card = ht::findCard(id);
    if (card == nullptr) {
        return;
    }

    _rowNames[deckIndex]->setString(card->name);

    if (ht::isUpgradedCard(id)) {
        _rowNames[deckIndex]->setColor(Color3B(150, 136, 108));
        _rowDeltas[deckIndex]->setString("已锻");
        _rowDeltas[deckIndex]->setColor(Color3B(120, 108, 88));
        return;
    }

    _rowNames[deckIndex]->setColor(Color3B(226, 236, 248));
    _rowDeltas[deckIndex]->setString(CardView::upgradeDelta(*card));
    _rowDeltas[deckIndex]->setColor(deckIndex == _pending
        ? CardView::upgradedColor() : Color3B(140, 150, 165));
}

void RestScene::clickRow(int deckIndex) {
    ht::RunState& run = RunContext::run();
    if (deckIndex < 0 || deckIndex >= run.deckSize()) {
        return;
    }

    if (!run.canUpgrade(deckIndex)) {
        if (ht::isUpgradedCard(run.deck()[deckIndex])) {
            setHint("这张牌已经锻过了", Color3B(150, 138, 116));
        } else {
            setHint("这张牌没有锻造图纸", Color3B(150, 138, 116));
        }
        return;
    }

    if (_pending != deckIndex) {
        _pending = deckIndex;
        // 只重刷旧的和新的两行，不重建整个列表 —— 更省事，也不会在
        // 触摸回调里把自己的节点删掉。
        for (int i = 0; i < static_cast<int>(_rowNames.size()); ++i) {
            refreshRow(i);
        }
        redrawRows();

        const ht::CardDef* base = ht::findCard(run.deck()[deckIndex]);
        const ht::CardDef* up = ht::findUpgrade(run.deck()[deckIndex]);
        setHint(StringUtils::format("%s → %s　·　再次点击确认",
                                    base ? base->name.c_str() : "",
                                    up ? up->name.c_str() : ""),
                CardView::upgradedColor());
        return;
    }

    confirmForge(deckIndex);
}

void RestScene::confirmForge(int deckIndex) {
    ht::RunState& run = RunContext::run();
    const ht::CardDef* up = ht::findUpgrade(run.deck()[deckIndex]);
    const std::string upName = up ? up->name : std::string("牌");

    if (!run.upgradeCard(deckIndex)) {
        setHint("锻造失败", Color3B(190, 130, 120));
        return;
    }

    _pending = -1;
    refreshRow(deckIndex);
    redrawRows();

    // 锻造成败在整备点里是终局事件：这一格用掉了，不回血，直接下潜。
    finish(StringUtils::format("「%s」已锻成", upName.c_str()),
           CardView::upgradedColor());
}

void RestScene::finish(const std::string& message, const Color3B& color) {
    if (_busy) {
        return;
    }
    _busy = true;

    setHint(message, color);

    ht::RunState& run = RunContext::run();
    run.completeNode();
    RunContext::saveRun();

    // 停一拍再走。玩家需要看见「这个节点真的过去了」，直接跳场景会让
    // 那一下点击显得没有发生过。
    runAction(Sequence::create(
        DelayTime::create(0.9f),
        CallFunc::create([]() {
            Director::getInstance()->replaceScene(MapScene::createScene());
        }),
        nullptr));
}

void RestScene::setHint(const std::string& text, const Color3B& color) {
    Label* target = (_mode == Mode::Forge) ? _forgeHint : _choiceHint;

    // 两屏都建好之前可能有提示先到，别让它落到空指针上。
    if (target == nullptr) {
        return;
    }
    target->setString(text);
    target->setColor(color);
}
