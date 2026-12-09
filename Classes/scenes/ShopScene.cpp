#include "scenes/ShopScene.h"

#include "scenes/MapScene.h"
#include "scenes/RunContext.h"
#include "scenes/StartScene.h"
#include "ui/CardView.h"
#include "ui/DeckOverlay.h"
#include "ui/RelicBar.h"
#include "ui/UIKit.h"
#include "ui/Theme.h"
#include "audio/AudioManager.h"

#include "core/CardTable.h"
#include "core/MapData.h"
#include "core/RelicTable.h"
#include "core/RunState.h"

#include <algorithm>
#include <new>

USING_NS_CC;

namespace {

// ---- 布局：一条从屏幕底部往上量的竖轴（设计高度 720）----
//
// 上一版重叠是两个错误叠在一起：
//   1) 条带间距本来就不够；
//   2) 卡槽的锚点写成「中心」，子节点又各减了半张卡 —— 锚点已经把局部原点
//      挪到了内容框左下角，这一减等于补偿两次，整排卡往左下各偏了半张，
//      正好压到价格和按钮上。遗物格是同样的写法，所以文字跑到面板外面去了。
//
// 现在每段的中心高度都写在这儿，相邻两段的空隙不小于 17：
//
//      8 ~  60   离开按钮（216×52，中心 34）
//     78 ~  98   提示行（中心 88）
//    129 ~ 191   在售遗物两格（320×62，中心 160），「在售遗物」在左侧同一高度
//    221 ~ 271   刷新 / 移除（280×50，中心 246）
//    294 ~ 318   价格（中心 306）
//    335 ~ 569   卡面（176×234，中心 452）
//    618         副标题
//    662         标题
//
// 它们都在 init 里加上 baseY 再用（见 _band*）：baseY 是「设计画面底边」
// 在窗口里的实际高度，窗口比 16:9 高时多出来的空间上下各分一半。
const float kDesignH = 720.0f;

const float kCardW = 176.0f;
const float kCardH = 234.0f;
const float kCardGap = 30.0f;
const int kStockCount = 4;

const float kYLeave = 34.0f;
const float kYHint = 88.0f;
const float kYRelic = 160.0f;
const float kYService = 246.0f;
const float kYPrice = 306.0f;
const float kYCard = 452.0f;
const float kYSub = 618.0f;
const float kYTitle = 662.0f;
const float kYCoin = 666.0f;
const float kYDeck = 630.0f;
const float kYOwnedRelic = 642.0f;

// ---- 遗物货架 ----
const float kRelicW = 320.0f;
const float kRelicH = 62.0f;
const float kRelicGap = 48.0f;
const int kRelicStock = 2;

// ---- 服务行 ----
const float kServiceW = 280.0f;
const float kServiceH = 50.0f;

const Color3B kCoinColor(238, 202, 108);
const Color3B kCoinDim(150, 118, 74);
const Color3B kRelicName(228, 216, 186);

// 空闲时那一行提示。遗物悬停之后要还原成它，所以单独拎出来 ——
// 两处各写一遍的字符串，改一处漏一处是最常见的「界面文案不同步」。
const char* kHintIdle = "点击卡牌或邦布买下　·　钱不够的会暗下去";

Vec2 sceneCenter() {
    const Size visible = Director::getInstance()->getVisibleSize();
    const Vec2 origin = Director::getInstance()->getVisibleOrigin();
    return Vec2(origin.x + visible.width * 0.5f, origin.y + visible.height * 0.5f);
}

}

