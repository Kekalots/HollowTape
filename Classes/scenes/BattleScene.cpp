#include "scenes/BattleScene.h"
#include "scenes/MapScene.h"
#include "scenes/RewardScene.h"
#include "scenes/RunContext.h"
#include "scenes/StartScene.h"
#include "coop/CoopContext.h"
#include "coop/CoopSession.h"
#include "ui/CardView.h"
#include "ui/UIKit.h"
#include "ui/Theme.h"
#include "audio/AudioManager.h"

#include "core/Economy.h"
#include "core/CharacterTable.h"
#include "core/MapData.h"
#include "core/RelicTable.h"
#include "ui/RelicBar.h"

#include <algorithm>
#include <cstdint>
#include <new>

USING_NS_CC;

namespace {

const float kCardWidth = 138.0f;
const float kCardHeight = 186.0f;
const float kCardSpacing = 148.0f;
const float kHandY = 118.0f;

const float kFoeWidth = 168.0f;
const float kFoeHeight = 218.0f;
const float kFoeSpacing = 196.0f;
const float kFoeY = 444.0f;

// 玩家角色框。比敌人框（168×218）大一圈，摆在左侧状态栏右缘（272）和
// 三个敌人时最左那个（左边缘 530）中间那块空地上 —— 258 宽只够放 200，
// 再多就会把敌人挤歪。中轴和敌人齐平，「你在这头、它们在那头」才是对峙。
const float kPlayerW = 200.0f;
const float kPlayerH = 252.0f;
const float kPlayerCenterX = 404.0f;
// 框内立绘区：底部 36 让给名字。
const float kPlayerArtH = 196.0f;
const float kPlayerArtY = 38.0f;
// 框上方那根长血条。比敌人的血条（132 宽）长一半 —— 它是这一屏最需要
// 一眼读到的数，缩在左上角一行小字里浪费了这个位置。
const float kPlayerBarH = 16.0f;
const float kPlayerBarGap = 14.0f;

const Color4F kFoeFillAlive(0.09f, 0.12f, 0.14f, 0.98f);
const Color4F kFoeFillDead(0.06f, 0.06f, 0.07f, 1.0f);
const Color4F kFoeBorderAlive(0.38f, 0.43f, 0.46f, 1.0f);
const Color4F kFoeBorderDead(0.17f, 0.17f, 0.19f, 1.0f);
const Color4F kFoeBorderTarget(0.82f, 0.94f, 0.31f, 1.0f);
const Color4F kFoeBorderStun(0.62f, 0.48f, 0.86f, 1.0f);

// 玩家一侧的主色。不用 Theme::kPrimaryFill —— 那个亮黄绿在战斗里是
// 「可以打的目标」的意思，套到自己框上会和敌人被选中时的边框撞车。
// 青蓝是这一屏唯一属于「我方」的颜色。
const Color4F kPlayerAccent(0.36f, 0.80f, 0.92f, 1.0f);

// 素材文件名。扩展名按顺序试 —— 立绘的格式不受控，png / jpg 都得认。
// 都找不到时返回空串，由调用方画占位，而不是让 Sprite::create 拿到空路径。
std::string assetFile(const std::string& base) {
    if (base.empty()) {
        return std::string();
    }
    const char* exts[] = { ".png", ".jpg", ".jpeg" };
    for (const char* ext : exts) {
        const std::string path = "res/" + base + ext;
        if (FileUtils::getInstance()->isFileExist(path)) {
            return path;
        }
    }
    return std::string();
}

}

BattleScene* BattleScene::create(int nodeIndex) {
    BattleScene* ret = new (std::nothrow) BattleScene();
    if (ret && ret->init(nodeIndex)) {
        ret->autorelease();
        return ret;
    }
    delete ret;
    return nullptr;
}

bool BattleScene::init(int nodeIndex) {
    if (!Scene::init()) {
        return false;
    }

    const std::vector<ht::MapNode>& nodes = ht::mapNodes();
    if (nodeIndex < 0 || nodeIndex >= static_cast<int>(nodes.size())) {
        return false;
    }

    const ht::MapNode& node = nodes[nodeIndex];
    AudioManager::playBgm(node.kind == ht::NodeKind::Boss ? AudioManager::Bgm::Boss
                                                          : AudioManager::Bgm::Battle);
    _nodeIndex = nodeIndex;
    _depth = node.row + 1;   // 行号从 0 起，显示给人看的层数从 1 起
    _nodeName = node.name;

    _visible = Director::getInstance()->getVisibleSize();
    _origin = Director::getInstance()->getVisibleOrigin();
    _center.set(_origin.x + _visible.width * 0.5f,
                _origin.y + _visible.height * 0.5f);

    // 拿跑图层的血量上限和牌组，但战斗内部的牌序、手牌、能量全部重新生成。
    ht::RunState fallback = ht::RunState::newRun(1u);
    const ht::RunState& run = RunContext::hasRun() ? RunContext::run() : fallback;

    const std::uint32_t seed = run.seed()
        + static_cast<std::uint32_t>(nodeIndex + 1) * 7919u;

    _ownedBattle.reset(new ht::Battle(run.maxHp(), run.deck(),
                                      ht::buildRelicMods(run.relics()), seed));
    _battle = _ownedBattle.get();
    _battle->setPlayerHp(run.hp());
    for (const ht::FoeSpec& foe : node.foes) {
        _battle->addEnemy(foe.name, foe.name, foe.hp, foe.attack, foe.guard, foe.cycle,
                          foe.bar);
    }
    _battle->startBattle();
    _battle->clearEvents();

    buildFrame();
    buildFoes();
    buildPlayer();
    buildRelics();
    refreshStatus();
    refreshFoes();
    rebuildHand();

    return true;
}

BattleScene* BattleScene::createCoop() {
    BattleScene* ret = new (std::nothrow) BattleScene();
    if (ret && ret->initCoop()) {
        ret->autorelease();
        return ret;
    }
    delete ret;
    return nullptr;
}

bool BattleScene::initCoop() {
    if (!Scene::init()) {
        return false;
    }
    if (!CoopContext::active()) {
        return false;
    }

    _session = CoopContext::session();
    if (_session == nullptr || _session->battle() == nullptr) {
        return false;
    }

    _visible = Director::getInstance()->getVisibleSize();
    _origin = Director::getInstance()->getVisibleOrigin();
    _center.set(_origin.x + _visible.width * 0.5f,
                _origin.y + _visible.height * 0.5f);

    // 战斗本体由会话持有，这里只借指针；撤离/结束时由 CoopContext 统一释放。
    _battle = _session->battle();
    _myIndex = _session->myPlayerIndex();
    AudioManager::playBgm(AudioManager::Bgm::Boss);
    _nodeName = "联机合作";

    buildFrame();
    buildFoes();
    buildPlayer();
    refreshStatus();
    refreshFoes();
    rebuildHand();

    // 每帧轮询会话：把对端动作同步到本地，并检测断线。
    scheduleUpdate();
    return true;
}

void BattleScene::update(float dt) {
    if (_session == nullptr || _ended) {
        return;
    }

    const int turnBefore = _battle->turn();
    const bool wasPending = _session->actionPending();
    _session->update();

    if (_session->failed()) {
        // 队友断开。直接判负并回主界面。
        _ended = true;
        _resultLabel->setString("连接中断");
        _resultLabel->setColor(Color3B(232, 130, 130));
        _resultLabel->setVisible(true);
        _resultSubLabel->setString(_session->failureReason());
        _resultSubLabel->setVisible(true);
        runAction(Sequence::create(
            DelayTime::create(1.6f),
            CallFunc::create([]() {
                CoopContext::shutdown();
                Director::getInstance()->replaceScene(StartScene::createScene());
            }),
            nullptr));
        return;
    }

    const bool answered = wasPending && !_session->actionPending();
    if (answered) {
        const int index = _submittedIndex;
        _submittedIndex = -1;
        if (_session->lastActionRejected()) {
            if (!_battle->over()) {
                AudioManager::playError();
                floatText("操作已失效，请重试", _center, Color3B(255, 190, 120), 0, 0.5f);
            }
        } else if (index >= 0) {
            presentCard(index, _submittedId, _submittedKeyword);
            return;
        } else {
            AudioManager::playCardDiscard();
        }
    }
    if (_battle->turn() != turnBefore) AudioManager::playEnemy();

    // 先播放最后一击，再显示结算。收手和拒绝可能没有战斗事件。
    if (answered || !_battle->events().empty() || _battle->over()) {
        playEvents();
        refreshStatus();
        // 队友出牌时保留我已选中的牌，待选目标仍可重选。
        if (answered || _battle->turn() != turnBefore || _battle->over() ||
            _battle->playerHp(_myIndex) <= 0) {
            _hintLabel->setVisible(false);
            rebuildHand();
        }
        refreshFoes();
        finishBattle();
    } else {
        refreshStatus();
    }

    // 自己倒下的第一帧：红字提示一次，之后只剩「看着打」。
    // 判 _ended 是为了不跟「全员倒下 / 敌人清光」抢同一帧 —— 那时候该出结果面板，
    // 而不是先飘一句「队友仍在战斗」。
    if (!_ended && !_downShown && _battle->playerHp(_myIndex) <= 0) {
        showPlayerDown();
    }
}

void BattleScene::showPlayerDown() {
    _downShown = true;

    if (_downLabel != nullptr) {
        _downLabel->setString("你已倒下　·　队友仍在战斗");
        _downLabel->stopAllActions();
        _downLabel->setOpacity(255);
        _downLabel->setVisible(true);
        // 停 2 秒再淡出：够读完一句话，又不至于一直挂在屏幕中间挡视线。
        _downLabel->runAction(Sequence::create(
            DelayTime::create(2.0f),
            FadeOut::create(0.7f),
            Hide::create(),
            nullptr));
    }

    AudioManager::playDefeat();

    // 手上还捏着一张待选目标的牌的话撤掉。红字消了之后再挂着一条
    // 「选择目标 · 再点一次卡片取消」，会让人以为自己还能打。
    if (_pendingCard >= 0) {
        cancelTargeting();
    }

    refreshStatus();
    rebuildHand();
}

