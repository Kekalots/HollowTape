#include "scenes/RewardScene.h"
#include "scenes/MapScene.h"
#include "scenes/RunContext.h"
#include "scenes/StartScene.h"
#include "ui/CardView.h"
#include "ui/DeckList.h"
#include "ui/RelicBar.h"
#include "ui/UIKit.h"
#include "ui/Theme.h"

#include "core/CardTable.h"
#include "core/MapData.h"
#include "core/RelicTable.h"
#include "core/Rewards.h"
#include "core/RunState.h"

#include <algorithm>
#include <new>

USING_NS_CC;

namespace {

const float kCardWidth = 200.0f;
const float kCardHeight = 270.0f;
const float kCardSpacing = 236.0f;
const float kCardY = 336.0f;

}

RewardScene* RewardScene::createScene() {
    RewardScene* ret = new (std::nothrow) RewardScene();
    if (ret && ret->init()) {
        ret->autorelease();
        return ret;
    }
    delete ret;
    return nullptr;
}

bool RewardScene::init() {
    if (!Scene::init()) {
        return false;
    }

    const Size visible = Director::getInstance()->getVisibleSize();
    const Vec2 origin = Director::getInstance()->getVisibleOrigin();
    const Vec2 center(origin.x + visible.width * 0.5f,
                      origin.y + visible.height * 0.5f);
    const float top = origin.y + visible.height;

    auto* bg = LayerGradient::create(Theme::kBgTop, Theme::kBgBottom);
    bg->setContentSize(visible);
    addChild(bg, -1);

    // 没存档说明是被异常路径推进来的（比如大厅被清档后场景还没换），
    // 与其在这里崩，不如安静地退回主界面。
    if (!RunContext::hasRun()) {
        Director::getInstance()->replaceScene(StartScene::createScene());
        return true;
    }

    ht::RunState& run = RunContext::run();
    const std::vector<ht::MapNode>& nodes = ht::mapNodes();
    const int justCleared = run.lastNode();

    std::string sourceName = "空洞";
    ht::NodeKind sourceKind = ht::NodeKind::Battle;
    if (justCleared >= 0 && justCleared < static_cast<int>(nodes.size())) {
        sourceName = nodes[justCleared].name;
        sourceKind = nodes[justCleared].kind;
    }

    const std::uint32_t seed = run.seed()
        + static_cast<std::uint32_t>(justCleared + 1) * 104729u
        + 7u;
    _options = ht::rollRewards(ht::rewardPoolFor(sourceKind), seed, 3, run.character());

    // 首领固定三张 S；精英和换乘走 A/S 那一档，标题共用一个「高阶」。
    // 首领单独起一个名字，是因为「打完首领拿到的牌」和「打完精英拿到的牌」
    // 在玩家心里不是同一件事 —— 前者是这一层的收束，后者只是路上的一次加码。
    const bool boss = (sourceKind == ht::NodeKind::Boss);
    const bool elite = (sourceKind == ht::NodeKind::Elite || boss);
    _deckFull = run.deckSize() >= ht::RunState::kMaxDeckSize;

    // 牌和它们的说明都挂在这一层。牌组满的时候要停掉的是「这一层的触摸」，
    // 不是逐张去停 —— 万一将来多挂一条说明，也不会漏掉一处。
    _cardLayer = Node::create();
    addChild(_cardLayer, 10);

    auto* title = UIKit::label(boss ? "首领战利品 · 稀世"
                                    : (elite ? "战利品 · 高阶" : "拾取余烬"),
                               (boss || elite) ? 48 : 44,
                               (boss || elite) ? Color3B(238, 196, 128)
                                               : Color3B(224, 232, 244));
    title->setPosition(Vec2(center.x, top - 88.0f));
    addChild(title, 5);

    auto* sub = UIKit::label(
        StringUtils::format("%s　·　%s战报　·　HP %d / %d",
                            sourceName.c_str(),
                            boss ? "首领" : (elite ? "精英" : "遭遇"),
                            run.hp(), run.maxHp()),
        22, Color3B(112, 126, 146));
    sub->setPosition(Vec2(center.x, top - 136.0f));
    addChild(sub, 5);

    auto* coinLabel = UIKit::label(
        StringUtils::format("¥ %d", run.coins()), 22, Color3B(238, 202, 108));
    coinLabel->setAnchorPoint(Vec2(1.0f, 0.5f));
    coinLabel->setPosition(Vec2(origin.x + visible.width - 56.0f, top - 48.0f));
    addChild(coinLabel, 5);

    auto* deckLabel = UIKit::label(
        StringUtils::format("牌组 %d / %d", run.deckSize(), ht::RunState::kMaxDeckSize),
        19, Color3B(96, 108, 126));
    deckLabel->setAnchorPoint(Vec2(1.0f, 0.5f));
    deckLabel->setPosition(Vec2(origin.x + visible.width - 56.0f, top - 80.0f));
    addChild(deckLabel, 5);

    // 已拿到的遗物排到左上角。
    //
    // 原来放在三选一正上方、居中对齐，结果和标题、副标题挤成三层竖排，
    // 三件遗物横着摆开之后整块区域又宽又矮，看着比卡面还抢眼。
    // 角落是这一屏最不抢戏的位置：玩家在这一屏的视线起点是卡面，
    // 遗物只需要「抬眼能确认」，不需要摆在动线上。
    //
    // 商店那一屏已经把自持遗物摆在左上角，这里跟它对齐 ——
    // 两个界面用的是同一套位置，玩家不用重新找。
    {
        Node* bar = RelicBar::create(run.relics(), 30.0f, 8.0f, nullptr);
        if (bar != nullptr && bar->getContentSize().width > 0.0f) {
            const float x = origin.x + 56.0f;
            const float y = top - 78.0f;

            bar->setPosition(Vec2(x, y));
            addChild(bar, 5);

            // 标签放右边同一行，不放到上面 —— 上面就是标题行，
            // 再加一行小字会把它重新拉回「三层竖排」的老样子。
            // 写「随身」而不是「邦布」：这一排里还有开局就带着的音擎，
            // 把它们统一叫邦布，等于在界面上说错话。
            auto* caption = UIKit::label("随身", 17, Color3B(110, 122, 140));
            caption->setAnchorPoint(Vec2(0.0f, 0.5f));
            caption->setPosition(Vec2(x + bar->getContentSize().width + 14.0f,
                                      y + bar->getContentSize().height * 0.5f));
            addChild(caption, 5);
        }
    }

    const int count = static_cast<int>(_options.size());
    _hintLabel = UIKit::label("", 20, Color3B(120, 132, 150));
    _hintLabel->setPosition(Vec2(center.x, origin.y + 118.0f));
    addChild(_hintLabel, 5);

    if (count == 0) {
        setHint("这个节点没有可拾取的东西", Color3B(120, 120, 120));
    } else if (_deckFull) {
        // 不再说「只能放弃」：卡照样能点，点了会先请你删一张。
        setHint(StringUtils::format("牌组已满（%d / %d）　·　选一张，就要先删一张",
                                    run.deckSize(), ht::RunState::kMaxDeckSize),
                Color3B(206, 166, 112));
    } else {
        setHint(boss ? "点击一张卡加入牌组　·　三张全是 S 档"
                     : "点击一张卡加入牌组　·　一局只有这一次机会",
                Color3B(120, 132, 150));
    }

    for (int i = 0; i < count; ++i) {
        buildCard(i, _options[i]);
    }

    auto* skip = UIKit::textButton(count == 0 ? "继续下潜" : "跳过",
                                   Size(200.0f, 56.0f), [this]() {
        leave();
    });
    skip->setPosition(Vec2(center.x, origin.y + 56.0f));
    // 挂进卡片层：删牌清单打开时它会跟着一起被停掉，
    // 不至于在清单底下留一颗「跳过」把整场战利品跳过去。
    _cardLayer->addChild(skip, 0);

    return true;
}

