#include "scenes/PassageScene.h"

#include "scenes/MapScene.h"
#include "scenes/RunContext.h"
#include "scenes/StartScene.h"
#include "ui/CardView.h"
#include "ui/DeckList.h"
#include "ui/UIKit.h"

#include "core/EventTable.h"
#include "core/MapData.h"
#include "core/RelicTable.h"

#include <algorithm>
#include <new>
#include <vector>

USING_NS_CC;

namespace {

const float kPanelW = 380.0f;
const float kPanelH = 240.0f;
const float kPanelY = 348.0f;
const float kPanelStep = 420.0f;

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

Scene* PassageScene::createScene(int nodeIndex) {
    PassageScene* ret = new (std::nothrow) PassageScene();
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

bool PassageScene::init() {
    if (!Scene::init()) {
        return false;
    }

    const Size visible = Director::getInstance()->getVisibleSize();
    const Vec2 origin = Director::getInstance()->getVisibleOrigin();
    const Vec2 center(origin.x + visible.width * 0.5f,
                      origin.y + visible.height * 0.5f);
    const float top = origin.y + visible.height;

    auto* bg = LayerColor::create(Color4B(8, 9, 12, 255));
    bg->setContentSize(visible);
    addChild(bg, -1);

    if (!RunContext::hasRun() ||
        _nodeIndex < 0 ||
        _nodeIndex >= static_cast<int>(ht::mapNodes().size())) {
        Director::getInstance()->replaceScene(StartScene::createScene());
        return true;
    }

    ht::RunState& run = RunContext::run();
    const ht::MapNode& node = ht::mapNodes()[_nodeIndex];

    // 回满血就写在这一屏的第一帧，而不是「打完首领时顺手加满」。
    // 换乘节点是一个玩家会停下来的地方，血条在这里跳回满格，读起来才是
    // 「这一层结束了」；在结算画面里悄悄加满，玩家会以为是自己漏看了什么。
    run.heal(run.maxHp());
    RunContext::saveRun();

    // 标题带层号：这一屏是玩家唯一一次「意识到自己到了第几层」的机会。
    const int floor = run.currentFloor();
    auto* title = UIKit::label(node.name, 40, Color3B(224, 232, 244));
    title->setPosition(Vec2(center.x, top - 92.0f));
    addChild(title, 5);

    auto* sub = UIKit::label(
        StringUtils::format("第 %d / %d 层　·　换乘　·　HP %d / %d（已回满）",
                            floor + 1, ht::kMapFloorCount, run.hp(), run.maxHp()),
        20, Color3B(112, 146, 158));
    sub->setPosition(Vec2(center.x, top - 136.0f));
    addChild(sub, 5);

    // 抽两只邦布。种子仍然由「本局种子 + 节点下标」派生 ——
    // 这一格半途退出再进来，看到的是同一对，不给刷初始留口子。
    const std::uint32_t seed = run.seed() +
        static_cast<std::uint32_t>(_nodeIndex + 1) * 405829u + 977u;
    _relics = ht::rollEventRelics(seed, run.relics(), 2);

    _hint = UIKit::label("", 19, Color3B(120, 132, 150));
    _hint->setPosition(Vec2(center.x, 168.0f));
    addChild(_hint, 8);

    _choiceLayer = Node::create();
    addChild(_choiceLayer, 6);

    _relicLayer = Node::create();
    addChild(_relicLayer, 6);

    buildChoice();
    buildRelic();

    auto* leaveButton = UIKit::textButton("离开", Size(200.0f, 52.0f), [this]() {
        leave();
    });
    leaveButton->setPosition(Vec2(center.x, origin.y + 92.0f));
    addChild(leaveButton, 10);

    // 两个方向都点不动时的说明要分开写：玩家需要知道是「这张图上没得选了」，
    // 还是「我自己已经拿满了」。
    const bool canForge = run.hasUpgradable();
    const bool hasRelic = !_relics.empty();
    if (!canForge && !hasRelic) {
        setHint("邦布已收齐，牌也锻完了　·　只能离开", Color3B(150, 138, 116));
    } else if (!canForge) {
        setHint("所有牌都锻过了　·　领一只邦布，或直接离开", Color3B(150, 138, 116));
    } else if (!hasRelic) {
        setHint("已获得全部邦布　·　升级一张牌，或直接离开", Color3B(150, 138, 116));
    } else {
        setHint("只能选一项　·　升级一张牌，或领一只邦布", Color3B(120, 132, 150));
    }

    setMode(Mode::Choice);
    return true;
}

void PassageScene::setMode(Mode mode) {
    _mode = mode;

    _choiceLayer->setVisible(mode == Mode::Choice);
    _relicLayer->setVisible(mode == Mode::Relic);
    if (_forge != nullptr) {
        _forge->setActive(mode == Mode::Forge);
    }

    // 可见性只管绘制。两层面板摆的是同一组坐标，不一起挂起监听的话，
    // 点击会同时落到「打开邦布面板」和「选中第一只邦布」上。
    //
    // 必须显式 resume：recursive 的挂起会连子节点的监听一起停掉，
    // 只靠「再 pause 一次」是解不开的（pause 只会更停，不会恢复）。
    auto* dispatcher = Director::getInstance()->getEventDispatcher();
    if (mode == Mode::Choice) {
        dispatcher->resumeEventListenersForTarget(_choiceLayer, true);
        dispatcher->pauseEventListenersForTarget(_relicLayer, true);
    } else {
        dispatcher->pauseEventListenersForTarget(_choiceLayer, true);
        dispatcher->resumeEventListenersForTarget(_relicLayer, true);
    }
}

void PassageScene::buildChoice() {
    ht::RunState& run = RunContext::run();

    const Vec2 origin = Director::getInstance()->getVisibleOrigin();
    const Size visible = Director::getInstance()->getVisibleSize();
    const float cx0 = origin.x + visible.width * 0.5f;

    int upgradable = 0;
    const std::vector<std::string>& deck = run.deck();
    for (int i = 0; i < static_cast<int>(deck.size()); ++i) {
        if (run.canUpgrade(i)) {
            ++upgradable;
        }
    }
    const bool canForge = run.hasUpgradable();

    Node* forgePanel = makePanel(
        cx0 - kPanelStep * 0.5f,
        "升级一张牌",
        canForge ? std::string("把牌组里的一张换成升级形态")
                 : std::string("所有牌都已是升级形态"),
        canForge ? StringUtils::format("可锻 %d 张", upgradable)
                 : std::string("这里没有可锻的牌"),
        canForge, kTeal,
        [this, canForge]() {
            if (!canForge) {
                setHint("所有牌都锻过了　·　去领一只邦布吧", Color3B(150, 138, 116));
                return;
            }
            openForge();
        });
    _choiceLayer->addChild(forgePanel, 0);

    const bool hasRelic = !_relics.empty();
    Node* relicPanel = makePanel(
        cx0 + kPanelStep * 0.5f,
        hasRelic ? std::string("领一只邦布") : std::string("已获得全部邦布"),
        hasRelic ? std::string("两件里挑一件")
                 : std::string("八只都已经在你身上"),
        hasRelic ? std::string("带走一只上路") : std::string("这里没有可拿的了"),
        hasRelic, kGold,
        [this, hasRelic]() {
            if (!hasRelic) {
                setHint("已获得全部邦布　·　这里没有可拿的了", Color3B(150, 138, 116));
                return;
            }
            openRelic();
        });
    _choiceLayer->addChild(relicPanel, 0);
}

void PassageScene::buildRelic() {
    const int count = static_cast<int>(_relics.size());
    if (count <= 0) {
        return;
    }

    const Vec2 origin = Director::getInstance()->getVisibleOrigin();
    const Size visible = Director::getInstance()->getVisibleSize();
    const float cx0 = origin.x + visible.width * 0.5f;

    // 548 是标题（628）与副标题（584）下面那一条空带。
    // 原来按 visible.height * 0.72 算，落到 734 —— 在 720 高的设计分辨率外面，
    // 这句提示从来没显示过。
    auto* tip = UIKit::label("两件里只能带走一件　·　拿到之后直接上路", 20,
                             Color3B(150, 164, 182));
    tip->setPosition(Vec2(cx0, 548.0f));
    _relicLayer->addChild(tip, 1);

    for (int i = 0; i < count; ++i) {
        const ht::RelicDef* relic = ht::findRelic(_relics[i]);
        if (relic == nullptr) {
            continue;
        }
        const float cx = cx0 + (static_cast<float>(i) -
                                (static_cast<float>(count) - 1.0f) * 0.5f) * kPanelStep;
        Node* panel = makePanel(cx, relic->name,
                                StringUtils::format("邦布　·　%s", relic->glyph.c_str()),
                                relic->text, true,
                                toColor4F(CardView::rarityColor(relic->tier)),
                                [this, i]() { pickRelic(i); });
        _relicLayer->addChild(panel, 0);
    }

    auto* back = UIKit::textButton("再看看", Size(160.0f, 46.0f), [this]() {
        if (_busy) {
            return;
        }
        setMode(Mode::Choice);
        setHint("只能选一项　·　升级一张牌，或领一只邦布", Color3B(120, 132, 150));
    });
    // 面板下沿是 228，提示行在 168，所以这颗按钮只能落在 196 这一带。
    // 别挪到 92：那里是场景根上的「离开」，两者会叠成一颗。
    back->setPosition(Vec2(cx0, 196.0f));
    _relicLayer->addChild(back, 10);
}

void PassageScene::buildForge() {
    if (_forge != nullptr || !RunContext::hasRun()) {
        return;
    }

    ht::RunState& run = RunContext::run();
    _forge = ht::DeckList::create(
        ht::DeckList::Action::Upgrade, run, "锻打",
        StringUtils::format("牌组 %d 张　·　HP %d / %d", run.deckSize(),
                            run.hp(), run.maxHp()));
    if (_forge == nullptr) {
        return;
    }

    // 没有「返回」：点进锻打就是一次承诺。
    // 能退回去的话，玩家可以先进来看一眼可锻什么，再回去领邦布 ——
    // 于是「升级还是邦布」这个二选一就没有成本了。这一条和整备点同源。
    _forge->setOnDone([this](const std::string& message) {
        close(message, CardView::upgradedColor());
    });
    addChild(_forge, 6);
}

void PassageScene::openRelic() {
    if (_busy) {
        return;
    }
    if (_relics.empty()) {
        setHint("已获得全部邦布　·　这里没有可拿的了", Color3B(150, 138, 116));
        return;
    }
    setMode(Mode::Relic);
    setHint("两件里只能带走一件", Color3B(150, 138, 116));
}

void PassageScene::openForge() {
    if (_busy || !RunContext::hasRun()) {
        return;
    }
    if (!RunContext::run().hasUpgradable()) {
        setHint("所有牌都锻过了　·　去领一只邦布吧", Color3B(150, 138, 116));
        return;
    }

    if (_forge == nullptr) {
        buildForge();
    }
    if (_forge == nullptr) {
        return;
    }

    setMode(Mode::Forge);
    setHint("点一张牌看变化，再点一次锻成", Color3B(120, 132, 150));
}

void PassageScene::pickRelic(int index) {
    if (_busy) {
        return;
    }
    if (index < 0 || index >= static_cast<int>(_relics.size())) {
        return;
    }
    const ht::RelicDef* relic = ht::findRelic(_relics[index]);
    if (relic == nullptr) {
        setHint("这里已经没有能拿走的东西", Color3B(150, 138, 116));
        return;
    }

    ht::RunState& run = RunContext::run();
    if (!run.addRelic(_relics[index])) {
        setHint("这只邦布你已经有了", Color3B(150, 138, 116));
        return;
    }
    close("拾得「" + relic->name + "」", Color3B(150, 220, 180));
}

void PassageScene::leave() {
    if (_busy) {
        return;
    }
    close("你空着手走上了下一层", Color3B(140, 150, 165));
}

void PassageScene::close(const std::string& message, const Color3B& color) {
    if (_busy) {
        return;
    }
    _busy = true;

    setHint(message, color);

    ht::RunState& run = RunContext::run();
    run.completeNode();
    RunContext::saveRun();

    // 停一拍再走：玩家需要看见「这一下换到了什么」。
    // 立刻切场景会让那一下点击像是没生效 —— 和事件、整备用的是同一个节奏。
    runAction(Sequence::create(
        DelayTime::create(0.9f),
        CallFunc::create([]() {
            Director::getInstance()->replaceScene(MapScene::createScene());
        }),
        nullptr));
}

void PassageScene::setHint(const std::string& text, const Color3B& color) {
    if (_hint == nullptr) {
        return;
    }
    _hint->setString(text);
    _hint->setColor(color);
}

Node* PassageScene::makePanel(float cx,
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
    bg->drawSolidRect(Vec2(0.0f, 0.0f), Vec2(kPanelW, kPanelH), fill);
    bg->drawRect(Vec2(0.0f, 0.0f), Vec2(kPanelW, kPanelH), stroke);
    bg->drawSolidRect(Vec2(0.0f, kPanelH - 5.0f), Vec2(kPanelW, kPanelH),
                      enabled ? accent : Color4F(stroke.r, stroke.g, stroke.b, 1.0f));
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