void BattleScene::buildFrame() {
    UIKit::addBackdrop(this, _origin, _visible, UIKit::Backdrop::Depths, 214);

    const float top = _origin.y + _visible.height;
    const float right = _origin.x + _visible.width;

    auto* hud = DrawNode::create();
    const Color4F tray(0.042f, 0.06f, 0.071f, 0.93f);
    UIKit::drawCutPanel(hud, Vec2(_origin.x + 24.0f, top - 78.0f),
                        Size(_visible.width - 48.0f, 64.0f), tray, Theme::kPanelStroke);
    UIKit::drawCutPanel(hud, Vec2(_origin.x + 34.0f, _origin.y + 345.0f),
                        Size(238.0f, 263.0f), tray, Theme::kPanelStroke, 20.0f);
    UIKit::drawCutPanel(hud, Vec2(_origin.x + 24.0f, _origin.y + 12.0f),
                        Size(_visible.width - 48.0f, 218.0f), tray, Theme::kPanelStroke, 20.0f);
    hud->drawSegment(Vec2(right - 243.0f, _origin.y + 31.0f),
                     Vec2(right - 243.0f, _origin.y + 211.0f), 1.0f, Theme::kPanelStroke);
    hud->drawSolidRect(Vec2(_origin.x + 59.0f, _origin.y + 593.0f),
                       Vec2(_origin.x + 115.0f, _origin.y + 596.0f), Theme::kPrimaryFill);
    addChild(hud, 0);

    _retreatButton = UIKit::textButton("撤离", Size(110.0f, 50.0f), [this]() {
        onRetreatClicked();
    });
    _retreatButton->setPosition(Vec2(_origin.x + 85.0f, top - 46.0f));
    addChild(_retreatButton, 20);

    auto* nodeLabel = UIKit::label(
        StringUtils::format("%s　·　深度 %d", _nodeName.c_str(), _depth), 26,
        Theme::kTextPrimary);
    nodeLabel->setAnchorPoint(Vec2(0.0f, 0.5f));
    nodeLabel->setPosition(Vec2(_origin.x + 176.0f, top - 46.0f));
    addChild(nodeLabel, 5);

    _turnLabel = UIKit::label("", 22, Theme::kAccent);
    _turnLabel->setPosition(Vec2(_center.x + 250.0f, top - 46.0f));
    addChild(_turnLabel, 5);

    // 联机时显示队友的状态（血/护盾/能量），单机下保持隐藏。
    _allyLabel = UIKit::label("", 20, Color3B(196, 214, 232));
    _allyLabel->setAnchorPoint(Vec2(1.0f, 1.0f));
    _allyLabel->setPosition(Vec2(_origin.x + _visible.width - 24.0f, top - 84.0f));
    _allyLabel->setVisible(false);
    addChild(_allyLabel, 5);

    // 血量不再写在这里：它有了角色框上方那根长血条，缩在左上角一行小字里
    // 反而和敌人那三条血条对不上位置。这一列从护盾开始。
    _blockLabel = UIKit::label("", 22, Color3B(126, 194, 232));
    _blockLabel->setAnchorPoint(Vec2(0.0f, 0.5f));
    _blockLabel->setPosition(Vec2(_origin.x + 60.0f, _origin.y + 570.0f));
    addChild(_blockLabel, 5);

    _energyLabel = UIKit::label("", 24, Theme::kAccent);
    _energyLabel->setAnchorPoint(Vec2(0.0f, 0.5f));
    _energyLabel->setPosition(Vec2(_origin.x + 60.0f, _origin.y + 528.0f));
    addChild(_energyLabel, 5);

    _pileLabel = UIKit::label("", 16, Theme::kTextSecondary);
    _pileLabel->setPosition(Vec2(right - 132.0f, _origin.y + 55.0f));
    addChild(_pileLabel, 5);

    // 连击叠层。排在遗物栏下面：它是遗物给的效果，读起来是「这件东西现在到几层了」。
    _comboLabel = UIKit::label("", 20, Color3B(232, 176, 108));
    _comboLabel->setAnchorPoint(Vec2(0.0f, 0.5f));
    _comboLabel->setPosition(Vec2(_origin.x + 60.0f, _origin.y + 446.0f));
    _comboLabel->setVisible(false);
    addChild(_comboLabel, 5);

    // 本场结算次数（挽昼）。和连击层并排但不同行：一个角色只可能有一种，
    // 分开摆是为了将来真有双流派时也不会叠在一起。
    _emberLabel = UIKit::label("", 20, Color3B(226, 138, 86));
    _emberLabel->setAnchorPoint(Vec2(0.0f, 0.5f));
    _emberLabel->setPosition(Vec2(_origin.x + 60.0f, _origin.y + 414.0f));
    _emberLabel->setVisible(false);
    addChild(_emberLabel, 5);

    _hintLabel = UIKit::label("", 21, Color3B(120, 214, 232));
    _hintLabel->setPosition(Vec2(_center.x, _origin.y + 262.0f));
    _hintLabel->setVisible(false);
    addChild(_hintLabel, 30);

    // 「你已倒下」的红字。压在场地中央偏上，不碰角色框也不碰手牌区 ——
    // 它是一句话，读完就该消失，所以不占常驻位置。
    _downLabel = UIKit::label("", 26, Color3B(236, 96, 90));
    _downLabel->enableOutline(Color4B(10, 6, 8, 235), 3);
    _downLabel->setPosition(Vec2(_center.x, _origin.y + 430.0f));
    _downLabel->setVisible(false);
    addChild(_downLabel, 60);

    _endTurnButton = UIKit::textButton("结束回合", Size(178.0f, 62.0f), [this]() {
        onEndTurn();
    }, UIKit::ButtonStyle::Primary);
    _endTurnButton->setPosition(Vec2(right - 132.0f, _origin.y + kHandY));
    addChild(_endTurnButton, 20);

    _resultLabel = UIKit::label("", 54, Color3B(240, 240, 240));
    _resultLabel->enableOutline(Color4B(6, 9, 12, 245), 4);
    _resultLabel->setPosition(Vec2(_center.x, _origin.y + 320.0f));
    _resultLabel->setVisible(false);
    addChild(_resultLabel, 200);

    _resultSubLabel = UIKit::label("", 22, Color3B(150, 150, 150));
    _resultSubLabel->enableOutline(Color4B(6, 9, 12, 245), 2);
    _resultSubLabel->setPosition(Vec2(_center.x, _origin.y + 264.0f));
    _resultSubLabel->setVisible(false);
    addChild(_resultSubLabel, 200);
}

void BattleScene::buildRelics() {
    if (!RunContext::hasRun()) {
        return;
    }

    const std::vector<std::string>& owned = RunContext::run().relics();
    if (owned.empty()) {
        return;
    }

    // 排在血条下面那片空白里。一件 28×28，横排最多八件 ——
    // 一局最多拿到三件，实际用不到折行，所以先不写折行逻辑。
    const float boxSize = 28.0f;
    const float gap = 6.0f;
    const float x = _origin.x + 60.0f;
    const float y = _origin.y + 478.0f;

    // 说明放在横条右边而不是下面：下面是手牌区，往上挤会把敌人推歪。
    _relicTip = UIKit::label("", 17, Color3B(226, 200, 148));
    _relicTip->setAnchorPoint(Vec2(0.0f, 0.5f));
    _relicTip->setPosition(Vec2(x, y + boxSize * 0.5f));
    addChild(_relicTip, 6);

    Node* bar = RelicBar::create(owned, boxSize, gap,
        [this](const ht::RelicDef* relic) {
            if (_relicTip == nullptr) {
                return;
            }
            if (relic == nullptr) {
                _relicTip->setString("");
                return;
            }
            _relicTip->setString(StringUtils::format(
                "%s　·　%s", relic->name.c_str(), relic->text.c_str()));
        });
    if (bar == nullptr) {
        return;
    }
    bar->setPosition(Vec2(x, y));
    addChild(bar, 5);

    _relicTip->setPosition(Vec2(x + bar->getContentSize().width + 16.0f,
                                y + boxSize * 0.5f));
}

void BattleScene::buildFoes() {
    const std::vector<ht::EnemyState>& foes = _battle->enemies();
    const int count = static_cast<int>(foes.size());
    if (count == 0) {
        return;
    }

    // 敌人整体偏右：左边留给玩家血量和「谁来打」的空白，
    // 视觉上读起来就是「你在这头，它们在那头」。
    const float centerX = _center.x + 170.0f;
    const float startX = centerX - (count - 1) * kFoeSpacing * 0.5f;
    const char* atlasPath = "ui/ethereal-atlas.png";
    auto* atlas = FileUtils::getInstance()->isFileExist(atlasPath)
        ? Director::getInstance()->getTextureCache()->addImage(atlasPath) : nullptr;

    for (int i = 0; i < count; ++i) {
        FoeView view;

        view.root = Node::create();
        view.root->setContentSize(Size(kFoeWidth, kFoeHeight));
        view.root->setAnchorPoint(Vec2(0.5f, 0.5f));
        view.root->setPosition(Vec2(startX + i * kFoeSpacing, _origin.y + kFoeY));
        addChild(view.root, 5);

        view.frame = DrawNode::create();
        view.root->addChild(view.frame, 0);

        if (atlas != nullptr) {
            const Size cell = atlas->getContentSize() * 0.5f;
            const auto& foe = foes[i];
            int tile = foe.guard > 0 ? 1 : 0;
            if (foe.staggerThreshold >= ht::kStaggerBarBoss) {
                tile = 3;
            } else if (foe.staggerThreshold >= ht::kStaggerBarElite) {
                tile = 2;
            }
            view.portrait = Sprite::createWithTexture(atlas,
                Rect(cell.width * (tile % 2), cell.height * (tile / 2), cell.width, cell.height));
            view.portrait->setScale(108.0f / std::max(cell.width, cell.height));
            view.portrait->setPosition(Vec2(kFoeWidth * 0.5f, 174.0f));
            view.root->addChild(view.portrait, 1);
        }

        view.intentLabel = UIKit::label("", 20, Color3B(255, 189, 112));
        view.intentLabel->setPosition(Vec2(kFoeWidth * 0.5f, 236.0f));
        view.root->addChild(view.intentLabel, 2);

        view.nameLabel = UIKit::label("", 21, Theme::kTextPrimary);
        view.nameLabel->setPosition(Vec2(kFoeWidth * 0.5f, 114.0f));
        view.root->addChild(view.nameLabel, 2);

        view.hpLabel = UIKit::label("", 20, Color3B(210, 160, 160));
        view.hpLabel->setPosition(Vec2(kFoeWidth * 0.5f, 89.0f));
        view.root->addChild(view.hpLabel, 2);

        view.stateLabel = UIKit::label("", 18, Color3B(196, 176, 132));
        view.stateLabel->setPosition(Vec2(kFoeWidth * 0.5f, 43.0f));
        view.root->addChild(view.stateLabel, 2);

        view.previewLabel = UIKit::label("", 20, Color3B(238, 120, 120));
        view.previewLabel->setPosition(Vec2(kFoeWidth * 0.5f, 19.0f));
        view.previewLabel->setVisible(false);
        view.root->addChild(view.previewLabel, 3);

        // 挨打时闪白的那一层。铺在最上面，连立绘和文字一起闪 ——
        // 只闪边框的话，三个敌人并排时根本看不出是哪一个挨了打。
        // 用 LayerColor 是因为它认 FadeTo / setOpacity，DrawNode 不认。
        view.flash = LayerColor::create(Color4B(255, 255, 255, 0), kFoeWidth, kFoeHeight);
        view.flash->setVisible(false);
        view.root->addChild(view.flash, 9);

        // 触摸只在「等选目标」时生效，其余时候不接管事件，
        // 免得以后在上面加别的交互时被这层挡住。
        Node* root = view.root;
        auto* listener = EventListenerTouchOneByOne::create();
        listener->setSwallowTouches(true);

        listener->onTouchBegan = [this, i, root](Touch* touch, Event*) {
            if (_pendingCard < 0 || _busy || _ended) {
                return false;
            }
            const std::vector<ht::EnemyState>& foesNow = _battle->enemies();
            if (i >= static_cast<int>(foesNow.size()) || !foesNow[i].alive) {
                return false;
            }
            const Vec2 local = root->convertToNodeSpace(touch->getLocation());
            return Rect(0.0f, 0.0f, kFoeWidth, kFoeHeight).containsPoint(local);
        };
        listener->onTouchEnded = [this, i](Touch*, Event*) {
            onEnemyClicked(i);
        };
        Director::getInstance()->getEventDispatcher()
            ->addEventListenerWithSceneGraphPriority(listener, root);

        _foeViews.push_back(view);
    }
}