void RewardScene::buildCard(int index, const std::string& cardId) {
    const ht::CardDef* card = ht::findCard(cardId);
    if (card == nullptr) {
        return;
    }

    const Size visible = Director::getInstance()->getVisibleSize();
    const Vec2 origin = Director::getInstance()->getVisibleOrigin();
    const Vec2 center(origin.x + visible.width * 0.5f,
                      origin.y + visible.height * 0.5f);

    const float x = center.x + (index - (static_cast<int>(_options.size()) - 1) * 0.5f) * kCardSpacing;

    // 牌组满也画满色的卡：这一屏要给的是「三张里我能换到哪一张」，
    // 压暗会把问题变成「三张都不给」——那是另一句话。
    Node* face = CardView::create(*card, Size(kCardWidth, kCardHeight), false);
    face->setAnchorPoint(Vec2(0.5f, 0.5f));
    face->setPosition(Vec2(x, kCardY));
    _cardLayer->addChild(face, 0);
    _cardNodes.push_back(face);

    // 品质写在卡的上方而不是卡内：大卡上留白有限，把「这是 S」放大到
    // 一眼能看见的位置，比塞进卡角更有说服力。
    const Color3B accent = CardView::rarityColor(card->rarity);
    auto* rarityLabel = UIKit::label(
        StringUtils::format("%s 级　·　%s", ht::rarityLetter(card->rarity), ht::rarityName(card->rarity)),
        card->rarity == ht::Rarity::Legendary ? 26 : 24, accent);
    rarityLabel->setPosition(Vec2(x, kCardY + kCardHeight * 0.5f + 34.0f));
    _cardLayer->addChild(rarityLabel, 0);

    // 「已有 ×2」比任何说明都直接：看到第四章斩击，玩家自己就知道该不该拿。
    ht::RunState& run = RunContext::run();
    const int owned = run.countCard(cardId);
    std::string ownedText = owned > 0
        ? StringUtils::format("牌组中已有 ×%d", owned)
        : std::string("牌组中没有");
    auto* ownedLabel = UIKit::label(ownedText, 18,
                                    owned > 0 ? Color3B(126, 140, 158) : Color3B(98, 116, 108));
    ownedLabel->setPosition(Vec2(x, kCardY - kCardHeight * 0.5f - 26.0f));
    _cardLayer->addChild(ownedLabel, 0);

    auto* listener = EventListenerTouchOneByOne::create();
    listener->setSwallowTouches(true);

    Node* node = face;
    listener->onTouchBegan = [node](Touch* touch, Event*) {
        const Vec2 local = node->convertToNodeSpace(touch->getLocation());
        if (!Rect(0.0f, 0.0f, kCardWidth, kCardHeight).containsPoint(local)) {
            return false;
        }
        node->setScale(1.03f);
        return true;
    };
    listener->onTouchEnded = [this, node, index](Touch* touch, Event*) {
        node->setScale(1.0f);
        const Vec2 local = node->convertToNodeSpace(touch->getLocation());
        if (Rect(0.0f, 0.0f, kCardWidth, kCardHeight).containsPoint(local)) {
            choose(index);
        }
    };
    listener->onTouchCancelled = [node](Touch*, Event*) {
        node->setScale(1.0f);
    };

    Director::getInstance()->getEventDispatcher()
        ->addEventListenerWithSceneGraphPriority(listener, face);
}

