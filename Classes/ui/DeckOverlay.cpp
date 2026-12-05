#include "ui/DeckOverlay.h"

#include "ui/CardView.h"
#include "ui/UIKit.h"

#include "core/CardTable.h"

#include <algorithm>
#include <new>

USING_NS_CC;

namespace {

const float kCardW = 120.0f;
const float kCardH = 160.0f;
const float kGapX = 14.0f;
const float kGapY = 14.0f;
const int kPerRow = 8;

const float kTitleY = 54.0f;      // 距顶
const float kAreaTop = 105.0f;    // 网格可用区距顶
const float kAreaBottom = 96.0f;  // 距底
const float kHintY = 46.0f;

const Color4F kMarkColor(0.94f, 0.72f, 0.34f, 1.0f);

}

DeckOverlay* DeckOverlay::create(const std::vector<std::string>& deck,
                                 const std::string& title,
                                 const std::function<void(int)>& onPick) {
    DeckOverlay* ret = new (std::nothrow) DeckOverlay();
    if (ret != nullptr && ret->initOverlay(deck, title, onPick)) {
        ret->autorelease();
        return ret;
    }
    delete ret;
    return nullptr;
}

bool DeckOverlay::initOverlay(const std::vector<std::string>& deck,
                              const std::string& title,
                              const std::function<void(int)>& onPick) {
    if (!Layer::init()) {
        return false;
    }

    const Size visible = Director::getInstance()->getVisibleSize();
    const Vec2 origin = Director::getInstance()->getVisibleOrigin();
    const Vec2 center(origin.x + visible.width * 0.5f,
                      origin.y + visible.height * 0.5f);
    const float top = origin.y + visible.height;

    setContentSize(visible);
    setAnchorPoint(Vec2(0.0f, 0.0f));

    // 这一层不跟着 origin 平移：它要直接吃世界坐标。
    // 一旦跟着平移，_rects 里存的是世界坐标、convertToNodeSpace 返回的是局部坐标，
    // 窗口有黑边（origin 非零）时点击就会整体偏一截。
    setPosition(Vec2::ZERO);

    _onPick = onPick;

    // 底色压得比其它弹层更黑一点：这一层要盖住背后的战场或地图，
    // 玩家此刻只看牌，不该被后面的敌人血条分心。
    auto* dim = LayerColor::create(Color4B(6, 7, 10, 236));
    dim->setContentSize(visible);
    dim->setPosition(origin);
    addChild(dim, 0);

    auto* titleLabel = UIKit::label(title, 34, Color3B(228, 218, 196));
    titleLabel->setPosition(Vec2(center.x, top - kTitleY));
    addChild(titleLabel, 5);

    auto* countLabel = UIKit::label(
        StringUtils::format("%d 张", static_cast<int>(deck.size())),
        20, Color3B(112, 122, 140));
    countLabel->setAnchorPoint(Vec2(1.0f, 0.5f));
    countLabel->setPosition(Vec2(origin.x + visible.width - 48.0f, top - kTitleY));
    addChild(countLabel, 5);

    // 品质降序，同级保持牌组原顺序（stable_sort）。
    // 下标一起搬，所以画出来的位置和 _order[i] 永远对得上。
    _order.resize(deck.size());
    for (std::size_t i = 0; i < _order.size(); ++i) {
        _order[i] = static_cast<int>(i);
    }
    std::stable_sort(_order.begin(), _order.end(), [&deck](int a, int b) {
        const ht::CardDef* ca = ht::findCard(deck[a]);
        const ht::CardDef* cb = ht::findCard(deck[b]);
        const int ra = ca ? static_cast<int>(ca->rarity) : 0;
        const int rb = cb ? static_cast<int>(cb->rarity) : 0;
        if (ra != rb) {
            return ra > rb;
        }
        return a < b;
    });

    const int total = static_cast<int>(_order.size());
    const int rows = (total + kPerRow - 1) / kPerRow;

    _rects.assign(total, Rect::ZERO);

    if (total > 0) {
        const float gridH = rows * kCardH + static_cast<float>(rows - 1) * kGapY;
        const float areaTop = top - kAreaTop;
        const float areaBottom = origin.y + kAreaBottom;
        const float gridTop = areaTop - std::max(0.0f, (areaTop - areaBottom - gridH) * 0.5f);

        for (int i = 0; i < total; ++i) {
            const int row = i / kPerRow;
            const int col = i % kPerRow;
            const int inRow = std::min(kPerRow, total - row * kPerRow);
            const float thisRowW = inRow * kCardW + static_cast<float>(inRow - 1) * kGapX;

            const float x = center.x - thisRowW * 0.5f + col * (kCardW + kGapX);
            const float y = gridTop - (row + 1) * kCardH - row * kGapY;

            const ht::CardDef* card = ht::findCard(deck[_order[i]]);
            if (card == nullptr) {
                continue;
            }

            Node* face = CardView::create(*card, Size(kCardW, kCardH), false);
            face->setPosition(Vec2(x, y));
            addChild(face, 5);

            _rects[i] = Rect(x, y, kCardW, kCardH);
        }
    }

    _mark = DrawNode::create();
    _mark->setLineWidth(3.0f);
    addChild(_mark, 8);

    _hint = UIKit::label("", 20, Color3B(126, 138, 156));
    _hint->setPosition(Vec2(center.x, origin.y + kHintY));
    addChild(_hint, 5);

    if (total == 0) {
        auto* empty = UIKit::label("牌组是空的", 26, Color3B(140, 130, 120));
        empty->setPosition(center);
        addChild(empty, 5);
    }

    if (_onPick) {
        _hint->setString("点一张牌选中，再点一次确认　·　点空白处取消");
    } else {
        _hint->setString("点击空白处关闭");
    }

    // 整层吞掉触摸：底下的按钮不该在弹层打开时还能被点到。
    auto* listener = EventListenerTouchOneByOne::create();
    listener->setSwallowTouches(true);
    listener->onTouchBegan = [](Touch*, Event*) {
        return true;
    };
    listener->onTouchEnded = [this, deck](Touch* touch, Event*) {
        if (_closing) {
            return;
        }

        const Vec2 local = convertToNodeSpace(touch->getLocation());

        int hitIndex = -1;
        for (int i = 0; i < static_cast<int>(_rects.size()); ++i) {
            if (_rects[i].containsPoint(local)) {
                hitIndex = i;
                break;
            }
        }

        if (_onPick == nullptr) {
            // 查看模式下点牌不关，点空白才关 —— 想看清一张牌的时候
            // 手一抖点上去就退出，是最烦的一种交互。
            if (hitIndex < 0) {
                close();
            }
            return;
        }

        if (hitIndex < 0) {
            close();
            return;
        }

        if (_picked == hitIndex) {
            _onPick(_order[hitIndex]);
            close();
            return;
        }

        _picked = hitIndex;
        _mark->clear();
        _mark->drawRect(Vec2(_rects[hitIndex].origin.x - 1.0f, _rects[hitIndex].origin.y - 1.0f),
                        Vec2(_rects[hitIndex].origin.x + kCardW + 1.0f,
                             _rects[hitIndex].origin.y + kCardH + 1.0f),
                        kMarkColor);

        const ht::CardDef* card = ht::findCard(deck[_order[hitIndex]]);
        _hint->setString(StringUtils::format(
            "「%s」　·　再点一次确认移除", card ? card->name.c_str() : "这张牌"));
        _hint->setColor(Color3B(232, 194, 140));
    };
    Director::getInstance()->getEventDispatcher()
        ->addEventListenerWithSceneGraphPriority(listener, this);

    return true;
}

void DeckOverlay::close() {
    if (_closing) {
        return;
    }
    _closing = true;

    // 延迟一帧再删。直接在触摸回调里 removeFromParent 可能把自己释放掉，
    // 而回调还没跑完 —— 这类崩溃极难复现，不如让它多活一帧。
    runAction(Sequence::create(DelayTime::create(0.02f), RemoveSelf::create(), nullptr));
}