void BattleScene::buildPlayer() {
    const Vec2 at(_origin.x + kPlayerCenterX, _origin.y + kFoeY);

    _player.root = Node::create();
    _player.root->setContentSize(Size(kPlayerW, kPlayerH));
    _player.root->setAnchorPoint(Vec2(0.5f, 0.5f));
    _player.root->setPosition(at);
    addChild(_player.root, 5);

    _player.frame = DrawNode::create();
    _player.root->addChild(_player.frame, 0);
    UIKit::drawCutPanel(_player.frame, Vec2::ZERO, Size(kPlayerW, kPlayerH),
                        Color4F(0.075f, 0.098f, 0.115f, 0.97f),
                        kPlayerAccent);

    // 谁在打。联机时是自己的角色，单人时是跑图角色。
    ht::CharacterId ch = ht::CharacterId::None;
    if (_session != nullptr) {
        ch = _session->myCharacter();
    } else if (RunContext::hasRun()) {
        ch = RunContext::run().character();
    }
    const ht::CharacterInfo* info = ht::characterInfo(ch);
    const std::string displayName =
        (info != nullptr) ? std::string(ht::characterName(ch)) : std::string("潜航者");

    // 立绘先找战斗专用的 `<portrait>_battle`，没有再退回选人界面那张。
    // 以后要换战斗立绘，按这个名字把图丢进 res/ 就行，不用动代码。
    if (info != nullptr) {
        std::string file = assetFile(info->portrait + "_battle");
        if (file.empty()) {
            file = assetFile(info->portrait);
        }
        if (!file.empty()) {
            _player.portrait = Sprite::create(file);
            if (_player.portrait != nullptr) {
                const Size tex = _player.portrait->getContentSize();
                if (tex.width > 0.0f && tex.height > 0.0f) {
                    // 等比塞进立绘区，宁可两侧留空也不裁掉脸。
                    _player.portrait->setScale(std::min(kPlayerW / tex.width,
                                                        kPlayerArtH / tex.height));
                }
                _player.portrait->setPosition(
                    Vec2(kPlayerW * 0.5f, kPlayerArtY + kPlayerArtH * 0.5f));
                _player.root->addChild(_player.portrait, 1);
            }
        }
    }

    if (_player.portrait == nullptr) {
        // 占位剪影：一个人形的轮廓，比空白框好读，也不会被误当成「渲染坏了」。
        auto* ghost = DrawNode::create();
        const float midY = kPlayerArtY + kPlayerArtH * 0.46f;
        ghost->drawSolidCircle(Vec2(kPlayerW * 0.5f, midY + 38.0f), 30.0f, 0.0f, 36,
                               Color4F(0.155f, 0.195f, 0.225f, 1.0f));
        ghost->drawSolidRect(Vec2(kPlayerW * 0.5f - 48.0f, midY - 58.0f),
                             Vec2(kPlayerW * 0.5f + 48.0f, midY + 6.0f),
                             Color4F(0.125f, 0.162f, 0.19f, 1.0f));
        _player.root->addChild(ghost, 1);

        auto* tip = UIKit::label("立绘待导入", 15, Color3B(96, 112, 126));
        tip->setPosition(Vec2(kPlayerW * 0.5f, kPlayerArtY + 16.0f));
        _player.root->addChild(tip, 2);
    }

    _player.nameLabel = UIKit::label(displayName, 20, Theme::kTextPrimary);
    _player.nameLabel->setPosition(Vec2(kPlayerW * 0.5f, 21.0f));
    _player.root->addChild(_player.nameLabel, 3);

    // 血条：挂在框的正上方，宽度和框一样。数字压在条中间，
    // 字号压到 16 —— 条本身只有 16 高，再大就出框了。
    _player.bar = DrawNode::create();
    _player.bar->setPosition(Vec2(0.0f, kPlayerH + kPlayerBarGap));
    _player.root->addChild(_player.bar, 4);

    _player.hpText = UIKit::label("", 16, Color3B(238, 242, 248));
    _player.hpText->enableOutline(Color4B(6, 9, 12, 230), 2);
    _player.hpText->setPosition(
        Vec2(kPlayerW * 0.5f, kPlayerH + kPlayerBarGap + kPlayerBarH * 0.5f));
    _player.root->addChild(_player.hpText, 5);

    // 受击泛红的那一层。只覆盖框本身，不盖血条 —— 血条正在掉，
    // 这一瞬间恰恰是最该看清的数字。
    _player.flash = LayerColor::create(Color4B(226, 62, 58, 0), kPlayerW, kPlayerH);
    _player.flash->setVisible(false);
    _player.root->addChild(_player.flash, 6);

    // 倒下之后的暗罩。压在立绘上、名字下面：人还在框里，但整个人已经不亮了。
    // 不盖血条 —— 那根条要一直显示「0 / 80」，那是「我确实倒了」的证据。
    _player.downVeil = LayerColor::create(Color4B(7, 9, 11, 168), kPlayerW, kPlayerH);
    _player.downVeil->setVisible(false);
    _player.root->addChild(_player.downVeil, 2);

    // 暗罩上的两个字。屏幕中央的红字两秒后淡出，这个留着，
    // 免得之后只看得见「血条是空的」而不知道原因是倒了。
    _player.downMark = UIKit::label("已倒下", 24, Color3B(226, 118, 112));
    _player.downMark->enableOutline(Color4B(8, 5, 6, 235), 3);
    _player.downMark->setPosition(Vec2(kPlayerW * 0.5f, kPlayerArtY + kPlayerArtH * 0.42f));
    _player.downMark->setVisible(false);
    _player.root->addChild(_player.downMark, 3);

    refreshPlayerBar();
}

void BattleScene::refreshPlayerBar() {
    if (_player.bar == nullptr) {
        return;
    }
    _player.bar->clear();

    const int hp = _battle->playerHp(_myIndex);
    const int maxHp = _battle->playerMaxHp(_myIndex);
    const float ratio = (maxHp > 0)
        ? std::min(1.0f, std::max(0.0f,
                                  static_cast<float>(hp) / static_cast<float>(maxHp)))
        : 0.0f;

    _player.bar->drawSolidRect(Vec2(0.0f, 0.0f), Vec2(kPlayerW, kPlayerBarH),
                               Color4F(0.05f, 0.06f, 0.07f, 1.0f));

    if (ratio > 0.0f) {
        // 三成以下转红。这不是装饰：扫一眼颜色就知道还撑得住几回合，
        // 比读「23 / 80」快得多。
        const Color4F fill = (ratio <= 0.3f) ? Color4F(0.87f, 0.34f, 0.30f, 1.0f)
                                             : kPlayerAccent;
        _player.bar->drawSolidRect(Vec2(0.0f, 0.0f), Vec2(kPlayerW * ratio, kPlayerBarH), fill);
    }

    _player.bar->drawRect(Vec2(0.0f, 0.0f), Vec2(kPlayerW, kPlayerBarH),
                          Color4F(0.30f, 0.37f, 0.40f, 1.0f));

    if (_player.hpText != nullptr) {
        _player.hpText->setString(StringUtils::format("%d / %d", hp, maxHp));
    }

    // 倒下的人整个框压暗。放在这里而不是死亡那一刻，是因为血条本来每帧都在刷，
    // 「血为 0」和「框变暗」永远同一帧出现，不会有一瞬间条空了人还亮着。
    if (_player.downVeil != nullptr) {
        _player.downVeil->setVisible(hp <= 0);
    }
    if (_player.downMark != nullptr) {
        _player.downMark->setVisible(hp <= 0);
    }
}

void BattleScene::flashPlayer(float delay) {
    if (_player.flash == nullptr) {
        return;
    }
    Node* flash = _player.flash;
    // 只闪一下。原来是一段双峰（亮-灭-亮-灭），本意是「连续两下命中能看出是两下」，
    // 但一次伤害也只闪两下，读起来像系统出了两次事。现在一下伤害一次闪。
    //
    // 仍然先停掉上一段再从头闪：多段伤害是逐段调进来的，停掉保证每段各闪一次，
    // 而不是几段叠成一片常亮。
    flash->stopAllActions();
    flash->setOpacity(0);
    flash->runAction(Sequence::create(
        DelayTime::create(delay),
        Show::create(),
        FadeTo::create(0.06f, 185),
        FadeTo::create(0.18f, 0),
        Hide::create(),
        nullptr));
}

