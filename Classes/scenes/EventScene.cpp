#include "scenes/EventScene.h"

#include "scenes/MapScene.h"
#include "scenes/RunContext.h"
#include "scenes/StartScene.h"
#include "ui/CardView.h"
#include "ui/UIKit.h"

#include "core/CharacterTable.h"
#include "core/MapData.h"
#include "core/RelicTable.h"

#include <algorithm>
#include <new>
#include <vector>

USING_NS_CC;

namespace {

const float kPanelW = 380.0f;
const float kPanelH = 240.0f;
const float kPanelY = 348.0f;      // 面板中心的高度
const float kPanelStep = 420.0f;   // 相邻两块中心的距离（380 + 40 的间隙）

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
    }

    // —— 选项面板 ——
    // 三块以内都按同一套间距排（两块就是左右各一，三块居中展开）。
    // 现在的事件最多两块，但布局按数量算，将来加第三个选项不用改这里。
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
        }

        const float cx = center.x +
            (static_cast<float>(i) - (static_cast<float>(count) - 1.0f) * 0.5f) * kPanelStep;

        Node* panel = makePanel(cx, panelTitle, line1, line2, usable, accent,
                                [this, i]() {
            choose(i);
        });
        addChild(panel, 6);
    }

    // —— 离开 ——
    // 每个事件都必须能走开，所以它不写进数据表，由界面统一给。
    // 位置放在最下面中间：那两块面板是「做什么」，这个是「什么都不做」，
    // 分开摆才不会有人手滑。
    auto* leaveButton = UIKit::textButton("离开", Size(200.0f, 52.0f), [this]() {
        leave();
    });
    leaveButton->setPosition(Vec2(center.x, origin.y + 92.0f));
    addChild(leaveButton, 10);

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

    return true;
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
    bg->drawSolidRect(Vec2(0.0f, 0.0f), Vec2(kPanelW, kPanelH), fill);
    bg->drawRect(Vec2(0.0f, 0.0f), Vec2(kPanelW, kPanelH), stroke);
    // 顶部色带：和整备点、卡牌用的是同一套语言。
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

void EventScene::choose(int optionIndex) {
    if (_busy || _def == nullptr) {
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

    const ht::EventOutcome outcome = ht::applyEventOption(run, opt, relicId);
    if (!outcome.ok) {
        setHint(outcome.message, Color3B(168, 140, 130));
        return;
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