Scene* ShopScene::createScene(int nodeIndex) {
    ShopScene* ret = new (std::nothrow) ShopScene();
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

bool ShopScene::init() {
    if (!Scene::init()) {
        return false;
    }

    AudioManager::playBgm(AudioManager::Bgm::Shop);

    const Size visible = Director::getInstance()->getVisibleSize();
    const Vec2 origin = Director::getInstance()->getVisibleOrigin();
    const Vec2 center = sceneCenter();

    // 设计画面（1280×720）在窗口里的底边高度。
    // 窗口比 16:9 更高时，多出来的空间上下各分一半，整条竖轴跟着一起上移；
    // 直接按顶边往下算会让所有元素贴着屏幕下沿，窗口一拖就散架。
    const float baseY = origin.y
        + std::max(0.0f, (visible.height - kDesignH) * 0.5f);

    _bandCardY = baseY + kYCard;
    _bandPriceY = baseY + kYPrice;
    _bandServiceY = baseY + kYService;
    _bandRelicY = baseY + kYRelic;

    UIKit::addBackdrop(this, origin, visible, UIKit::Backdrop::Street, 94);

    if (!RunContext::hasRun() ||
        _nodeIndex < 0 ||
        _nodeIndex >= static_cast<int>(ht::mapNodes().size())) {
        Director::getInstance()->replaceScene(StartScene::createScene());
        return true;
    }

    ht::RunState& run = RunContext::run();
    const ht::MapNode& node = ht::mapNodes()[_nodeIndex];

    // 货架种子由「本局种子 + 节点下标」派生。同一个节点无论重进多少次，
    // 摆出来的都是同一批货 —— 否则退出再进就能刷新，等于无限重 roll。
    // 用一个固定的节点下标而不是「已走几步」：分叉图上走法不同，
    // 步数相同的两个商店是两个不同的地方，货也该不一样。
    // 付费刷新是另一回事：它要花钱，所以是正当操作，用 _rerollCount 往前推种子。
    _seed = run.seed()
        + static_cast<std::uint32_t>(_nodeIndex + 1) * 104729u + 13u;

    _stock = ht::rollShopStock(_seed, kStockCount, run.character());
    _sold.assign(_stock.size(), false);
    _owner = run.character();

    // 音擎不上架：它是角色固有一件，卖掉一格货位等于让这一屏少一件可选。
    _relicStock = ht::rollShopRelics(_seed + 977u, kRelicStock, run.relics());
    _relicSold.assign(_relicStock.size(), false);

    auto* title = UIKit::label(node.name, 46, Color3B(238, 220, 178));
    title->setPosition(Vec2(center.x, baseY + kYTitle));
    addChild(title, 5);

    auto* sub = UIKit::label("只收金币　·　不讲价", 22, Color3B(120, 108, 96));
    sub->setPosition(Vec2(center.x, baseY + kYSub));
    addChild(sub, 5);

    _coinLabel = UIKit::label("", 30, kCoinColor);
    _coinLabel->setAnchorPoint(Vec2(1.0f, 0.5f));
    _coinLabel->setPosition(Vec2(origin.x + visible.width - 52.0f, baseY + kYCoin));
    addChild(_coinLabel, 5);

    _deckLabel = UIKit::label("", 19, Color3B(120, 132, 150));
    _deckLabel->setAnchorPoint(Vec2(1.0f, 0.5f));
    _deckLabel->setPosition(Vec2(origin.x + visible.width - 52.0f, baseY + kYDeck));
    addChild(_deckLabel, 5);

    // 牌组数字本身可点：想删牌之前，玩家得先知道牌组里到底有什么。
    {
        auto* hit = Node::create();
        hit->setContentSize(Size(190.0f, 34.0f));
        hit->setAnchorPoint(Vec2(1.0f, 0.5f));
        hit->setPosition(Vec2(origin.x + visible.width - 44.0f, baseY + kYDeck));
        addChild(hit, 6);

        auto* listener = EventListenerTouchOneByOne::create();
        listener->setSwallowTouches(true);
        listener->onTouchBegan = [hit](Touch* touch, Event*) {
            const Vec2 local = hit->convertToNodeSpace(touch->getLocation());
            return Rect(0.0f, 0.0f, 190.0f, 34.0f).containsPoint(local);
        };
        listener->onTouchEnded = [this, hit](Touch* touch, Event*) {
            const Vec2 local = hit->convertToNodeSpace(touch->getLocation());
            if (Rect(0.0f, 0.0f, 190.0f, 34.0f).containsPoint(local)) {
                openDeck();
            }
        };
        Director::getInstance()->getEventDispatcher()
            ->addEventListenerWithSceneGraphPriority(listener, hit);
    }

    // 自己已经带着的遗物摆在左上角：进店第一件事是「我缺什么」，
    // 这个问题只有看见现有的一排才答得出来。
    {
        auto* owned = RelicBar::create(run.relics(), 28.0f, 6.0f,
            [this](const ht::RelicDef* relic) {
                if (relic == nullptr) {
                    setHint(kHintIdle, Color3B(126, 138, 156));
                    return;
                }
                setHint(StringUtils::format("%s　·　%s", relic->name.c_str(),
                                            relic->text.c_str()),
                        Color3B(232, 204, 146));
            });
        if (owned != nullptr && owned->getContentSize().width > 0.0f) {
            owned->setPosition(Vec2(origin.x + 46.0f, baseY + kYOwnedRelic));
            addChild(owned, 6);
        }
    }

    _hintLabel = UIKit::label("", 20, Color3B(126, 138, 156));
    _hintLabel->setPosition(Vec2(center.x, baseY + kYHint));
    addChild(_hintLabel, 5);

    buildSlots();
    refreshHeader();
    refreshAffordability();

    if (_stock.empty()) {
        setHint("货架空着，这里没什么可买的", Color3B(140, 130, 120));
    } else {
        setHint(kHintIdle, Color3B(126, 138, 156));
    }

    auto* leaveButton = UIKit::textButton("离开集散所", Size(216.0f, 50.0f), [this]() {
        leave();
    });
    leaveButton->setPosition(Vec2(center.x, baseY + kYLeave));
    addChild(leaveButton, 10);

    return true;
}

void ShopScene::buildSlots() {
    _slots.assign(_stock.size(), Slot());
    for (int i = 0; i < static_cast<int>(_stock.size()); ++i) {
        buildCardSlot(i);
    }

    _relicSlots.assign(_relicStock.size(), Slot());
    for (int i = 0; i < static_cast<int>(_relicStock.size()); ++i) {
        buildRelicSlot(i);
    }

    const Vec2 center = sceneCenter();

    // 邦布这一排没有卡面那么显眼，给一个标签说明「这是可以买的」，
    // 否则玩家会以为它和自己左上角那排一样，只是「我已经有的」。
    // 标签摆在遗物行的左边、同一高度：上面已经没有空隙可挤，
    // 而这一行左右各有约 290 的空白正好空着。
    if (!_relicStock.empty()) {
        auto* caption = UIKit::label("在售邦布", 18, Color3B(120, 112, 96));
        caption->setAnchorPoint(Vec2(1.0f, 0.5f));
        caption->setPosition(Vec2(
            center.x - (kRelicW + kRelicGap) * 0.5f - kRelicW * 0.5f - 12.0f,
            _bandRelicY));
        addChild(caption, 10);
    }

    // 服务行：刷新和删牌并排。两件事都是「花小钱换结构」，
    // 放在一起是让玩家在同一处权衡「这笔钱补牌还是改牌」。
    const float serviceGap = 40.0f;
    const float serviceX = (kServiceW + serviceGap) * 0.5f;

    auto* rerollButton = UIKit::textButton(
        StringUtils::format("刷新货架　¥%d", ht::kShopRerollPrice),
        Size(kServiceW, kServiceH), [this]() { reroll(); });
    rerollButton->setPosition(Vec2(center.x - serviceX, _bandServiceY));
    addChild(rerollButton, 10);

    auto* removalButton = UIKit::textButton(
        StringUtils::format("移除一张牌　¥%d", ht::kShopRemovalPrice),
        Size(kServiceW, kServiceH), [this]() { openRemoval(); });
    removalButton->setPosition(Vec2(center.x + serviceX, _bandServiceY));
    addChild(removalButton, 10);
}

void ShopScene::buildCardSlot(int index) {
    if (index < 0 || index >= static_cast<int>(_stock.size())) {
        return;
    }
    const ht::CardDef* card = ht::findCard(_stock[index].id);
    if (card == nullptr) {
        return;
    }

    clearSlot(_slots[index]);

    const Vec2 center = sceneCenter();
    const int count = static_cast<int>(_stock.size());
    const float x = center.x + (index - (count - 1) * 0.5f) * (kCardW + kCardGap);

    Slot& slot = _slots[index];

    // 锚点放左下角：cocos 里子节点的坐标是相对父节点「内容框左下角」量的，
    // 锚点只是把这个原点挪到父节点的某个位置。所以锚点用中心、
    // 子节点再各减半张卡，等于补偿了两次 —— 整排卡会往左下偏半张。
    auto* root = Node::create();
    root->setContentSize(Size(kCardW, kCardH));
    root->setAnchorPoint(Vec2::ZERO);
    root->setPosition(Vec2(x - kCardW * 0.5f, _bandCardY - kCardH * 0.5f));
    addChild(root, 10);
    slot.root = root;

    // 卡面永远按「能买」画，买不起只用整卡透明度表达。
    // 跟着 afford 重建卡面的话，买完一次就得把手里那几张全部重画一遍，
    // 而且是在触摸回调里删节点 —— 为了一个视觉状态不值这个风险。
    Node* face = CardView::create(*card, Size(kCardW, kCardH), false);
    face->setPosition(Vec2::ZERO);
    face->setCascadeOpacityEnabled(true);
    root->addChild(face, 0);
    slot.body = face;

    // 价格挂在卡片下方，所以局部 y 是负的（用条带坐标算，不写死数字）。
    const float priceLocalY = _bandPriceY - (_bandCardY - kCardH * 0.5f);
    slot.price = UIKit::label(
        StringUtils::format("¥ %d", _stock[index].price), 24, kCoinColor);
    slot.price->setPosition(Vec2(kCardW * 0.5f, priceLocalY));
    root->addChild(slot.price, 1);

    slot.sold = UIKit::label("已售出", 24, Color3B(110, 104, 96));
    slot.sold->setPosition(Vec2(kCardW * 0.5f, kCardH * 0.5f));
    slot.sold->setVisible(false);
    root->addChild(slot.sold, 3);

    const Rect local(0.0f, 0.0f, kCardW, kCardH);

    auto* listener = EventListenerTouchOneByOne::create();
    listener->setSwallowTouches(true);
    listener->onTouchBegan = [root, local](Touch* touch, Event*) {
        return local.containsPoint(root->convertToNodeSpace(touch->getLocation()));
    };
    listener->onTouchEnded = [this, root, local, index](Touch* touch, Event*) {
        if (local.containsPoint(root->convertToNodeSpace(touch->getLocation()))) {
            buy(index);
        }
    };
    Director::getInstance()->getEventDispatcher()
        ->addEventListenerWithSceneGraphPriority(listener, root);
}

void ShopScene::buildRelicSlot(int index) {
    if (index < 0 || index >= static_cast<int>(_relicStock.size())) {
        return;
    }
    const ht::RelicDef* relic = ht::findRelic(_relicStock[index].id);
    if (relic == nullptr) {
        return;
    }

    clearSlot(_relicSlots[index]);

    const Vec2 center = sceneCenter();
    const int count = static_cast<int>(_relicStock.size());
    const float x = center.x + (index - (count - 1) * 0.5f) * (kRelicW + kRelicGap);

    Slot& slot = _relicSlots[index];

    // 和卡槽同一套约定：root 锚点在左下角，子节点坐标从 (0,0) 起算。
    auto* root = Node::create();
    root->setContentSize(Size(kRelicW, kRelicH));
    root->setAnchorPoint(Vec2::ZERO);
    root->setPosition(Vec2(x - kRelicW * 0.5f, _bandRelicY - kRelicH * 0.5f));
    addChild(root, 10);
    slot.root = root;

    // 一块比卡面暗的底：遗物不该和卡牌抢注意力，它只是这一屏的第二件事。
    auto* panel = DrawNode::create();
    UIKit::drawPanel(panel, Vec2::ZERO, Size(kRelicW, kRelicH),
                     Color4F(0.07f, 0.08f, 0.10f, 0.92f), 10.0f,
                     Color4F(0.36f, 0.30f, 0.18f, 1.0f), 1.0f,
                     Color4F(0.0f, 0.0f, 0.0f, 0.25f), 2.0f);
    root->addChild(panel, 0);

    // body 只做「整块一起压暗 / 淡出」的容器，锚点同样在左下角，
    // 这样它里面的坐标和外层是同一套，不用再换一次脑子。
    auto* body = Node::create();
    body->setContentSize(Size(kRelicW, kRelicH));
    body->setAnchorPoint(Vec2::ZERO);
    body->setCascadeOpacityEnabled(true);
    root->addChild(body, 1);
    slot.body = body;

    const float midY = kRelicH * 0.5f;
    const float boxL = 14.0f;
    const float boxR = boxL + 36.0f;
    const float textX = boxR + 12.0f;

    auto* box = DrawNode::create();
    box->drawSolidRect(Vec2(boxL, midY - 18.0f), Vec2(boxR, midY + 18.0f),
                       Color4F(0.13f, 0.12f, 0.08f, 1.0f));
    box->drawRect(Vec2(boxL, midY - 18.0f), Vec2(boxR, midY + 18.0f),
                  Color4F(0.62f, 0.50f, 0.26f, 1.0f));
    body->addChild(box, 0);

    auto* glyph = UIKit::label(relic->glyph, 20, Color3B(236, 206, 138));
    glyph->setPosition(Vec2((boxL + boxR) * 0.5f, midY));
    body->addChild(glyph, 1);

    auto* name = UIKit::label(relic->name, 20, kRelicName);
    name->setAnchorPoint(Vec2(0.0f, 0.5f));
    name->setPosition(Vec2(textX, midY + 12.0f));
    body->addChild(name, 1);

    auto* text = UIKit::label(relic->text, 14, Color3B(146, 138, 120));
    text->setAnchorPoint(Vec2(0.0f, 0.5f));
    text->setPosition(Vec2(textX, midY - 14.0f));
    body->addChild(text, 1);

    slot.price = UIKit::label(
        StringUtils::format("¥ %d", _relicStock[index].price), 18, kCoinColor);
    slot.price->setAnchorPoint(Vec2(1.0f, 0.5f));
    slot.price->setPosition(Vec2(kRelicW - 14.0f, midY));
    body->addChild(slot.price, 1);

    slot.sold = UIKit::label("已售出", 20, Color3B(110, 104, 96));
    slot.sold->setPosition(Vec2(kRelicW * 0.5f, midY));
    slot.sold->setVisible(false);
    root->addChild(slot.sold, 3);

    const Rect local(0.0f, 0.0f, kRelicW, kRelicH);

    auto* listener = EventListenerTouchOneByOne::create();
    listener->setSwallowTouches(true);
    listener->onTouchBegan = [root, local](Touch* touch, Event*) {
        return local.containsPoint(root->convertToNodeSpace(touch->getLocation()));
    };
    listener->onTouchEnded = [this, root, local, index](Touch* touch, Event*) {
        if (local.containsPoint(root->convertToNodeSpace(touch->getLocation()))) {
            buyRelic(index);
        }
    };
    Director::getInstance()->getEventDispatcher()
        ->addEventListenerWithSceneGraphPriority(listener, root);
}

void ShopScene::clearSlot(Slot& slot) {
    if (slot.root != nullptr) {
        // 一个 root 拎着整个货位，删一个就够。
        // 挂在它上面的触摸监听会随节点一起注销，不用手动摘。
        slot.root->removeFromParent();
    }
    slot = Slot();
}

void ShopScene::markSold(Slot& slot) {
    if (slot.body != nullptr) {
        slot.body->runAction(FadeTo::create(0.22f, 42));
    }
    if (slot.price != nullptr) {
        slot.price->runAction(FadeOut::create(0.22f));
    }
    if (slot.sold != nullptr) {
        slot.sold->setVisible(true);
        slot.sold->setOpacity(0);
        slot.sold->runAction(FadeIn::create(0.28f));
    }
}

void ShopScene::buy(int index) {
    if (_busy || index < 0 || index >= static_cast<int>(_stock.size())) {
        return;
    }
    if (index < static_cast<int>(_sold.size()) && _sold[index]) {
        return;
    }

    ht::RunState& run = RunContext::run();

    if (run.deckSize() >= ht::RunState::kMaxDeckSize) {
        setHint("牌组已满，买下来也放不进去", Color3B(200, 150, 130));
        return;
    }

    const ht::ShopItem item = _stock[index];
    if (!run.spendCoins(item.price)) {
        setHint(StringUtils::format("差 %d 金币", item.price - run.coins()),
                Color3B(206, 132, 120));
        return;
    }

    // 钱先扣、牌后进。加牌失败（理论上只可能是牌组满）就把钱退回去，
    // 不能出现「钱没了牌也没了」这种让玩家骂人的状态。
    if (!run.addCard(item.id)) {
        run.addCoins(item.price);
        setHint("收纳失败，金币已退回", Color3B(200, 150, 130));
        return;
    }

    _sold[index] = true;
    if (index < static_cast<int>(_slots.size())) {
        markSold(_slots[index]);
    }

    const ht::CardDef* card = ht::findCard(item.id);
    setHint(StringUtils::format("「%s」已收入牌组　·　剩 %d 金币",
                                card ? card->name.c_str() : "牌",
                                run.coins()),
            Color3B(150, 220, 180));

    RunContext::saveRun();
    refreshHeader();
    refreshAffordability();
}

void ShopScene::buyRelic(int index) {
    if (_busy || index < 0 || index >= static_cast<int>(_relicStock.size())) {
        return;
    }
    if (index < static_cast<int>(_relicSold.size()) && _relicSold[index]) {
        return;
    }

    ht::RunState& run = RunContext::run();
    const ht::ShopItem item = _relicStock[index];

    if (!run.spendCoins(item.price)) {
        setHint(StringUtils::format("差 %d 金币", item.price - run.coins()),
                Color3B(206, 132, 120));
        return;
    }

    if (!run.addRelic(item.id)) {
        run.addCoins(item.price);
        setHint("这只邦布已经有了", Color3B(200, 150, 130));
        return;
    }

    _relicSold[index] = true;
    if (index < static_cast<int>(_relicSlots.size())) {
        markSold(_relicSlots[index]);
    }

    const ht::RelicDef* relic = ht::findRelic(item.id);
    setHint(StringUtils::format("「%s」已随身　·　%s",
                                relic ? relic->name.c_str() : "邦布",
                                relic ? relic->text.c_str() : ""),
            Color3B(232, 200, 140));

    RunContext::saveRun();
    refreshHeader();
    refreshAffordability();
}

void ShopScene::reroll() {
    if (_busy) {
        return;
    }

    ht::RunState& run = RunContext::run();
    if (!run.spendCoins(ht::kShopRerollPrice)) {
        setHint(StringUtils::format("刷新要 %d 金币，还差 %d",
                                    ht::kShopRerollPrice,
                                    ht::kShopRerollPrice - run.coins()),
                Color3B(206, 132, 120));
        return;
    }

    ++_rerollCount;
    const std::uint32_t seed =
        _seed + static_cast<std::uint32_t>(_rerollCount) * 7919u;
    const std::vector<ht::ShopItem> fresh = ht::rollShopStock(seed, kStockCount, _owner);

    // 只替换「还没卖出去」的货位。已经买走的那一格保持「已售出」——
    // 否则刷新一次它就又能买一遍，等于花钱把钱换成了刷牌机。
    int cursor = 0;
    int replaced = 0;
    for (int i = 0; i < static_cast<int>(_stock.size()); ++i) {
        if (i < static_cast<int>(_sold.size()) && _sold[i]) {
            continue;
        }
        if (cursor >= static_cast<int>(fresh.size())) {
            break;
        }
        _stock[i] = fresh[cursor++];
        buildCardSlot(i);
        ++replaced;
    }

    RunContext::saveRun();
    refreshHeader();
    refreshAffordability();

    if (replaced == 0) {
        setHint("货架已经空了，刷新没有意义", Color3B(160, 150, 130));
    } else {
        setHint(StringUtils::format("换了 %d 张　·　剩 %d 金币",
                                    replaced, run.coins()),
                Color3B(150, 210, 220));
    }
}

void ShopScene::openRemoval() {
    if (_busy) {
        return;
    }

    ht::RunState& run = RunContext::run();

    if (run.deckSize() <= ht::RunState::kMinDeckSize) {
        setHint(StringUtils::format("牌组只剩 %d 张，再删就抽不动了",
                                    run.deckSize()),
                Color3B(200, 150, 130));
        return;
    }
    if (run.coins() < ht::kShopRemovalPrice) {
        setHint(StringUtils::format("删牌要 %d 金币，还差 %d",
                                    ht::kShopRemovalPrice,
                                    ht::kShopRemovalPrice - run.coins()),
                Color3B(206, 132, 120));
        return;
    }

    DeckOverlay* overlay = DeckOverlay::create(
        run.deck(),
        StringUtils::format("移除一张牌　·　¥%d", ht::kShopRemovalPrice),
        [this](int deckIndex) {
            ht::RunState& state = RunContext::run();

            const std::string id = (deckIndex >= 0 && deckIndex < state.deckSize())
                ? state.deck()[deckIndex]
                : std::string();
            const ht::CardDef* card = ht::findCard(id);
            const std::string name = card ? card->name : std::string("这张牌");

            if (!state.spendCoins(ht::kShopRemovalPrice)) {
                setHint("金币不够了，这次没有删", Color3B(206, 132, 120));
                return;
            }
            if (!state.removeCard(deckIndex)) {
                state.addCoins(ht::kShopRemovalPrice);
                setHint("这张牌删不掉（牌组已到底线）", Color3B(200, 150, 130));
                return;
            }

            RunContext::saveRun();
            refreshHeader();
            refreshAffordability();
            setHint(StringUtils::format("「%s」已从牌组移除　·　剩 %d 张",
                                        name.c_str(), state.deckSize()),
                    Color3B(150, 220, 180));
        });
    if (overlay != nullptr) {
        addChild(overlay, 100);
    }
}

void ShopScene::openDeck() {
    ht::RunState& run = RunContext::run();
    DeckOverlay* overlay = DeckOverlay::create(
        run.deck(), "我的牌组", nullptr);
    if (overlay != nullptr) {
        addChild(overlay, 100);
    }
}

void ShopScene::refreshHeader() {
    ht::RunState& run = RunContext::run();
    _coinLabel->setString(StringUtils::format("¥ %d", run.coins()));
    _deckLabel->setString(StringUtils::format("牌组 %d / %d　»",
                                              run.deckSize(), ht::RunState::kMaxDeckSize));
}

void ShopScene::refreshAffordability() {
    ht::RunState& run = RunContext::run();
    const bool roomInDeck = run.deckSize() < ht::RunState::kMaxDeckSize;

    for (int i = 0; i < static_cast<int>(_slots.size()) &&
                    i < static_cast<int>(_stock.size()); ++i) {
        if (i < static_cast<int>(_sold.size()) && _sold[i]) {
            continue;
        }
        const bool affordable = roomInDeck && run.coins() >= _stock[i].price;
        if (_slots[i].body != nullptr) {
            _slots[i].body->setOpacity(affordable ? 255 : 104);
        }
        if (_slots[i].price != nullptr) {
            _slots[i].price->setColor(affordable ? kCoinColor : kCoinDim);
        }
    }

    for (int i = 0; i < static_cast<int>(_relicSlots.size()) &&
                    i < static_cast<int>(_relicStock.size()); ++i) {
        if (i < static_cast<int>(_relicSold.size()) && _relicSold[i]) {
            continue;
        }
        const bool affordable = run.coins() >= _relicStock[i].price;
        if (_relicSlots[i].body != nullptr) {
            _relicSlots[i].body->setOpacity(affordable ? 255 : 104);
        }
        if (_relicSlots[i].price != nullptr) {
            _relicSlots[i].price->setColor(affordable ? kCoinColor : kCoinDim);
        }
    }
}

void ShopScene::leave() {
    if (_busy) {
        return;
    }
    _busy = true;

    ht::RunState& run = RunContext::run();
    run.completeNode();
    RunContext::saveRun();

    Director::getInstance()->replaceScene(MapScene::createScene());
}

void ShopScene::setHint(const std::string& text, const Color3B& color) {
    if (_hintLabel == nullptr) {
        return;
    }
    _hintLabel->setString(text);
    _hintLabel->setColor(color);
}