void BattleScene::flashFoe(int index, float delay) {
    if (index < 0 || index >= static_cast<int>(_foeViews.size())) {
        return;
    }
    Node* flash = _foeViews[index].flash;
    if (flash == nullptr) {
        return;
    }
    flash->stopAllActions();
    flash->setOpacity(0);
    flash->runAction(Sequence::create(
        DelayTime::create(delay),
        Show::create(),
        FadeTo::create(0.06f, 200),
        FadeTo::create(0.16f, 0),
        Hide::create(),
        nullptr));
}

Node* BattleScene::createCardNode(const ht::CardDef& card, int index) {
    // 实际费用，不是卡面费用：晦尽每结算一次降 1 费。
    // 「打不打得出来」和「卡面角标写几」必须是同一个数，否则玩家会以为系统扣错了。
    const int cost = _battle->effectiveCost(card, _myIndex);
    const bool affordable = cost <= _battle->energy(_myIndex);

    // 这一轮我已经收手了：牌还在手上（核心层要等双方都收手才弃牌），
    // 但已经打不出去了，所以整张压暗 —— 和「能量不够」看同一种暗法。
    // 两个原因在外观上不必区分：它们都表示「现在点不动」。
    //
    // 倒下也走这条：核心层让 hasEndedTurn() 对死人返回 true，
    // 于是「已收手」和「已倒下」共用一套压暗 + 禁点，不必另开一个状态。
    const bool locked = _battle->hasEndedTurn(_myIndex);

    // 卡面（底盘、品质色带、费用、正文、字母）统一由 CardView 画，
    // 战斗和奖励界面用的是同一份代码，所以调一次配色两边一起变。
    Node* node = CardView::create(card, Size(kCardWidth, kCardHeight),
                                  !affordable || locked, cost);
    node->setAnchorPoint(Vec2(0.5f, 0.5f));

    auto* listener = EventListenerTouchOneByOne::create();
    listener->setSwallowTouches(true);

    listener->onTouchBegan = [this, node, locked](Touch* touch, Event*) {
        if (locked) {
            return false;   // 已结束回合：连按下的抬升都不给，免得看着像「能点但没反应」
        }
        const Vec2 local = node->convertToNodeSpace(touch->getLocation());
        if (!Rect(0.0f, 0.0f, kCardWidth, kCardHeight).containsPoint(local)) {
            return false;
        }
        node->setScale(_handScale * 1.03f);
        return true;
    };
    listener->onTouchEnded = [this, node, index, locked](Touch* touch, Event*) {
        node->setScale(_handScale);
        if (locked) {
            return;
        }
        const Vec2 local = node->convertToNodeSpace(touch->getLocation());
        if (Rect(0.0f, 0.0f, kCardWidth, kCardHeight).containsPoint(local)) {
            onCardClicked(index);
        }
        // 结算中的卡正在做「往上飘」的补间，这时候重置它的位置会打架，
        // 所以只在没结算的时候把视觉拉回正确状态。
        if (!_busy) {
            applyTargetingVisuals();
        }
    };
    listener->onTouchCancelled = [this](Touch*, Event*) {
        applyTargetingVisuals();
    };

    Director::getInstance()->getEventDispatcher()
        ->addEventListenerWithSceneGraphPriority(listener, node);

    return node;
}

void BattleScene::rebuildHand() {
    for (Node* node : _cardNodes) {
        node->removeFromParent();
    }
    _cardNodes.clear();
    _pendingCard = -1;

    const std::vector<ht::CardDef>& hand = _battle->hand(_myIndex);
    for (int i = 0; i < static_cast<int>(hand.size()); ++i) {
        Node* node = createCardNode(hand[i], i);
        addChild(node, 10);
        _cardNodes.push_back(node);
    }

    layoutHand();
}

void BattleScene::layoutHand() {
    const int count = static_cast<int>(_cardNodes.size());
    if (count == 0) {
        return;
    }

    const float left = _origin.x + 44.0f;
    const float right = _origin.x + _visible.width - 258.0f;
    const float needed = kCardWidth + (count - 1) * kCardSpacing;
    _handScale = std::min(1.0f, (right - left) / needed);
    const float spacing = kCardSpacing * _handScale;
    const float startX = (left + right - (count - 1) * spacing) * 0.5f;

    for (int i = 0; i < count; ++i) {
        _cardNodes[i]->setPosition(Vec2(startX + i * spacing, _origin.y + kHandY));
    }

    applyTargetingVisuals();
}

void BattleScene::applyTargetingVisuals() {
    for (int i = 0; i < static_cast<int>(_cardNodes.size()); ++i) {
        Node* node = _cardNodes[i];
        const bool picked = (i == _pendingCard);
        node->setPositionY(_origin.y + kHandY + (picked ? 34.0f : 0.0f));
        node->setScale(_handScale * (picked ? 1.06f : 1.0f));
        node->setLocalZOrder(picked ? 12 : 10);
    }
}

void BattleScene::refreshStatus() {
    refreshPlayerBar();
    _blockLabel->setString(StringUtils::format("护盾 %d", _battle->playerBlock(_myIndex)));
    _energyLabel->setString(StringUtils::format("能量 %d / %d",
                                                _battle->energy(_myIndex),
                                                _battle->energyPerTurn(_myIndex)));
    _pileLabel->setString(StringUtils::format("牌库 %d    弃牌 %d",
                                              _battle->drawPileSize(_myIndex),
                                              _battle->discardPileSize(_myIndex)));
    // 自己倒下之后「你的回合 / 等待队友」这两个词都不再成立，改写成「已倒下」：
    // 界面必须说清「你现在只能看」，而不是让玩家对着灰掉的手牌猜。
    const bool down = (_battle->playerHp(_myIndex) <= 0);
    if (_session != nullptr) {
        // 联机里另一边是队友。isMyTurn() 在这套「同时出牌」的模型里读作
        // 「我这一轮还没收手」——已收手就是站在这里等队友打完。
        const char* state = down ? "已倒下" : _session->actionPending() ? "等待确认"
                                 : (_session->isMyTurn() ? "你的回合" : "等待队友");
        _turnLabel->setString(StringUtils::format("第 %d 回合　·　%s", _battle->turn(), state));
    } else if (down) {
        _turnLabel->setString(StringUtils::format("第 %d 回合　·　已倒下", _battle->turn()));
    } else {
        _turnLabel->setString(StringUtils::format("第 %d 回合", _battle->turn()));
    }

    // 结束回合按钮跟着手牌一起变灰：点了之后它自己变成「等待队友…」，
    // 玩家才不会一直按一个已经没用的键。倒下则连按都按不动。
    if (_endTurnButton != nullptr) {
        if (down) {
            UIKit::setButtonText(_endTurnButton, "已倒下");
            UIKit::setButtonEnabled(_endTurnButton, false);
        } else {
            const bool pending = _session && _session->actionPending();
            const bool waiting = (_session != nullptr) && !_battle->over() &&
                                 _battle->hasEndedTurn(_myIndex);
            UIKit::setButtonEnabled(_endTurnButton, !waiting && !pending);
            UIKit::setButtonText(_endTurnButton, pending ? "等待确认…" : waiting ? "等待队友…" : "结束回合");
        }
    }

    // 云霓孤光的层数。0 层（没这件音擎，或者还没打过连击牌）时整行不出现 ——
    // 一片「连击 +0」只会让人以为机制在跑但没生效。
    const int ramp = _battle->comboRamp(_myIndex);
    if (_comboLabel != nullptr) {
        _comboLabel->setVisible(ramp > 0);
        if (ramp > 0) {
            _comboLabel->setString(StringUtils::format("连击每段 +%d", ramp));
        }
    }

    // 本场结算次数。它是挽昼的第二条资源条 —— 永昼之炬的伤害、长暗终焉的护盾、
    // 晦尽的费用全挂在它上面，而它不在任何一根条上。
    // 不写出来的话，玩家只能靠伤害数字反推自己收了几口，那是猜谜。
    // 0 次时整行不出现，理由和上面那行一样。
    const int bursts = _battle->emberBursts(_myIndex);
    if (_emberLabel != nullptr) {
        _emberLabel->setVisible(bursts > 0);
        if (bursts > 0) {
            _emberLabel->setString(StringUtils::format("烬痕结算 ×%d", bursts));
        }
    }

    // 联机时显示队友状态（血/护盾/能量），单机保持隐藏。
    if (_session != nullptr && _allyLabel != nullptr) {
        const int ally = 1 - _myIndex;
        const int allyHp = _battle->playerHp(ally);
        if (allyHp <= 0) {
            // 队友倒了就别再报护盾和能量：那两个数字对他已经没有意义，
            // 继续显示反而会让人以为他还能出牌。
            _allyLabel->setString(StringUtils::format("队友　HP 0 / %d　·　已倒下",
                                                      _battle->playerMaxHp(ally)));
        } else {
            _allyLabel->setString(StringUtils::format(
                "队友　HP %d / %d　　护盾 %d　　能量 %d",
                allyHp, _battle->playerMaxHp(ally),
                _battle->playerBlock(ally), _battle->energy(ally)));
        }
        _allyLabel->setVisible(true);
    }
}