void RewardScene::choose(int index) {
    if (_busy) {
        return;
    }
    if (index < 0 || index >= static_cast<int>(_options.size())) {
        return;
    }
    _busy = true;

    // 选中的那张往上抬并放大，其余两张退到后面。
    // 这一下 0.3 秒不是装饰：它让「我选了哪个」这件事有明确反馈，
    // 否则点完就跳场景，玩家会怀疑自己是不是点错了。
    for (int i = 0; i < static_cast<int>(_cardNodes.size()); ++i) {
        Node* node = _cardNodes[i];
        if (i == index) {
            node->runAction(Spawn::create(
                MoveBy::create(0.26f, Vec2(0.0f, 26.0f)),
                ScaleTo::create(0.26f, 1.08f),
                nullptr));
            node->setLocalZOrder(20);
        } else {
            node->runAction(Spawn::create(
                FadeTo::create(0.26f, 70),
                ScaleTo::create(0.26f, 0.94f),
                nullptr));
        }
    }

    const std::string picked = _options[index];
    const std::string pickedName = ht::findCard(picked) ? ht::findCard(picked)->name : "";

    // 牌组满：这张先挂着，去删一张再回来放。
    //
    // 不在这里直接 addCard —— RunState::addCard 到了上限会静默拒收，
    // 玩家点了一张、看到「已收入」，牌组里却没有，这是最坏的一种不一致。
    if (_deckFull) {
        _pendingCard = picked;
        setHint(StringUtils::format("先删去一张，给「%s」腾位置", pickedName.c_str()),
                Color3B(206, 166, 112));
        runAction(Sequence::create(
            DelayTime::create(0.36f),
            CallFunc::create([this]() { openPurge(); }),
            nullptr));
        return;
    }

    setHint(StringUtils::format("「%s」已收入牌组", pickedName.c_str()),
            Color3B(150, 220, 180));

    runAction(Sequence::create(
        DelayTime::create(0.42f),
        CallFunc::create([this, picked]() {
            ht::RunState& run = RunContext::run();
            run.addCard(picked);
            RunContext::saveRun();
            Director::getInstance()->replaceScene(MapScene::createScene());
        }),
        nullptr));
}

