#include "ui/DeckList.h"

#include "ui/CardView.h"
#include "ui/UIKit.h"

#include "core/CardTable.h"
#include "core/RunState.h"

#include <new>

USING_NS_CC;

namespace ht {

namespace {

// 一行的高度和间距。和整备点的锻打清单是同一套数：
// 两张牌之间隔着 49 —— 46 的行高 + 3 的行距，扫下来不会看成一片。
const float kRowW = 500.0f;
const float kRowH = 46.0f;
const float kRowStep = 49.0f;
const float kColGap = 40.0f;
const int kRowsPerColMax = 11;

const float kGridCenterY = 350.0f;

const Color4F kGold(0.94f, 0.68f, 0.30f, 1.0f);
const Color4F kRed(0.86f, 0.42f, 0.36f, 1.0f);

}

DeckList* DeckList::create(Action action, RunState& run,
                           const std::string& title, const std::string& subtitle) {
    DeckList* ret = new (std::nothrow) DeckList();
    if (ret != nullptr && ret->init(action, run, title, subtitle)) {
        ret->autorelease();
        return ret;
    }
    delete ret;
    return nullptr;
}

bool DeckList::init(Action action, RunState& run,
                    const std::string& title, const std::string& subtitle) {
    if (!Node::init()) {
        return false;
    }

    _action = action;
    _run = &run;
    _deckCount = run.deckSize();
    if (_deckCount < 1) {
        _deckCount = 1;      // 空牌组跑不到这里，但除零比空面板难查
    }

    const int cols = (_deckCount > kRowsPerColMax) ? 2 : 1;
    _rowsPerCol = (_deckCount + cols - 1) / cols;
    if (_rowsPerCol < 1) {
        _rowsPerCol = 1;
    }

    buildTitle(title, subtitle);
    buildRows();

    const Size visible = Director::getInstance()->getVisibleSize();
    const Vec2 origin = Director::getInstance()->getVisibleOrigin();
    const float centerX = origin.x + visible.width * 0.5f;

    // 全屏底色：清单永远是「盖在上一屏上面的另一屏」。
    // 没有它的话，底下那层的卡面和按钮会从行与行之间那 3 像素的缝里透出来，
    // 看起来像两个界面糊在一起 —— 奖励界面上尤其明显（底下摆着三张大卡）。
    auto* veil = LayerColor::create(Color4B(5, 6, 9, 236), visible.width, visible.height);
    veil->setPosition(origin);
    addChild(veil, -1);

    _hint = UIKit::label("", 20, Color3B(120, 132, 150));
    _hint->setPosition(Vec2(centerX, origin.y + 34.0f));
    addChild(_hint, 5);

    // 一个监听器管整张清单，不为二十行各建一个 —— 行会随牌组内容变，
    // 每行挂一个的话，删掉一张之后下标全要重挂一遍。
    auto* listener = EventListenerTouchOneByOne::create();
    listener->setSwallowTouches(true);
    listener->onTouchBegan = [this](Touch* touch, Event*) {
        if (!_active || _busy || _run == nullptr) {
            return false;
        }
        const Vec2 p = convertToNodeSpace(touch->getLocation());
        for (int i = 0; i < _deckCount; ++i) {
            const Vec2 bl = rowOrigin(i);
            if (Rect(bl.x, bl.y, kRowW, kRowH).containsPoint(p)) {
                clickRow(i);
                return true;
            }
        }
        // 点空白处也要吞掉。清单是盖在上一屏之上的，
        // 缝里漏下去的点击会原样落到下面的选项面板或卡牌上。
        return true;
    };
    Director::getInstance()->getEventDispatcher()
        ->addEventListenerWithSceneGraphPriority(listener, this);

    // 默认不显示：这一屏是「打开哪一个模式」才亮起来的。
    _active = false;
    setVisible(false);

    if (_action == Action::Upgrade) {
        setHint("点一张牌看变化，再点一次锻成", Color3B(120, 132, 150));
    } else {
        setHint("点一张牌选中，再点一次确认移除", Color3B(120, 132, 150));
    }

    return true;
}

void DeckList::setActive(bool on) {
    _active = on;
    setVisible(on);

    // 可见性和触摸是两件事，这里必须一起处理。
    // 而且必须递归：右下角那颗「返回」的监听挂在按钮上，不是挂在这一层，
    // 不递归的话它会变成一颗藏在清单底下的活按钮。
    auto* dispatcher = Director::getInstance()->getEventDispatcher();
    if (on) {
        dispatcher->resumeEventListenersForTarget(this, true);
    } else {
        dispatcher->pauseEventListenersForTarget(this, true);
    }
}

void DeckList::setOnCancel(const std::function<void()>& cb) {
    if (_onCancel != nullptr || cb == nullptr) {
        _onCancel = cb;
        return;
    }
    _onCancel = cb;

    const Size visible = Director::getInstance()->getVisibleSize();
    const Vec2 origin = Director::getInstance()->getVisibleOrigin();

    auto* back = UIKit::textButton("返回", Size(150.0f, 44.0f), [this]() {
        if (_busy || _onCancel == nullptr) {
            return;
        }
        _onCancel();
    });
    // 右下角：清单最多两列十一行，最底一行的下沿在 y≈82，
    // 这颗按钮的高度压到 44 以内才不会压到它。
    back->setPosition(Vec2(origin.x + visible.width - 110.0f, origin.y + 44.0f));
    addChild(back, 10);
}

void DeckList::buildTitle(const std::string& title, const std::string& subtitle) {
    const Size visible = Director::getInstance()->getVisibleSize();
    const Vec2 origin = Director::getInstance()->getVisibleOrigin();
    const float centerX = origin.x + visible.width * 0.5f;
    const float top = origin.y + visible.height;

    auto* titleLabel = UIKit::label(title, 40, Color3B(238, 218, 178));
    titleLabel->setPosition(Vec2(centerX, top - 44.0f));
    addChild(titleLabel, 5);

    auto* subLabel = UIKit::label(subtitle, 20, Color3B(104, 116, 134));
    subLabel->setPosition(Vec2(centerX, top - 82.0f));
    addChild(subLabel, 5);

    _rowBg = DrawNode::create();
    addChild(_rowBg, 1);
}

void DeckList::buildRows() {
    if (_run == nullptr) {
        return;
    }

    const std::vector<std::string>& deck = _run->deck();
    for (int i = 0; i < _deckCount; ++i) {
        const Vec2 bl = rowOrigin(i);
        const std::string id = (i < static_cast<int>(deck.size())) ? deck[i] : std::string();
        const CardDef* card = findCard(id);

        auto* name = UIKit::label(card ? card->name : id, 21, Color3B(226, 236, 248));
        name->setAnchorPoint(Vec2(0.0f, 0.5f));
        name->setPosition(Vec2(bl.x + 18.0f, bl.y + kRowH * 0.5f));
        addChild(name, 3);
        _names.push_back(name);

        auto* delta = UIKit::label("", 18, Color3B(140, 150, 165));
        delta->setAnchorPoint(Vec2(1.0f, 0.5f));
        delta->setPosition(Vec2(bl.x + kRowW - 14.0f, bl.y + kRowH * 0.5f));
        addChild(delta, 3);
        _deltas.push_back(delta);

        refreshRow(i);
    }

    redrawRows();
}

Vec2 DeckList::rowOrigin(int deckIndex) const {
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

void DeckList::redrawRows() {
    if (_rowBg == nullptr || _run == nullptr) {
        return;
    }
    _rowBg->clear();

    const std::vector<std::string>& deck = _run->deck();

    for (int i = 0; i < _deckCount; ++i) {
        if (i >= static_cast<int>(deck.size())) {
            break;
        }
        const Vec2 bl = rowOrigin(i);
        const Vec2 tr(bl.x + kRowW, bl.y + kRowH);

        const bool upgraded = isUpgradedCard(deck[i]);
        const bool picked = (i == _pending);

        Color4F fill(0.075f, 0.085f, 0.105f, 1.0f);
        Color4F stroke(0.16f, 0.19f, 0.22f, 1.0f);
        if (upgraded) {
            fill = Color4F(0.055f, 0.055f, 0.06f, 1.0f);
            stroke = Color4F(0.15f, 0.14f, 0.12f, 1.0f);
        }
        if (picked) {
            fill = Color4F(0.17f, 0.13f, 0.06f, 1.0f);
            stroke = kGold;
        }

        _rowBg->drawSolidRect(bl, tr, fill);
        _rowBg->drawRect(bl, tr, stroke);

        // 左边一条品质色，和卡面上的色带对得上 —— 只读名字的话，
        // 二十行扫下来分不出哪张是哪档。
        const CardDef* card = findCard(deck[i]);
        if (card != nullptr) {
            const Color3B c = CardView::rarityColor(card->rarity);
            const float dim = upgraded ? 0.45f : 1.0f;
            _rowBg->drawSolidRect(Vec2(bl.x, bl.y), Vec2(bl.x + 4.0f, tr.y),
                                  Color4F(c.r / 255.0f * dim, c.g / 255.0f * dim,
                                          c.b / 255.0f * dim, 1.0f));
        }
    }
}

void DeckList::refreshRow(int deckIndex) {
    if (_run == nullptr) {
        return;
    }
    if (deckIndex < 0 || deckIndex >= static_cast<int>(_names.size())) {
        return;
    }

    const std::vector<std::string>& deck = _run->deck();
    if (deckIndex >= static_cast<int>(deck.size())) {
        return;
    }

    const std::string& id = deck[deckIndex];
    const CardDef* card = findCard(id);
    if (card == nullptr) {
        return;
    }

    _names[deckIndex]->setString(card->name);

    if (_action == Action::Remove) {
        // 移除这一屏不列「升级前后差在哪」—— 那是锻造的信息，
        // 放在这里只会让人以为点一下能改成什么。右列统一写「移除」。
        _names[deckIndex]->setColor(isUpgradedCard(id) ? Color3B(150, 136, 108)
                                                       : Color3B(226, 236, 248));
        _deltas[deckIndex]->setString("移除");
        _deltas[deckIndex]->setColor(deckIndex == _pending
            ? Color3B(static_cast<unsigned char>(kRed.r * 255.0f),
                      static_cast<unsigned char>(kRed.g * 255.0f),
                      static_cast<unsigned char>(kRed.b * 255.0f))
            : Color3B(128, 104, 102));
        return;
    }

    if (isUpgradedCard(id)) {
        _names[deckIndex]->setColor(Color3B(150, 136, 108));
        _deltas[deckIndex]->setString("已锻");
        _deltas[deckIndex]->setColor(Color3B(120, 108, 88));
        return;
    }

    _names[deckIndex]->setColor(Color3B(226, 236, 248));
    _deltas[deckIndex]->setString(CardView::upgradeDelta(*card));
    _deltas[deckIndex]->setColor(deckIndex == _pending
        ? CardView::upgradedColor() : Color3B(140, 150, 165));
}

void DeckList::clickRow(int deckIndex) {
    if (_run == nullptr || _busy) {
        return;
    }
    if (deckIndex < 0 || deckIndex >= _run->deckSize()) {
        return;
    }

    if (_action == Action::Upgrade && !_run->canUpgrade(deckIndex)) {
        if (isUpgradedCard(_run->deck()[deckIndex])) {
            setHint("这张牌已经锻过了", Color3B(150, 138, 116));
        } else {
            setHint("这张牌没有锻造图纸", Color3B(150, 138, 116));
        }
        return;
    }

    const std::string& id = _run->deck()[deckIndex];
    const CardDef* card = findCard(id);

    if (_pending != deckIndex) {
        _pending = deckIndex;
        // 只重刷文字和底色，不在触摸回调里重建节点 ——
        // 重建等于把正在派发事件的那一行删掉，后面的事都不好说。
        for (int i = 0; i < static_cast<int>(_names.size()); ++i) {
            refreshRow(i);
        }
        redrawRows();

        if (_action == Action::Upgrade) {
            const CardDef* up = findUpgrade(id);
            setHint(StringUtils::format("%s → %s　·　再次点击确认",
                                        card ? card->name.c_str() : "",
                                        up ? up->name.c_str() : ""),
                    CardView::upgradedColor());
        } else {
            setHint(StringUtils::format("「%s」将从牌组中移除　·　再次点击确认",
                                        card ? card->name.c_str() : ""),
                    Color3B(196, 132, 124));
        }
        return;
    }

    confirm(deckIndex);
}

void DeckList::confirm(int deckIndex) {
    if (_run == nullptr || _busy) {
        return;
    }
    if (deckIndex < 0 || deckIndex >= _run->deckSize()) {
        return;
    }

    const std::string id = _run->deck()[deckIndex];
    const CardDef* card = findCard(id);
    const CardDef* up = findUpgrade(id);

    if (_action == Action::Upgrade) {
        if (!_run->upgradeCard(deckIndex)) {
            setHint("锻造失败", Color3B(190, 130, 120));
            return;
        }
        _busy = true;
        _pending = -1;
        refreshRow(deckIndex);
        redrawRows();
        setHint(StringUtils::format("「%s」已锻成", up ? up->name.c_str() : ""),
                CardView::upgradedColor());
        if (_onDone) {
            _onDone(StringUtils::format("「%s」已锻成", up ? up->name.c_str() : ""));
        }
        return;
    }

    if (!_run->removeCard(deckIndex)) {
        // 牌组到了下限，删不动 —— 这一句要说明白，否则玩家会以为点击没生效。
        setHint(StringUtils::format("牌组只剩 %d 张，不能再少了",
                                    RunState::kMinDeckSize),
                Color3B(150, 138, 116));
        return;
    }
    _busy = true;
    _pending = -1;
    setHint(StringUtils::format("「%s」已从牌组中移除",
                                card ? card->name.c_str() : ""),
            Color3B(150, 220, 180));
    if (_onDone) {
        _onDone(StringUtils::format("「%s」已从牌组中移除",
                                    card ? card->name.c_str() : ""));
    }
}

void DeckList::setHint(const std::string& text, const Color3B& color) {
    if (_hint == nullptr) {
        return;
    }
    _hint->setString(text);
    _hint->setColor(color);
}

}