void BattleScene::drawFoeFrame(FoeView& view, const ht::EnemyState& foe, bool targetable) {
    view.frame->clear();

    Color4F fill = foe.alive ? kFoeFillAlive : kFoeFillDead;
    Color4F border = foe.alive ? kFoeBorderAlive : kFoeBorderDead;
    if (foe.alive && targetable) {
        border = kFoeBorderTarget;
    } else if (foe.alive && foe.isStunned()) {
        border = kFoeBorderStun;
    }

    UIKit::drawCutPanel(view.frame, Vec2::ZERO, Size(kFoeWidth, kFoeHeight), fill, border);
    if (foe.alive) {
        UIKit::drawCutPanel(view.frame, Vec2(25.0f, 221.0f), Size(kFoeWidth - 50.0f, 30.0f),
                            Color4F(0.05f, 0.07f, 0.083f, 0.97f), border, 8.0f);
    }

    // HP 条：宽度固定，长度按比例，永远在同一位置，方便一眼扫过三个敌人比较。
    const float barL = 18.0f;
    const float barR = kFoeWidth - 18.0f;
    const float barB = 67.0f;
    const float barT = 77.0f;

    view.frame->drawSolidRect(Vec2(barL, barB), Vec2(barR, barT),
                              Color4F(0.05f, 0.05f, 0.06f, 1.0f));

    if (foe.maxHp > 0 && foe.hp > 0) {
        const float ratio = static_cast<float>(foe.hp) / static_cast<float>(foe.maxHp);
        view.frame->drawSolidRect(Vec2(barL, barB),
                                  Vec2(barL + (barR - barL) * ratio, barT),
                                  Color4F(0.74f, 0.26f, 0.28f, 1.0f));
    }

    // 第二条资源条：紧贴 HP 条下方，故意做细一半 —— 它是「积蓄」不是「生命」，
    // 两条一样粗的话，打失衡流的人会一直以为敌人在掉血。
    //
    // 画哪一条由本场流派决定。一个角色只有一套玩法，同时挂两条只会让人读不懂：
    // 烬痕流里那条失衡条永远是空的，玩家会以为自己的牌没生效。
    //
    // 连击流派连底槽都不画。它的段数是玩家侧的即时结算，不在敌人身上累积任何东西；
    // 留一条永远空的凹槽比不画更糟 —— 玩家会一直盯着它等它动，以为是没做完。
    const float stB = 56.0f;
    const float stT = 62.0f;
    const bool showResourceBar = (_battle->focus(_myIndex) != ht::Keyword::Combo);
    if (showResourceBar) {
        view.frame->drawSolidRect(Vec2(barL, stB), Vec2(barR, stT),
                                  Color4F(0.05f, 0.05f, 0.06f, 1.0f));
    }

    if (showResourceBar && foe.alive && _battle->focus(_myIndex) == ht::Keyword::Ember) {
        // 烬痕条的满刻度取「血量上限」，不再是某个独立的阈值 ——
        // 这样它和上面那条血条等长，于是多了一个免费读法：
        // 烬痕条一旦长过剩余血量，这一发就能收割。不用读数字，比长度就行。
        if (foe.ember > 0 && foe.maxHp > 0) {
            float ratio = static_cast<float>(foe.ember) / static_cast<float>(foe.maxHp);
            ratio = std::min(1.0f, std::max(0.0f, ratio));
            const Color4F emberColor = ht::emberIsLethal(foe.ember, foe.hp)
                ? Color4F(0.98f, 0.78f, 0.36f, 1.0f)    // 够斩杀：金
                : Color4F(0.84f, 0.40f, 0.22f, 1.0f);   // 还在攒：暗橙
            view.frame->drawSolidRect(Vec2(barL, stB),
                                      Vec2(barL + (barR - barL) * ratio, stT),
                                      emberColor);
        }
    } else if (showResourceBar && foe.alive) {
        if (foe.isStunned()) {
            // 倒地时条是满的（累积停在满格，没有结算掉），画满就是它的真实读数。
            view.frame->drawSolidRect(Vec2(barL, stB), Vec2(barR, stT), kFoeBorderStun);
        } else if (foe.stagger > 0 && foe.staggerThreshold > 0) {
            float ratio = static_cast<float>(foe.stagger) / static_cast<float>(foe.staggerThreshold);
            ratio = std::min(1.0f, std::max(0.0f, ratio));
            view.frame->drawSolidRect(Vec2(barL, stB),
                                      Vec2(barL + (barR - barL) * ratio, stT),
                                      Color4F(0.89f, 0.76f, 0.42f, 1.0f));
        }
    }

    if (!foe.alive) {
        view.frame->drawLine(Vec2(barL, barB), Vec2(barR, barT),
                             Color4F(0.28f, 0.24f, 0.26f, 1.0f));
        view.frame->drawLine(Vec2(barL, barT), Vec2(barR, barB),
                             Color4F(0.28f, 0.24f, 0.26f, 1.0f));
    }
}