void RewardScene::openPurge() {
    if (!RunContext::hasRun() || _pendingCard.empty()) {
        return;
    }

    // 每次都重建：清单的副标题里写着「删完把「XX」放进来」，
    // 玩家先按返回、再选另一张的话，旧清单会把上一张的名字留在那儿。
    if (_purge != nullptr) {
        _purge->removeFromParent();
        _purge = nullptr;
    }
    buildPurge();
    if (_purge == nullptr) {
        // 建不出来（内存或牌组已空）就别把玩家卡在这一屏：直接收下，
        // addCard 反正会自己判上限，不会把牌组撑破。
        finishWithPending();
        return;
    }

    // 清单铺在三张卡上面。看不见不等于点不到 —— 引擎的触摸分发只看 paused，
    // 所以必须把整层的监听停掉，否则点一行牌会同时选中它和后面的卡。
    freezeCards(true);
    _purge->setActive(true);

    const ht::CardDef* pending = ht::findCard(_pendingCard);
    setHint(StringUtils::format("删去一张　·　空出的位置留给「%s」",
                                pending ? pending->name.c_str() : ""),
            Color3B(206, 166, 112));
}

void RewardScene::buildPurge() {
    ht::RunState& run = RunContext::run();
    const ht::CardDef* pending = ht::findCard(_pendingCard);

    _purge = ht::DeckList::create(
        ht::DeckList::Action::Remove, run, "先删去一张",
        StringUtils::format("牌组 %d / %d　·　删完把「%s」放进来",
                            run.deckSize(), ht::RunState::kMaxDeckSize,
                            pending ? pending->name.c_str() : ""));
    if (_purge == nullptr) {
        return;
    }

    // 这里给「返回」：删牌是可以反悔的，玩家可能只是手滑点了张卡。
    // 换乘点的锻打没有返回，那是因为它是一次二选一的承诺；
    // 这里本来就是一场战斗白给的东西，不该因为他点错一下就没了。
    _purge->setOnCancel([this]() { closePurge(); });
    _purge->setOnDone([this](const std::string&) { finishWithPending(); });

    addChild(_purge, 20);
}

void RewardScene::closePurge() {
    if (_purge != nullptr) {
        _purge->setActive(false);
    }
    freezeCards(false);
    restoreCards();
    _pendingCard.clear();
    _busy = false;
    setHint(StringUtils::format("牌组已满（%d / %d）　·　选一张，就要先删一张",
                                RunContext::run().deckSize(),
                                ht::RunState::kMaxDeckSize),
            Color3B(206, 166, 112));
}

void RewardScene::finishWithPending() {
    ht::RunState& run = RunContext::run();
    const std::string picked = _pendingCard;
    _pendingCard.clear();

    // 先把清单收起来，否则「已收入牌组」这行字被它压在下面，玩家看不到。
    if (_purge != nullptr) {
        _purge->setActive(false);
    }

    if (!picked.empty()) {
        const ht::CardDef* card = ht::findCard(picked);
        if (run.addCard(picked)) {
            setHint(StringUtils::format("「%s」已收入牌组",
                                        card ? card->name.c_str() : ""),
                    Color3B(150, 220, 180));
        } else {
            setHint("牌组还是满的　·　这张没能收下", Color3B(190, 140, 120));
        }
    }
    RunContext::saveRun();

    runAction(Sequence::create(
        DelayTime::create(0.52f),
        CallFunc::create([]() {
            Director::getInstance()->replaceScene(MapScene::createScene());
        }),
        nullptr));
}

void RewardScene::freezeCards(bool frozen) {
    if (_cardLayer == nullptr) {
        return;
    }
    auto* dispatcher = Director::getInstance()->getEventDispatcher();
    if (frozen) {
        dispatcher->pauseEventListenersForTarget(_cardLayer, true);
    } else {
        dispatcher->resumeEventListenersForTarget(_cardLayer, true);
    }
}

void RewardScene::restoreCards() {
    // 选中的那张被 MoveBy 抬过 26 点，其余两张被淡到 70。要回退就得三样都归位：
    // 停动作（避免正在跑的那条把位置又改回去）、复位、满不透明度、层序放回。
    for (Node* node : _cardNodes) {
        if (node == nullptr) {
            continue;
        }
        node->stopAllActions();
        node->setScale(1.0f);
        node->setOpacity(255);
        node->setPositionY(kCardY);
        node->setLocalZOrder(0);
    }
}

void RewardScene::leave() {
    if (_busy) {
        return;
    }
    _busy = true;

    RunContext::saveRun();
    Director::getInstance()->replaceScene(MapScene::createScene());
}

void RewardScene::setHint(const std::string& text, const Color3B& color) {
    if (_hintLabel == nullptr) {
        return;
    }
    _hintLabel->setString(text);
    _hintLabel->setColor(color);
}
