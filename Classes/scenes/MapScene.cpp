#include "scenes/MapScene.h"
#include "scenes/BattleScene.h"
#include "scenes/EventScene.h"
#include "scenes/PassageScene.h"
#include "scenes/RestScene.h"
#include "scenes/RunContext.h"
#include "scenes/ShopScene.h"
#include "scenes/StartScene.h"
#include "ui/DeckOverlay.h"
#include "ui/RelicBar.h"
#include "ui/UIKit.h"
#include "ui/Theme.h"
#include "audio/AudioManager.h"

#include "core/MapData.h"

#include <algorithm>

USING_NS_CC;

namespace {

// 一张图 9 行，行距 52 是「节点直径 40 + 12 像素空隙」推出来的：
// 再紧一点，圆和圆之间的连线就短到看不见了，玩家会以为那两个节点没连着。
//
// 为什么不是更大：可用高度只有顶栏（约 y=595 的层名）到底部状态行（y=40）这一段，
// 9 行就是 8 个间隔。52 时整张图高 416，上下各留一百多像素；换成 92 就是 736，
// 最后一行的名字会掉到屏幕外面去。
//
// 以后某张图要加到 10 行，先算 8 + (rows-1)*gap + 20 有没有超过可用高度，再动这里。
// 单层行数一改，这一行必须跟着改 —— 它和 kFloors 里的行数是绑定的。
const float kRowGap = 52.0f;
const float kNodeRadius = 20.0f;
const int kGlyphSize = 20;

const Color4F kLockFill(0.08f, 0.10f, 0.11f, 1.0f);
const Color4F kLockStroke(0.29f, 0.34f, 0.36f, 1.0f);
const Color3B kLockText(136, 152, 154);
const Color3B kDoneText(165, 186, 177);

// 六种节点六种颜色。这套配色从上一版沿用下来，只多了首领那一档 ——
// 红而不是金：金色已经是精英的语义，首领要比精英更「不能不去」。
//
// 事件用一层灰青：它和战斗一样「往下推进」，但不是战斗，
// 所以既不抢精英的金，也不跟整备的绿撞色。
Color4F accentFor(ht::NodeKind kind) {
    switch (kind) {
        case ht::NodeKind::Elite: return Color4F(0.94f, 0.68f, 0.30f, 1.0f);
        case ht::NodeKind::Shop:  return Color4F(0.66f, 0.56f, 0.88f, 1.0f);
        case ht::NodeKind::Boss:  return Color4F(0.93f, 0.42f, 0.36f, 1.0f);
        case ht::NodeKind::Rest:  return Color4F(0.40f, 0.82f, 0.64f, 1.0f);
        case ht::NodeKind::Event: return Color4F(0.62f, 0.76f, 0.84f, 1.0f);
        // 换乘用的是「比整备暖一点」的浅金：它给的是牌和邦布，
        // 不是回血，配色上不该被当成补给点。
        case ht::NodeKind::Passage: return Color4F(0.86f, 0.80f, 0.52f, 1.0f);
        default:                  return Color4F(0.36f, 0.82f, 0.92f, 1.0f);
    }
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

// 连线要停在圆的边上，不能穿到圆心 —— 穿过去的话，线会在圆底下露出一截，
// 看起来像节点被扎穿了。
Vec2 trimEdge(const Vec2& from, const Vec2& to, float inset) {
    const Vec2 delta = to - from;
    const float len = delta.length();
    if (len < 1.0f) {
        return from;
    }
    return from + delta * (inset / len);
}

}

Scene* MapScene::createScene() {
    return MapScene::create();
}

bool MapScene::init() {
    if (!Scene::init()) {
        return false;
    }

    AudioManager::playBgm(AudioManager::Bgm::Map);

    const Size visible = Director::getInstance()->getVisibleSize();
    const Vec2 origin = Director::getInstance()->getVisibleOrigin();
    const Vec2 center(origin.x + visible.width * 0.5f,
                      origin.y + visible.height * 0.5f);
    const float top = origin.y + visible.height;
    const float right = origin.x + visible.width;

    UIKit::addBackdrop(this, origin, visible, UIKit::Backdrop::Depths, 184);

    if (!RunContext::hasRun()) {
        auto* tip = UIKit::label("没有进行中的深潜", 32, Color3B(180, 150, 150));
        tip->setPosition(center);
        addChild(tip, 5);

        auto* back = UIKit::textButton("回到主界面", Size(240.0f, 64.0f), []() {
            Director::getInstance()->replaceScene(StartScene::createScene());
        });
        back->setPosition(Vec2(center.x, center.y - 90.0f));
        addChild(back, 5);
        return true;
    }

    ht::RunState& run = RunContext::run();
    const std::vector<ht::MapNode>& nodes = ht::mapNodes();
    const int count = static_cast<int>(nodes.size());
    const int floorIndex = run.currentFloor();
    const ht::MapFloor& floor = ht::mapFloors()[floorIndex];
    const int rows = floor.endRow - floor.firstRow;
    const std::vector<int> options = run.nextOptions();
    const int lastNode = run.lastNode();
    const std::vector<int>& walked = run.path();

    auto isDone = [&walked](int index) {
        return std::find(walked.begin(), walked.end(), index) != walked.end();
    };
    auto isOpen = [&options](int index) {
        return std::find(options.begin(), options.end(), index) != options.end();
    };

    // —— 顶栏 ——
    // 这一行承担了原本散在地图上的所有文字信息。地图区因此可以干干净净地
    // 只放圆点和线，横排三个节点也不会互相压住。
    const float barY = top - 44.0f;

    const Color4F tray(0.036f, 0.047f, 0.054f, 0.90f);
    const Color4F grid(0.22f, 0.28f, 0.29f, 0.46f);
    auto* board = DrawNode::create();
    UIKit::drawCutPanel(board, Vec2(origin.x + 20.0f, barY - 32.0f),
                        Size(visible.width - 40.0f, 64.0f), tray, Theme::kPanelStroke);
    const Vec2 routeOrigin(origin.x + 91.0f, origin.y + 88.0f);
    const Size routeSize(visible.width - 182.0f, visible.height - 224.0f);
    UIKit::drawCutPanel(board, routeOrigin, routeSize, tray, Theme::kPanelStroke, 24.0f);
    for (float x = 44.0f; x < routeSize.width - 22.0f; x += 45.0f) {
        board->drawSegment(routeOrigin + Vec2(x, 22.0f),
                           routeOrigin + Vec2(x, routeSize.height - 22.0f), 0.4f, grid);
    }
    for (float y = 37.0f; y < routeSize.height - 22.0f; y += 45.0f) {
        board->drawSegment(routeOrigin + Vec2(22.0f, y),
                           routeOrigin + Vec2(routeSize.width - 22.0f, y), 0.4f, grid);
    }
    UIKit::drawCutPanel(board, Vec2(origin.x + 91.0f, origin.y + 16.0f),
                        Size(routeSize.width, 52.0f), tray, Theme::kPanelStroke);
    addChild(board, 0);

    auto* leaveButton = UIKit::textButton("暂离", Size(104.0f, 48.0f), []() {
        RunContext::saveRun();
        Director::getInstance()->replaceScene(StartScene::createScene());
    });
    leaveButton->setPosition(Vec2(origin.x + 76.0f, barY));
    addChild(leaveButton, 10);

    auto* deckButton = UIKit::textButton("牌组", Size(92.0f, 48.0f), [this]() {
        openDeck();
    });
    deckButton->setPosition(Vec2(origin.x + 184.0f, barY));
    addChild(deckButton, 10);

    auto* coinLabel = UIKit::label(
        StringUtils::format("¥ %d", run.coins()), 22, Color3B(238, 202, 108));
    coinLabel->setAnchorPoint(Vec2(0.0f, 0.5f));
    coinLabel->setPosition(Vec2(origin.x + 246.0f, barY));
    addChild(coinLabel, 10);

    {
        // 遗物说明改成横向展开，不再往下垂。往下一行会正好压住第一层节点，
        // 而第一层的那个节点恰恰是玩家最常悬停的地方。
        Label* relicTip = UIKit::label("", 17, Color3B(232, 204, 146));
        relicTip->enableOutline(Color4B(0, 0, 0, 235), 3);
        relicTip->setAnchorPoint(Vec2(0.0f, 0.5f));
        relicTip->setPosition(Vec2(origin.x + 588.0f, barY));
        relicTip->setVisible(false);
        addChild(relicTip, 60);

        Node* owned = RelicBar::create(run.relics(), 26.0f, 4.0f,
            [relicTip](const ht::RelicDef* relic) {
                if (relic == nullptr) {
                    relicTip->setVisible(false);
                    return;
                }
                relicTip->setString(StringUtils::format(
                    "%s　·　%s", relic->name.c_str(), relic->text.c_str()));
                relicTip->setVisible(true);
            });
        if (owned != nullptr && owned->getContentSize().width > 0.0f) {
            owned->setPosition(Vec2(origin.x + 338.0f, barY - 13.0f));
            addChild(owned, 11);
        }
    }

    auto* hpLabel = UIKit::label(
        StringUtils::format("HP %d / %d", run.hp(), run.maxHp()), 20,
        Color3B(200, 216, 230));
    hpLabel->setAnchorPoint(Vec2(1.0f, 0.5f));
    hpLabel->setPosition(Vec2(right - 56.0f, barY + 9.0f));
    addChild(hpLabel, 10);

    // 「已走几关」而不是「进度 x / 22」：分叉图上永远只会走其中一条路的十个节点，
    // 拿总数当分母会让玩家以为地图永远打不完。
    auto* progressLabel = UIKit::label(
        StringUtils::format("已走 %d 关", run.stepsTaken()), 16,
        Theme::kTextSecondary);
    progressLabel->setAnchorPoint(Vec2(1.0f, 0.5f));
    progressLabel->setPosition(Vec2(right - 56.0f, barY - 15.0f));
    addChild(progressLabel, 10);

    auto* floorLabel = UIKit::label(
        StringUtils::format("第 %d / %d 层　·　%s",
                            floorIndex + 1, ht::kMapFloorCount, floor.name),
        31, Theme::kAccent);
    floorLabel->setPosition(Vec2(center.x, top - 108.0f));
    addChild(floorLabel, 10);

    // —— 地图坐标 ——
    const float mapCenterY = center.y - 10.0f;
    const float mapTopY = mapCenterY + static_cast<float>(rows - 1) * kRowGap * 0.5f;

    std::vector<Vec2> points(count);
    std::vector<int> shownNodes;
    // 名字标签的实际占位，按节点下标存。
    //
    // 原来是「固定 150 宽、从圆右边开始」的一个框，可名字长度差得远：
    // 「商店」两个字和「沉降回廊·接驳站」差一倍，固定宽度要么漏掉后半截，
    // 要么伸到隔壁那个节点头上。伸过去就会抢点击 —— 同层两个节点的距离
    // 只有 240 上下，一个 150 宽的框很容易压到旁边。
    std::vector<Rect> nameAreas(count);
    // 只有本层真正画出来的节点才参与命中。points 的默认值是 (0,0)，
    // 不挡住的话，点屏幕左下角那一片会命中一堆不存在的节点。
    std::vector<char> shown(count, 0);
    for (int i = 0; i < count; ++i) {
        if (!floor.containsRow(nodes[i].row)) {
            continue;
        }
        shownNodes.push_back(i);
        shown[i] = 1;
        points[i].set(center.x + nodes[i].x,
                      mapTopY - static_cast<float>(nodes[i].row - floor.firstRow) * kRowGap);
    }

    // —— 连线 ——
    // 先画线再画圆，线就在圆下面，接缝被圆盖住，看不到毛边。
    auto* links = DrawNode::create();
    addChild(links, 1);

    for (int i : shownNodes) {
        for (int j : nodes[i].next) {
            if (j < 0 || j >= count || !floor.containsRow(nodes[j].row)) {
                continue;
            }

            // 「这条边走过」需要 path 里出现相邻的 (i, j)，而不是 i、j 都在 path 里 ——
            // 同一层两个节点可能都走过了，但它们之间并没有边。
            bool thisEdgeWalked = false;
            for (std::size_t k = 0; k + 1 < walked.size(); ++k) {
                if (walked[k] == i && walked[k + 1] == j) {
                    thisEdgeWalked = true;
                    break;
                }
            }
            const bool edgeOpen = (!thisEdgeWalked && i == lastNode && isOpen(j));

            Color4F color = Color4F(0.29f, 0.34f, 0.35f, 1.0f);
            float width = 1.0f;
            if (thisEdgeWalked) {
                color = Color4F(0.28f, 0.62f, 0.66f, 1.0f);
                width = 2.4f;
            } else if (edgeOpen) {
                color = Theme::kPrimaryFill;
                width = 2.5f;
            }

            links->drawSegment(trimEdge(points[i], points[j], kNodeRadius),
                               trimEdge(points[j], points[i], kNodeRadius),
                               width, color);
        }
    }

    // —— 节点 ——
    for (int i : shownNodes) {
        const ht::MapNode& node = nodes[i];
        const bool done = isDone(i);
        const bool open = isOpen(i);
        const Color4F accent = accentFor(node.kind);

        Color4F fill = kLockFill;
        Color4F stroke = kLockStroke;
        Color3B glyphColor = kLockText;

        if (open) {
            fill = accent;
            stroke = Theme::kPrimaryFill;
            glyphColor = Theme::kInk;
        } else if (done) {
            fill = Color4F(accent.r * 0.10f, accent.g * 0.10f, accent.b * 0.10f, 1.0f);
            stroke = Color4F(accent.r * 0.42f, accent.g * 0.42f, accent.b * 0.42f, 1.0f);
            glyphColor = kDoneText;
        }

        auto* dot = DrawNode::create();
        dot->drawSolidCircle(points[i], kNodeRadius, 0.0f, 40, fill);
        dot->drawCircle(points[i], kNodeRadius, 0.0f, 40, false, stroke);
        // 首领多一圈外环：它在地图最底下，周围什么都没有，
        // 只靠颜色容易被当成「又一个精英」。
        if (node.kind == ht::NodeKind::Boss) {
            dot->drawCircle(points[i], kNodeRadius + 5.0f, 0.0f, 44, false,
                            Color4F(accent.r, accent.g, accent.b, open ? 0.75f : 0.28f));
        }
        addChild(dot, open ? 8 : 6);

        auto* glyph = UIKit::label(node.glyph(), kGlyphSize, glyphColor);
        glyph->setPosition(points[i]);
        addChild(glyph, open ? 9 : 7);

        if (open) {
            const Color4F glowColor(Theme::kPrimaryFill.r, Theme::kPrimaryFill.g,
                                    Theme::kPrimaryFill.b, 0.82f);
            auto* pulse = DrawNode::create();
            pulse->setPosition(points[i]);
            pulse->drawCircle(Vec2::ZERO, kNodeRadius + 8.0f, 0.0f, 48, false, glowColor);
            addChild(pulse, 5);
            pulse->runAction(RepeatForever::create(Sequence::create(
                Spawn::create(ScaleTo::create(1.15f, 1.14f), FadeTo::create(1.15f, 60), nullptr),
                Spawn::create(ScaleTo::create(1.15f, 1.0f), FadeTo::create(1.15f, 255), nullptr),
                nullptr)));

            // 名字只挂在「此刻能去」的节点右边。同层三个节点的横向间距有 250，
            // 六七个字的名字不会撞到隔壁那个圆。
            auto* nameLabel = UIKit::label(node.name, 17, toColor3B(accent));
            nameLabel->enableOutline(Color4B(0, 0, 0, 220), 2);
            nameLabel->setAnchorPoint(Vec2(0.0f, 0.5f));
            nameLabel->setPosition(Vec2(points[i].x + kNodeRadius + 10.0f, points[i].y));
            addChild(nameLabel, 9);

            // 按文字真实宽度记下可点区域，四周各留 6 / 3 像素的余量，
            // 让「点在那句话上」这件事不必像素级精准。
            const Size textSize = nameLabel->getContentSize();
            nameAreas[i] = Rect(points[i].x + kNodeRadius + 4.0f,
                                points[i].y - textSize.height * 0.5f - 3.0f,
                                textSize.width + 12.0f,
                                textSize.height + 6.0f);
        }
    }

    // —— 悬停指示 ——
    // 共用一个悬停圆圈，命中检测只检查当前楼层的节点。
    _hoverRing = DrawNode::create();
    _hoverRing->drawCircle(Vec2::ZERO, kNodeRadius + 7.0f, 0.0f, 48, false,
                           Color4F(0.92f, 0.96f, 1.0f, 0.55f));
    _hoverRing->setVisible(false);
    addChild(_hoverRing, 12);

    // —— 状态行 ——
    // 悬停没东西的时候，这句话还得有用：告诉玩家现在能去哪、或者卡在哪一关。
    // 所以它不是占位符，是默认信息。
    if (!options.empty()) {
        if (options.size() > 1) {
            _idleText = StringUtils::format("岔路口　·　%d 条路可选　·　鼠标移到节点上看详情",
                                            static_cast<int>(options.size()));
            _idleColor = Color3B(140, 200, 210);
        } else {
            const ht::MapNode& only = nodes[options.front()];
            const std::string foes = only.foeSummary();
            const bool resuming = (run.pendingNode() >= 0);
            _idleText = StringUtils::format(
                "%s → %s（%s）%s%s",
                resuming ? "进行中" : "前往",
                only.name.c_str(), only.kindLabel(),
                foes.empty() ? "" : "　·　",
                foes.c_str());
            _idleColor = (only.kind == ht::NodeKind::Boss) ? Color3B(236, 150, 140)
                                                          : Color3B(140, 200, 210);
        }
    } else {
        _idleText = "深潜已完成";
        _idleColor = Color3B(150, 220, 180);
    }
    if (lastNode >= 0 && nodes[lastNode].row < floor.firstRow && run.pendingNode() < 0) {
        _idleText = StringUtils::format("已抵达第 %d 层　·　%s", floorIndex + 1, _idleText.c_str());
    }

    _statusLabel = UIKit::label(_idleText, 19, _idleColor);
    _statusLabel->setPosition(Vec2(center.x, origin.y + 40.0f));
    addChild(_statusLabel, 10);

    // —— 交互 ——
    // options 按值捕获：命中测试在鼠标每移动一像素时都会跑一遍，
    // 在里面反复调 nextOptions() 等于每次移动都新建一个 vector。
    auto hitTest = [points, shownNodes, shown, options, nameAreas](const Vec2& world) -> int {
        // 圆永远优先。点在圆上就是点这个节点，旁边那句名字不参与比较 ——
        // 否则「站在 A 上、手指落在 A 的名字里」，会先被别的节点截走。
        for (int i : shownNodes) {
            if (!shown[i]) {
                continue;
            }
            if (world.distance(points[i]) <= kNodeRadius + 10.0f) {
                return i;
            }
        }

        // 没点到任何圆，才看名字。可选节点旁边有名字，点名字也算点到了 ——
        // 玩家会自然地往那句话上点，而不是去够那个小圆。
        //
        // 这里取「离指针最近」的那个，而不是遍历到的第一个：同层节点挨得近时，
        // 两个名字框会挤在一起，按数组顺序取就会「点右边那句、进了左边那关」。
        int best = -1;
        float bestDist = 0.0f;
        for (int i : shownNodes) {
            if (!shown[i]) {
                continue;
            }
            if (std::find(options.begin(), options.end(), i) == options.end()) {
                continue;
            }
            if (!nameAreas[i].containsPoint(world)) {
                continue;
            }
            const float d = world.distance(points[i]);
            if (best < 0 || d < bestDist) {
                best = i;
                bestDist = d;
            }
        }
        return best;
    };

    auto* mouse = EventListenerMouse::create();
    mouse->onMouseMove = [this, hitTest, points](Event* event) {
        auto* mouseEvent = static_cast<EventMouse*>(event);
        const int hit = hitTest(UIKit::mouseWorldPos(mouseEvent));
        if (hit == _hoverNode) {
            return;
        }
        _hoverNode = hit;

        if (_hoverRing != nullptr) {
            if (hit >= 0) {
                _hoverRing->setPosition(points[hit]);
                _hoverRing->setVisible(true);
            } else {
                _hoverRing->setVisible(false);
            }
        }
        describeNode(hit);
    };
    Director::getInstance()->getEventDispatcher()
        ->addEventListenerWithSceneGraphPriority(mouse, this);

    auto* touch = EventListenerTouchOneByOne::create();
    touch->setSwallowTouches(true);
    touch->onTouchBegan = [this, hitTest](Touch* t, Event*) {
        const int hit = hitTest(t->getLocation());
        if (hit < 0) {
            return false;
        }
        selectNode(hit);
        return true;
    };
    Director::getInstance()->getEventDispatcher()
        ->addEventListenerWithSceneGraphPriority(touch, this);

    return true;
}

void MapScene::selectNode(int index) {
    if (_busy || !RunContext::hasRun()) {
        return;
    }

    ht::RunState& run = RunContext::run();
    const std::vector<ht::MapNode>& nodes = ht::mapNodes();
    if (index < 0 || index >= static_cast<int>(nodes.size())) {
        return;
    }

    const std::vector<int>& walked = run.path();
    if (std::find(walked.begin(), walked.end(), index) != walked.end()) {
        setStatus("这一段已经走过，空洞不会回头", Color3B(120, 104, 96));
        return;
    }

    // 能不能去只问 RunState 一处。视图层不重复实现「相邻」「同层」这些规则 ——
    // 两份规则一旦漂移，就会出现「地图上亮着、点下去没反应」这种最难查的问题。
    const std::vector<int> options = run.nextOptions();
    if (std::find(options.begin(), options.end(), index) == options.end()) {
        setStatus("路径未打通，选择亮起的可达节点", Color3B(146, 108, 96));
        return;
    }

    // 换场景之前先上锁：连点两下会连着 push 两个场景，
    // 第二下带着「上一步已经做过了」的状态再跑一遍。
    // 先记进 RunState 再切场景 —— 反过来的话，进战斗那一刻如果存档正好被写，
    // 会存下一个「人已经在打这一关、进度却还停在路口」的存档。
    if (!run.enterNode(index)) {
        setStatus("这一关现在进不去", Color3B(146, 108, 96));
        return;
    }
    _busy = true;
    RunContext::saveRun();

    switch (nodes[index].kind) {
        case ht::NodeKind::Shop:
            Director::getInstance()->replaceScene(ShopScene::createScene(index));
            break;
        case ht::NodeKind::Rest:
            // 整备点有自己的房间：回血还是锻牌，由玩家自己决定。
            Director::getInstance()->replaceScene(RestScene::createScene(index));
            break;
        case ht::NodeKind::Event:
            // 事件也是独立房间。它和整备点分开，是因为选项的代价不一样：
            // 整备只跟血量和牌组有关，事件可以拿金币、拿遗物。
            Director::getInstance()->replaceScene(EventScene::createScene(index));
            break;
        case ht::NodeKind::Passage:
            // 换乘：回满血 + 取牌 / 领邦布。它有自己的房间，
            // 因为它不发钱也不打架，和整备、事件的三项都不重合。
            Director::getInstance()->replaceScene(PassageScene::createScene(index));
            break;
        default:
            // 战斗、精英、首领走同一条入口 —— 三者都是「进战斗」，
            // 差别只在敌人和奖励，没必要分三条路。
            Director::getInstance()->replaceScene(BattleScene::create(index));
            break;
    }
}

void MapScene::setStatus(const std::string& text, const Color3B& color) {
    if (_statusLabel == nullptr) {
        return;
    }
    _statusLabel->setString(text);
    _statusLabel->setColor(color);
}

void MapScene::describeNode(int index) {
    if (_statusLabel == nullptr) {
        return;
    }
    if (index < 0 || !RunContext::hasRun()) {
        restoreStatus();
        return;
    }

    const std::vector<ht::MapNode>& nodes = ht::mapNodes();
    if (index >= static_cast<int>(nodes.size())) {
        restoreStatus();
        return;
    }

    ht::RunState& run = RunContext::run();
    const ht::MapNode& node = nodes[index];

    const std::vector<int>& walked = run.path();
    const bool done = std::find(walked.begin(), walked.end(), index) != walked.end();
    const std::vector<int> options = run.nextOptions();
    const bool open = std::find(options.begin(), options.end(), index) != options.end();

    std::string text = StringUtils::format("%s　·　%s",
                                           node.name.c_str(), node.kindLabel());
    const std::string foes = node.foeSummary();
    if (!foes.empty()) {
        text += "　·　" + foes;
    }
    if (node.kind == ht::NodeKind::Boss) {
        // 三张图各有自己的首领，但只有最后那张图的终点才是通关。
        // 前面两个写「这一层的尽头」，玩家才不会在第二层就以为自己打完了。
        text += node.next.empty() ? "　·　深潜终点" : "　·　这一层的尽头";
    } else if (node.kind == ht::NodeKind::Passage) {
        text += "　·　回满生命，再取一张牌或一只邦布";
    } else if (node.kind == ht::NodeKind::Rest) {
        text += StringUtils::format("　·　回血 %d，或锻强一张牌", node.healAmount);
    } else if (node.kind == ht::NodeKind::Event) {
        // 不剧透事件内容：名字（「渗水的泉眼」）已经是提示了，
        // 状态行再写一遍「这里能回血」就等于替玩家做了判断。
        text += "　·　不打架的一格，进去只能选一项";
    }
    const ht::MapFloor& floor = ht::mapFloors()[run.currentFloor()];
    if (node.row + 1 == floor.endRow && !node.next.empty() &&
        node.kind != ht::NodeKind::Boss) {
        text += "　·　完成后进入下一层";
    }

    Color3B color(120, 128, 142);
    if (done) {
        text += "　·　已经走过";
    } else if (open) {
        text += "　·　点击进入";
        color = toColor3B(accentFor(node.kind));
    } else {
        text += "　·　路径未打通";
    }

    setStatus(text, color);
}

void MapScene::restoreStatus() {
    setStatus(_idleText, _idleColor);
}

void MapScene::openDeck() {
    if (!RunContext::hasRun()) {
        return;
    }
    DeckOverlay* overlay = DeckOverlay::create(
        RunContext::run().deck(), "我的牌组", nullptr);
    if (overlay != nullptr) {
        addChild(overlay, 100);
    }
}