void BattleScene::refreshFoes() {
    const std::vector<ht::EnemyState>& foes = _battle->enemies();
    const bool targeting = (_pendingCard >= 0);

    for (int i = 0; i < static_cast<int>(_foeViews.size()) && i < static_cast<int>(foes.size()); ++i) {
        FoeView& view = _foeViews[i];
        const ht::EnemyState& foe = foes[i];

        view.nameLabel->setString(foe.name);
        view.hpLabel->setString(StringUtils::format("%d / %d", foe.hp, foe.maxHp));
        view.intentLabel->setString(ht::intentText(foe));
        const Color3B intentColor = (foe.intent.kind == ht::Intent::Kind::Defend)
            ? Color3B(135, 220, 235) : Color3B(255, 191, 117);
        view.intentLabel->setColor(foe.isStunned() ? Color3B(193, 170, 247) : intentColor);
        if (view.portrait != nullptr) {
            view.portrait->setOpacity(foe.alive ? 255 : 55);
        }

        std::string state;
        if (foe.block > 0) {
            state += StringUtils::format("盾 %d", foe.block);
        }
        // 状态行跟着流派走：烬痕流不报失衡（那条根本没画），
        // 只报攒了多少、以及现在这一发够不够收割。
        if (_battle->focus(_myIndex) == ht::Keyword::Ember) {
            if (foe.ember > 0) {
                if (!state.empty()) {
                    state += "  ";
                }
                state += StringUtils::format("烬痕 %d", foe.ember);
                if (ht::emberIsLethal(foe.ember, foe.hp)) {
                    state += "  可斩杀";
                }
            }
        } else if (foe.isStunned()) {
            // 倒地期间只写「易伤」两个字，不写 +50%。
            //
            // 那个数字属于「流派怎么玩」，已经在选人界面的失衡说明里讲过一次了；
            // 战斗里每次倒地都重念一遍，只会挤掉血条下面这行真正在看的东西
            // （还差多少条、盾多少）。这里只需要一个标记：现在打它更疼。
            // 不加「倒地」—— 头顶那行已经写着「无法行动」了。
            if (!state.empty()) {
                state += "  ";
            }
            state += "易伤";
        } else if (_battle->focus(_myIndex) != ht::Keyword::Combo && foe.staggerThreshold > 0) {
            // 空条也报数。只写「失衡 11/40」等于把分母藏到第一次推条为止，
            // 而这张牌组全部的意义就是「几回合能把它打趴」—— 开场不知道总量，
            // 手里一把失衡牌也没法估这一回合够不够，看起来就像条没接上。
            if (!state.empty()) {
                state += "  ";
            }
            state += StringUtils::format("失衡 %d/%d", foe.stagger, foe.staggerThreshold);
        }
        view.stateLabel->setString(state);

        const GLubyte alpha = foe.alive ? 255 : 80;
        view.nameLabel->setOpacity(alpha);
        view.hpLabel->setOpacity(alpha);
        view.stateLabel->setOpacity(alpha);
        view.intentLabel->setOpacity(foe.alive ? 255 : 0);

        drawFoeFrame(view, foe, targeting && foe.alive);

        // 选目标时在每只敌人身上标出「打它会掉多少血」。
        // 盾抵掉的伤害直接算进去 —— 不这么做，玩家会以为打了 6 实际 0。
        if (targeting && foe.alive && _pendingCard < static_cast<int>(_battle->hand(_myIndex).size())) {
            const ht::CardDef& card = _battle->hand(_myIndex)[_pendingCard];
            std::string preview;
            Color3B color(238, 120, 120);

            // 条件按「牌打出去之前」的状态判 —— 和结算里的快照同一套规则。
            // 不同步的话会出现「预览说追加一刀、打出去却没追加」这种最难解释的错。
            // 所以这里不手拼 CondState，直接问 Battle 要一份 —— 加新条件时
            // 只有 Battle::condAt 需要跟着改。
            const ht::CondState condState = _battle->condAt(i);

            // 一张牌可能有多段伤害（连击），也可能带「若失衡再加一刀」这种条件段。
            // 所以要把所有 Damage 效果都算进来，不能只取第一条 —— 取第一条的话，
            // 「10 伤 + 失衡追加 6」会预览成 15，真正打出去却是 24。
            const int paid = (card.cost == ht::kCostX) ? _battle->energy(_myIndex)
                                                       : _battle->effectiveCost(card, _myIndex);
            const bool emberSource = (card.keyword == ht::Keyword::Ember);
            bool anyDamage = false;
            int shield = foe.block;
            int total = 0;
            int emberGain = 0;

            for (const ht::Effect& e : card.effects) {
                // 「按牌数算伤害」也是一种伤害段，只是数值到出牌时才定 ——
                // 漏掉它的话，迎宾踏垫悬停时永远是「↓ 0」。
                const bool byStaggerCount =
                    (e.kind == ht::EffectKind::DamagePerStaggerCardPlayed);
                // 永昼之炬同理：8 点只是底，真正的数字要加上本场结算次数。
                // 少了这一条分支，这张牌悬停时会报「↓ 8」而实际打 18。
                const bool byEmberBurst =
                    (e.kind == ht::EffectKind::DamagePerEmberBurst);
                if (e.kind != ht::EffectKind::Damage && !byStaggerCount && !byEmberBurst) {
                    continue;
                }
                anyDamage = true;
                if (!ht::isConditionMet(e.cond, condState)) {
                    continue;   // 条件不成立的那一段本来就不打
                }

                int hits = ht::effectHits(e, paid);
                if (hits > 0 && card.keyword == ht::Keyword::Combo) {
                    // 本场连击被改过，预览就要按改后的段数算 ——
                    // 否则玩家看到「×2」打出去却「×3」，会以为机制坏了。
                    hits = ht::comboHitsWithMod(hits, _battle->keywordMod(ht::Keyword::Combo, _myIndex));
                }

                // 逐段扣盾：第一段可能被盾吃掉一部分，之后每段全额。
                // 增伤也算在里面（倒地时每段都乘 1.5），走的是和结算同一个函数。
                int rawPerHit = e.amount;
                if (byStaggerCount) {
                    rawPerHit = _battle->staggerCardsPlayed(_myIndex) * e.amount;
                } else if (byEmberBurst) {
                    rawPerHit = e.amount + e.amount2 * _battle->emberBursts(_myIndex);
                }
                const int per = _battle->outgoingDamage(rawPerHit, condState.targetStunned,
                                                        card.keyword == ht::Keyword::Combo, _myIndex);
                for (int h = 0; h < hits; ++h) {
                    const int absorbed = std::min(shield, per);
                    shield -= absorbed;
                    const int dealt = per - absorbed;
                    total += dealt;
                    // 烬痕按「真正掉的血」累计，和结算走同一个函数。
                    // 不在预览里显示它，玩家就不知道多打一刀能多留多少痕。
                    emberGain += ht::emberGainFromDamage(dealt);
                }
            }

            const ht::Effect* stagger = ht::effectOf(card, ht::EffectKind::Stagger);
            const ht::Effect* staggerPct = ht::effectOf(card, ht::EffectKind::StaggerPct);
            const ht::Effect* force = ht::effectOf(card, ht::EffectKind::ForceStagger);
            const ht::Effect* extend = ht::effectOf(card, ht::EffectKind::ExtendStagger);
            const ht::Effect* burst = ht::effectOf(card, ht::EffectKind::EmberBurst);
            // 按目标失衡值给盾（连环呼叫）。它没有伤害，所以走下面那条独立分支，
            // 不在 anyDamage 里 —— 否则这张牌悬停时只会显示「↓ 0」。
            const ht::Effect* blockFromStagger =
                ht::effectOf(card, ht::EffectKind::BlockFromTargetStagger);
            // —— 挽昼那三张会「报数」的牌 ——
            // 曦生（翻倍）、无畏驰援（点火）、长暗终焉（按结算次数长盾）。
            // 这三张都可能在结算前就有确定的读数，不报的话悬停一片空白。
            const ht::Effect* doubleEmber = ht::effectOf(card, ht::EffectKind::DoubleEmber);
            const ht::Effect* addEmber = ht::effectOf(card, ht::EffectKind::AddEmber);
            const ht::Effect* blockByBurst =
                ht::effectOf(card, ht::EffectKind::BlockPerEmberBurst);

            if (burst != nullptr) {
                // 烬爆牌的主要价值是结算，不是那点普通伤害 —— 所以它优先显示。
                // 显示的是「按当前烬痕能打出多少真伤」，玩家据此决定要不要现在收。
                //
                // 账本读到多少就是多少：带结算的牌自己都不带烬痕关键字，
                // 它们的那一刀只掉血、不留痕，所以不需要把这一刀再叠进账里。
                // （筑万众之梦的 5 点、此愿的 30 点都是纯伤害 —— 先打后收还是
                //   先收后打，结算的基数都等于出牌前那一刻的烬痕。）
                const int times = (burst->amount > 0) ? burst->amount : 1;
                // 曦生的升级形态是「翻倍之后结算」—— 银行里存的是翻倍后的数，
                // 只按现有烬痕预览的话，那一发会少报一半。
                int bank = foe.ember;
                if (doubleEmber != nullptr) {
                    bank = std::min(foe.maxHp, bank * 2);
                }
                if (bank <= 0) {
                    preview = anyDamage ? StringUtils::format("↓ %d 无烬痕", total)
                                        : std::string("无烬痕");
                    color = Color3B(126, 136, 148);
                } else {
                    const int raw = bank * times;
                    // 有刀的牌两个数都要报：只报结算的话，15 点普通伤害是隐形的。
                    preview = anyDamage
                        ? StringUtils::format("↓ %d + 真伤 %d", total, raw)
                        : StringUtils::format("真伤 ↓ %d", raw);
                    // 「结算两次」写成字，不写成 ×2 —— 它和「每段多少 × 段数」
                    // 长得一模一样，而这里的数字已经是总数了。
                    if (times > 1) {
                        preview += "（两次）";
                    }
                    // 够打死就换成金色：这是玩家真正在等的那个瞬间。
                    // 判的是扣完这一刀之后的血量 —— 先砍后烧，刀也能补最后一格。
                    const int hpAfter = foe.hp - total;
                    const bool lethal = (hpAfter <= 0) || ht::emberIsLethal(raw, hpAfter);
                    color = lethal ? Color3B(250, 206, 116) : Color3B(226, 138, 86);
                }
            } else if (anyDamage) {
                // 只报这一下总共扣多少血，不报「打了几段」。
                //
                // 以前写成「↓ 15 ×3」，本意是「每段多少 × 段数」，但读起来太像
                // 15 乘 3 = 45 —— 连击流恰恰是玩家最会去算「一刀到底多少」的流派，
                // 挂在伤害数字旁边的乘号只会让人怀疑自己算错。段数交给飘字去演，
                // 那个数字唯一的职责是「点下去会掉多少」。
                preview = StringUtils::format("↓ %d", total);
                // 这一击能留下多少烬痕，直接跟在伤害后面 ——
                // 烬痕流派的核心判断就是「这一刀值不值得打」，两个数要一起看到。
                if (emberSource && emberGain > 0) {
                    preview += StringUtils::format(" 烬+%d", emberGain);
                }
                // 伤害牌顺手推条时也要报推多少 —— 琉音整套牌都是「打一点、推一点」，
                // 只报伤害的话，玩家看不出这一下到底能不能把条推满。
                // 比例推条按目标自己的条长算，所以必须在这里、对着当前目标求值。
                //
                // 目标已经倒地时不报这一截：倒地期间条是满的，推条会被结算直接挡掉。
                // 报出来就是一个「推5」打出去一点没动，玩家只会以为机制坏了。
                if (!condState.targetStunned) {
                    if (const ht::Effect* pushPct =
                            ht::effectOf(card, ht::EffectKind::StaggerPct)) {
                        preview += StringUtils::format(
                            " 推%d",
                            ht::staggerPctAmount(foe.staggerThreshold, pushPct->amount));
                    } else if (const ht::Effect* push =
                                   ht::effectOf(card, ht::EffectKind::Stagger)) {
                        int amount = push->amount;
                        if (card.keyword == ht::Keyword::Stagger) {
                            amount = ht::staggerAmountWithMod(
                                amount, _battle->keywordMod(ht::Keyword::Stagger, _myIndex));
                        }
                        if (amount > 0) {
                            preview += StringUtils::format(" 推%d", amount);
                        }
                    }
                }
                if (total == 0) {
                    color = Color3B(126, 136, 148);
                }
            } else if (force != nullptr) {
                preview = "强制失衡";
                color = Color3B(226, 196, 120);
            } else if (blockFromStagger != nullptr) {
                // 报「这一下能拿到多少盾」，而不是卡面那句「= 目标失衡值」——
                // 玩家要判断的是「这 3 费换来的盾够不够挡住这一回合」。
                preview = StringUtils::format("盾 %d", foe.stagger);
                color = (foe.stagger > 0) ? Color3B(150, 200, 240)
                                          : Color3B(126, 136, 148);
            } else if (doubleEmber != nullptr) {
                // 曦生：报「翻倍之后是多少」，玩家据此判断现在翻值不值。
                // 空手翻倍是 0 → 0，灰着写出来，比什么都不显示诚实。
                const int after = (foe.ember > 0)
                    ? std::min(foe.maxHp, foe.ember * 2) : 0;
                preview = StringUtils::format("烬痕 %d → %d", foe.ember, after);
                color = (after > 0) ? Color3B(226, 138, 86) : Color3B(126, 136, 148);
            } else if (addEmber != nullptr) {
                // 无畏驰援：0 费点火器。两个数一起报 —— 它同时给盾和烬痕，
                // 只报其中一个，玩家会以为那 4 点盾是白来的或者干脆没给。
                const ht::Effect* own = ht::effectOf(card, ht::EffectKind::Block);
                preview = StringUtils::format("盾 %d 烬+%d",
                                              own != nullptr ? own->amount : 0,
                                              addEmber->amount);
                color = Color3B(226, 168, 120);
            } else if (blockByBurst != nullptr) {
                // 长暗终焉：护盾随本场结算次数长。报的是「现在打出去能拿到多少」，
                // 不是卡面那行「护盾 4」—— 后者已经写在卡面上了。
                preview = StringUtils::format(
                    "盾 %d", blockByBurst->amount + blockByBurst->amount2 * _battle->emberBursts(_myIndex));
                color = Color3B(150, 200, 240);
            } else if (extend != nullptr) {
                if (condState.targetStunned) {
                    const int extra = (extend->amount > 0) ? extend->amount : 1;
                    preview = StringUtils::format("倒地 +%d", extra);
                    color = Color3B(196, 150, 230);
                } else {
                    preview = "未失衡";
                    color = Color3B(126, 136, 148);
                }
            } else if (stagger != nullptr || staggerPct != nullptr) {
                // 纯推条的牌（失衡·试作、拒绝通话、布）。目标倒地时条已经是满的，
                // 推不进去 —— 灰着写「已满」，比写一个不会兑现的「+10」诚实。
                if (condState.targetStunned) {
                    preview = "失衡已满";
                    color = Color3B(126, 136, 148);
                } else {
                    int amount = 0;
                    if (stagger != nullptr) {
                        amount = stagger->amount;
                        if (card.keyword == ht::Keyword::Stagger) {
                            amount = ht::staggerAmountWithMod(
                                amount, _battle->keywordMod(ht::Keyword::Stagger, _myIndex));
                        }
                    } else {
                        amount = ht::staggerPctAmount(foe.staggerThreshold,
                                                      staggerPct->amount);
                    }
                    preview = StringUtils::format("失衡 +%d", amount);
                    color = Color3B(226, 196, 120);
                }
            }

            view.previewLabel->setString(preview);
            view.previewLabel->setColor(color);
            view.previewLabel->setVisible(!preview.empty());
        } else {
            view.previewLabel->setVisible(false);
        }
    }
}

void BattleScene::onCardClicked(int index) {
    if (_session != nullptr && !_session->isMyTurn()) {
        return;
    }
    if (_busy || _ended || _battle->over()) {
        return;
    }
    if (index < 0 || index >= static_cast<int>(_battle->hand(_myIndex).size())) {
        return;
    }

    const ht::CardDef& card = _battle->hand(_myIndex)[index];
    if (_battle->effectiveCost(card, _myIndex) > _battle->energy(_myIndex)) {
        return;
    }

    // 手里已经捏着一张在等目标，又点了另一张：先放弃旧的，再处理新的。
    // 不这么做的话，会出现「一张举着、另一张已经打出去」的错位状态。
    if (_pendingCard >= 0 && _pendingCard != index) {
        _pendingCard = -1;
    }

    if (ht::needsTarget(card)) {
        // 再点一次同一张 = 取消。没有比这更直觉的退出了。
        if (_pendingCard == index) {
            cancelTargeting();
            return;
        }

        _pendingCard = index;
        applyTargetingVisuals();
        refreshFoes();
        _hintLabel->setString("选择目标　·　再点一次卡片取消");
        _hintLabel->setVisible(true);
        return;
    }

    resolveCard(index, -1);
}

void BattleScene::onEnemyClicked(int index) {
    if (_session != nullptr && !_session->isMyTurn()) {
        return;
    }
    if (_pendingCard < 0 || _busy || _ended) {
        return;
    }
    resolveCard(_pendingCard, index);
}

void BattleScene::cancelTargeting() {
    _pendingCard = -1;
    applyTargetingVisuals();
    refreshFoes();
    _hintLabel->setVisible(false);
}

void BattleScene::resolveCard(int handIndex, int target) {
    // 先记住打的是哪张牌：出牌后手牌立即变化，之后再读就张冠李戴了。
    std::string playedId;
    ht::Keyword playedKeyword = ht::Keyword::None;
    if (handIndex >= 0 && handIndex < static_cast<int>(_battle->hand(_myIndex).size())) {
        playedId = _battle->hand(_myIndex)[handIndex].id;
        playedKeyword = _battle->hand(_myIndex)[handIndex].keyword;
    }

    if (_session != nullptr) {
        // 联机：动作由会话结算并转发给对端；不在自己回合则静默忽略。
        if (!_session->isMyTurn()) {
            return;
        }
        if (!_session->playCard(handIndex, target)) {
            AudioManager::playError();
            cancelTargeting();
            return;
        }
        if (_session->actionPending()) {
            _submittedIndex = handIndex;
            _submittedId = playedId;
            _submittedKeyword = playedKeyword;
            cancelTargeting();
            refreshStatus();
            return;
        }
    } else if (!_battle->playCard(handIndex, target)) {
        AudioManager::playError();
        return;
    }

    presentCard(handIndex, playedId, playedKeyword);
}

void BattleScene::presentCard(int handIndex, const std::string& playedId,
                              ht::Keyword playedKeyword) {
    // 出牌音效：三种流派各有专属音，基础牌用通用出牌音。
    // 「拨打用户即刻停机」是琉音的招牌终结牌，单独配一个挂断音。
    if (playedKeyword == ht::Keyword::Combo) {
        AudioManager::playYeCombo();
    } else if (playedKeyword == ht::Keyword::Ember) {
        AudioManager::playWanEmber();
    } else if (playedKeyword == ht::Keyword::Stagger) {
        if (playedId == "liu_hangup") {
            AudioManager::playLiuHangup();
        } else {
            AudioManager::playLiuDial();
        }
    } else {
        AudioManager::playCard();
    }

    // 打出去的那张牌往上飘一点再消失，比「原地蒸发」好读。
    if (handIndex >= 0 && handIndex < static_cast<int>(_cardNodes.size())) {
        Node* played = _cardNodes[handIndex];
        played->runAction(Spawn::create(MoveBy::create(0.18f, Vec2(0.0f, 46.0f)),
                                        ScaleTo::create(0.18f, 0.94f),
                                        nullptr));
    }

    _pendingCard = -1;
    _hintLabel->setVisible(false);

    _busy = true;
    playEvents();
    refreshStatus();
    refreshFoes();

    // 这里故意不调 applyTargetingVisuals()：那张刚打出去的牌正在做上飘补间，
    // 这时候把它的坐标重置回手牌位置，动画会被硬拽回去再飞一次。

    // 等一帧再重建手牌：避免在触摸回调里删掉正在派发事件的节点。
    runAction(Sequence::create(
        DelayTime::create(0.18f),
        CallFunc::create([this]() {
            rebuildHand();
            _busy = false;
            finishBattle();
        }),
        nullptr));
}

void BattleScene::onEndTurn() {
    if (_session != nullptr && !_session->isMyTurn()) {
        return;
    }
    if (_busy || _ended || _battle->over()) {
        return;
    }

    // 手里还捏着一张待选目标的卡就点结束回合：先取消选择，这一下不算结束。
    // 否则玩家会莫名丢掉一整个回合。
    if (_pendingCard >= 0) {
        cancelTargeting();
        return;
    }

    _busy = true;

    // 结算放进延迟里：先在原地停半拍（读作「敌人在动」），
    // 再一次性把结果铺出来。这样回合数、血量、场上状态永远同步，
    // 不会出现「回合变成 3 了但敌人还没打」这种前后矛盾的画面。
    runAction(Sequence::create(
        DelayTime::create(0.40f),
        CallFunc::create([this]() {
            // 记住结算前的回合数：只有「这一下把所有人都收手了」才会推进回合、
            // 敌人才真的动。双人时我先收手、队友还在打，这一下只该有弃牌声。
            const int turnBefore = _battle->turn();
            if (_session != nullptr) {
                if (_ended || !_session->endTurn() || _session->actionPending()) {
                    _busy = false;
                    refreshStatus();
                    return;
                }
            } else {
                _battle->endTurn();
            }
            AudioManager::playCardDiscard();
            if (_battle->turn() != turnBefore) {
                AudioManager::playEnemy();
            }
            playEvents();
            refreshStatus();
            refreshFoes();
            rebuildHand();
            _busy = false;
            finishBattle();
        }),
        nullptr));
}

void BattleScene::onRetreatClicked() {
    // _busy 期间（正在播敌人回合）不许走，否则撤离和结算会抢同一个状态。
    if (_ended || _busy) {
        return;
    }

    if (!_confirmingRetreat) {
        _confirmingRetreat = true;
        UIKit::setButtonText(_retreatButton, "确认撤离");
        scheduleOnce([this](float) {
            _confirmingRetreat = false;
            UIKit::setButtonText(_retreatButton, "撤离");
        }, 3.0f, "retreat-reset");
        return;
    }

    if (_session != nullptr) {
        // 联机：撤离即离开对局，回主菜单（不碰跑图存档）。对端会看到「连接中断」。
        CoopContext::shutdown();
        Director::getInstance()->replaceScene(StartScene::createScene());
        return;
    }

    _busy = true;

    // 撤离保留当前血量，但本节点不算通过 —— 下次进来要重新打。
    //
    // 游标必须一起退回路口（abandonNode）：只写血量的话，_at 会停在
    // 「正在打这一关」上被存档带走，回到地图后 nextOptions() 只返回它自己，
    // 而 enterNode() 又因为「已经在一关里」拒绝重新进入 ——
    // 那关在图上还亮着，点了却报「这一关现在进不去」。
    ht::RunState& run = RunContext::run();
    run.writeBackHp(_battle->playerHp(_myIndex));
    run.abandonNode();
    RunContext::saveRun();
    Director::getInstance()->replaceScene(StartScene::createScene());
}

void BattleScene::playEvents() {
    int playerSlot = 0;
    int allySlot = 0;
    std::vector<int> foeSlot(_foeViews.size(), 0);

    // 同一目标连着飘的几个数字之间的间隔。0.06 秒足够把「连击 3」读成三下，
    // 又不会让回合推进看着像卡住；段数最多 5，全打完也才 0.24 秒。
    const float kFloatStep = 0.06f;

    for (const ht::GameEvent& ev : _battle->events()) {
        Vec2 pos;
        int* slot = nullptr;
        bool onPlayer = false;
        bool isAlly = false;

        if (ev.target == ht::kPlayerTarget) {
            // 玩家这一列排在遗物栏下面、和血量/能量同一条左边线上。
            // 原来贴着 y+430 起飘，两段一叠就顶进能量行，把「能量 4/3」盖住 ——
            // 那行恰恰是玩家最需要随时读的，所以整列往下挪到空白里。
            // 起点压到 +320：飘字会往上走 52，正好停在「连击 3」那行下面，
            // 再高一点就会和后者的字压在一起。
            //
            // 联机时队友的飘字归到右侧一列，避免和我的叠在一起分不清谁挨的打。
            isAlly = (_session != nullptr && ev.player != _myIndex);
            if (isAlly) {
                pos.set(_origin.x + _visible.width - 62.0f, _origin.y + 320.0f);
                slot = &allySlot;
            } else {
                pos.set(_origin.x + 62.0f, _origin.y + 320.0f);
                slot = &playerSlot;
            }
            onPlayer = true;
        } else if (ev.target >= 0 && ev.target < static_cast<int>(_foeViews.size())) {
            pos = _foeViews[ev.target].root->getPosition() + Vec2(0.0f, 66.0f);
            slot = &foeSlot[ev.target];
        } else {
            continue;
        }

        // 敌人那侧往上叠（离血条越远越新），玩家那侧往下叠 ——
        // 玩家的上方就是遗物栏和能量行，往上叠迟早会撞上去；往下是空的。
        const float stepY = onPlayer ? -26.0f : 26.0f;
        const Vec2 at = pos + Vec2(0.0f, static_cast<float>(*slot) * stepY);

        // 一格 = 一个飘字。位移和延迟都用这个序号，所以「往上错开」和
        // 「依次出现」天然对齐 —— 第 3 段既在第 3 个高度，也在 0.12 秒之后。
        //
        // 同时出现的话，三段伤害只是三个数字叠在同一个位置附近，
        // 玩家读到的信息是「打了一下，掉了 15」，而不是「打了三下」。
        // 现在伤害预览已经不报段数了，段数全靠这里演。
        const float delay = static_cast<float>(*slot) * kFloatStep;
        // 队友列右对齐（右侧边缘像尺子），我这一列左对齐，敌人居中。
        const float ax = isAlly ? 1.0f : (onPlayer ? 0.0f : 0.5f);

        switch (ev.type) {
            case ht::EventType::Damage:
                AudioManager::playDamage();
                floatText(ev.text, at, Color3B(238, 118, 118), delay, ax);
                ++(*slot);
                // 真掉了血才闪。被护盾全挡下时这条事件照样会发（value = 0），
                // 那时候框也跟着闪，玩家会以为护盾没挡住。
                // 联机时队友挨打不能闪我的框 —— 那是他的血。
                if (ev.value > 0) {
                    if (onPlayer) {
                        if (!isAlly) {
                            flashPlayer(delay);
                        }
                    } else {
                        flashFoe(ev.target, delay);
                    }
                }
                break;
            case ht::EventType::Block:
                AudioManager::playBlock();
                floatText(ev.text, at, Color3B(118, 196, 232), delay, ax);
                ++(*slot);
                break;
            case ht::EventType::Stagger:
                floatText(ev.text, at, Color3B(226, 196, 120), delay, ax);
                ++(*slot);
                break;
            case ht::EventType::Ember:
                // 攒和结算共用一种事件，靠文案区分：「烬痕 +5」是记账，
                // 「烬 -12」是真伤结算。取火焰的暗橙，和红色的掉血分开，
                // 否则玩家会以为那一发真伤是普通伤害打出来的。
                floatText(ev.text, at, Color3B(226, 138, 86), delay, ax);
                ++(*slot);
                break;
            case ht::EventType::Stunned:
                AudioManager::playStaggerBreak();
                // 事件自带文案（倒地 / 行动被打断 / 倒地 +1），
                // 一件「续控」牌打出去要能看出是它把回合推后了，不能全飘同一句话。
                floatText(ev.text.empty() ? std::string("失衡倒地") : ev.text, at,
                          Color3B(196, 150, 230), delay, ax);
                ++(*slot);
                break;
            case ht::EventType::Energy:
                // 只飘「拿到」的那一半：出牌扣费每一张都有，飘出来只是噪音。
                // 破条回响、烬痕回响、回能牌才是玩家需要看见的瞬间 ——
                // 尤其音擎改成「破条才回 3」之后，这一下就是爆发回合的开场。
                if (ev.value > 0) {
                    floatText(ev.text, at, Color3B(238, 202, 108), delay, ax);
                    ++(*slot);
                }
                break;
            case ht::EventType::EnemyDied:
                floatText("消散", at, Color3B(196, 150, 230), delay, ax);
                ++(*slot);
                break;
            // 抽牌和回血只出声、不飘字：张数和血量在手牌区、血条上都能看见，
            // 再飘一行只会压住刚抽上来的牌。
            case ht::EventType::Draw:
                AudioManager::playDraw();
                break;
            case ht::EventType::Heal:
                AudioManager::playHeal();
                break;
            default:
                break;
        }
    }

    _battle->clearEvents();
}

void BattleScene::floatText(const std::string& text,
                            const Vec2& pos,
                            const Color3B& color,
                            float delay,
                            float anchorX) {
    Label* label = UIKit::label(text, 23, color);
    // 玩家侧那一列左对齐：一叠数字的左边要像尺子一样齐，
    // 居中对齐的话每换一个字长就左右抖一次，看着像在跳。
    label->setAnchorPoint(Vec2(anchorX, 0.5f));
    label->setPosition(pos);
    label->setOpacity(delay > 0.0f ? 0 : 255);
    addChild(label, 120);

    // delay 期间先藏起来再原地出现，不能只是「站着不动等」——
    // 那样玩家会看到下一个数字提前杵在那儿，比同时飘三个更怪。
    // 0.06 秒的间隔已经够让「连击 3」读成三下，又不至于让回合推进变慢。
    label->runAction(Sequence::create(
        DelayTime::create(delay),
        CallFunc::create([label]() { label->setOpacity(255); }),
        Spawn::create(MoveBy::create(0.75f, Vec2(0.0f, 52.0f)),
                      FadeOut::create(0.75f),
                      nullptr),
        RemoveSelf::create(),
        nullptr));
}

void BattleScene::finishBattle() {
    if (!_battle->over() || _ended) {
        return;
    }
    _ended = true;

    if (_session != nullptr) {
        const bool won = _battle->won();

        // 谁没撑到最后。胜利文案要能区分「两个人都站到了最后」和
        // 「一个人倒下、另一个把怪清完」—— 后者也是合作成功，别写成像输了。
        bool anyDown = false;
        for (int i = 0; i < _battle->playerCount(); ++i) {
            if (_battle->playerHp(i) <= 0) {
                anyDown = true;
            }
        }

        if (won) {
            AudioManager::playVictory();
        } else {
            AudioManager::playDefeat();
        }
        _resultLabel->setString(won ? "合作成功" : "合作失败");
        _resultLabel->setColor(won ? Color3B(150, 232, 190) : Color3B(232, 130, 130));
        _resultLabel->setVisible(true);

        if (won) {
            _resultSubLabel->setString(anyDown ? "有人倒下了，但这层还是被你们清空了"
                                               : "你们一起清空了这一层的敌人");
        } else {
            _resultSubLabel->setString("你们全部倒下了");
        }
        _resultSubLabel->setVisible(true);
        runAction(Sequence::create(
            DelayTime::create(2.2f),
            CallFunc::create([]() {
                CoopContext::shutdown();
                Director::getInstance()->replaceScene(StartScene::createScene());
            }),
            nullptr));
        return;
    }

    ht::RunState& run = RunContext::run();
    const bool won = _battle->won();

    if (won) {
        AudioManager::playVictory();
    } else {
        AudioManager::playDefeat();
    }

    if (won) {
        run.writeBackHp(_battle->playerHp(_myIndex));

        // 阿饭：打赢才回血，而且不溢出上限。
        // 放在结算界面的 HP 之前算 —— 那一行写的必须是玩家真正带出这一场的数字，
        // 否则进了地图会凭空多出 6 点，玩家会以为漏看了某次治疗。
        const int hpBeforeMeal = run.hp();
        const int meal = _battle->mods(_myIndex).victoryHeal;
        if (meal > 0) {
            run.heal(meal);
        }
        const int mealHeal = run.hp() - hpBeforeMeal;

        const int remainHp = run.hp();
        const int maxHp = _battle->playerMaxHp(_myIndex);

        run.completeNode();

        std::string healNote;
        if (mealHeal > 0) {
            healNote = StringUtils::format("　·　阿饭 +%d", mealHeal);
        }

        // 打赢最后一个节点 = 通关。这一局到此为止，但会留下一条记录：
        // 主界面的「深潜记录」里能看到谁、带什么牌、打到第几关。
        const bool lastOne = run.finished();
        if (lastOne) {
            RunContext::endRun(true, remainHp);

            _resultLabel->setString("深潜完成");
            _resultLabel->setColor(Color3B(150, 232, 190));
            _resultLabel->setVisible(true);

            _resultSubLabel->setString(
                StringUtils::format("已抵达最深处%s　·　余 HP %d / %d　·　已记入深潜记录",
                                    healNote.c_str(), remainHp, maxHp));
            _resultSubLabel->setVisible(true);

            runAction(Sequence::create(
                DelayTime::create(2.2f),
                CallFunc::create([]() {
                    Director::getInstance()->replaceScene(StartScene::createScene());
                }),
                nullptr));
            return;
        }

        // 这一战的金币。放在「不是最后一关」之后：通关那一下不再需要钱，
        // 而只要还在路上，钱就得当场到账 —— 玩家看到数字跳了，才知道
        // 「这一仗没白打」，否则战斗和变强之间是断开的。
        const ht::MapNode& node = ht::mapNodes()[_nodeIndex];
        const bool isBoss = (node.kind == ht::NodeKind::Boss);
        const std::uint32_t coinSeed = run.seed()
            + static_cast<std::uint32_t>(_nodeIndex + 1) * 104729u + 13u;
        const int coins = ht::coinReward(node.kind, coinSeed);
        run.addCoins(coins);

        // 邦布。种子跟金币错开一个步长，免得「钱多的时候东西也一样」——
        // 两个奖励用同一个随机序列，玩家迟早会察觉它们总是结伴出现。
        const std::uint32_t relicSeed = run.seed()
            + static_cast<std::uint32_t>(_nodeIndex + 1) * 224737u + 31u;
        // 八只邦布同一个池子，谁都能掉；音擎不在这个池里（它是角色自带的）。
        const std::string relicId = ht::rollRelicDrop(node.kind, relicSeed, run.relics());
        std::string relicNote;
        if (!relicId.empty() && run.addRelic(relicId)) {
            if (const ht::RelicDef* relic = ht::findRelic(relicId)) {
                relicNote = StringUtils::format("　·　拾得「%s」", relic->name.c_str());
            }
        }
        RunContext::saveRun();

        // 赢了不要直接回地图 —— 中间那一格是奖励界面。
        // 停 1.1 秒先把「潜航生还」亮出来，让玩家确认战斗真的结束了，
        // 再切到三选一；否则敌人刚倒下画面就跳走，会让人怀疑自己赢了没有。
        _resultLabel->setString(isBoss ? "这一层走到了尽头" : "潜航生还");
        _resultLabel->setColor(Color3B(150, 232, 190));
        _resultLabel->setVisible(true);

        _resultSubLabel->setString(
            StringUtils::format("+%d 金币%s%s　·　HP %d / %d%s",
                                coins, relicNote.c_str(), healNote.c_str(),
                                remainHp, maxHp,
                                isBoss ? "　·　首领战利品：三张 S" : ""));
        _resultSubLabel->setVisible(true);

        runAction(Sequence::create(
            DelayTime::create(1.1f),
            CallFunc::create([]() {
                Director::getInstance()->replaceScene(RewardScene::createScene());
            }),
            nullptr));
        return;
    }

    // 阵亡。局没了，但这一局照样算一次战绩 —— 记录里写的是「深潜失败」，
    // 牌组和邦布都按临死那一刻的样子存。这是主界面那一屏存在的意义：
    // 玩家回头能看到自己差在哪，而不是每次死完就什么都不剩。
    RunContext::endRun(false, 0);

    _resultLabel->setString("深潜终止");
    _resultLabel->setColor(Color3B(232, 130, 130));
    _resultLabel->setVisible(true);

    _resultSubLabel->setString("本次深潜已记入历史");
    _resultSubLabel->setVisible(true);

    runAction(Sequence::create(
        DelayTime::create(1.9f),
        CallFunc::create([]() {
            Director::getInstance()->replaceScene(StartScene::createScene());
        }),
        nullptr));
}
