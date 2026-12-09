#include "scenes/CoopLobbyScene.h"
#include "scenes/BattleScene.h"
#include "scenes/StartScene.h"
#include "coop/CoopContext.h"
#include "net/Socket.h"
#include "ui/UIKit.h"
#include "ui/Theme.h"
#include "audio/AudioManager.h"

#include "core/CharacterTable.h"
#include "core/MapData.h"
#include "core/RunState.h"

#include <algorithm>
#include <ctime>
#include <new>

USING_NS_CC;

namespace {

// 加入方默认连本机（双开自测）。局域网联机时改成对方机器的局域网地址，
// 例如 "192.168.1.20"。端口用 CoopContext::kCoopPort。
const char* kDefaultHostIp = "127.0.0.1";

// 联机关卡的对手阵容：单人流程最后那只首领（见 MapData::finalBossNode）。
// 双方地图表一致，拿同一个下标各自生成敌人，所以下标就是同步的一部分。
int stageNode() {
    const int boss = ht::finalBossNode();
    const std::vector<ht::MapNode>& nodes = ht::mapNodes();
    if (boss >= 0 && boss < static_cast<int>(nodes.size()) && !nodes[boss].foes.empty()) {
        return boss;
    }

    // 兜底：万一张图里一个首领都没有，退回第一个带敌人的战斗节点。
    // 宁可打错一只怪，也不要开局就拿到一个越界下标。
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        if (nodes[i].isCombat() && !nodes[i].foes.empty()) {
            return static_cast<int>(i);
        }
    }
    return 0;
}

}  // namespace

cocos2d::Scene* CoopLobbyScene::createHostScene(int port) {
    auto* ret = new (std::nothrow) CoopLobbyScene();
    if (ret && ret->init(true, "", port)) {
        ret->autorelease();
        return ret;
    }
    delete ret;
    return nullptr;
}

cocos2d::Scene* CoopLobbyScene::createJoinScene(const std::string& ip, int port) {
    auto* ret = new (std::nothrow) CoopLobbyScene();
    if (ret && ret->init(false, ip, port)) {
        ret->autorelease();
        return ret;
    }
    delete ret;
    return nullptr;
}

bool CoopLobbyScene::init(bool isHost, const std::string& ip, int port) {
    if (!Scene::init()) {
        return false;
    }

    AudioManager::playBgm(AudioManager::Bgm::Menu);

    _isHost = isHost;
    _ip = ip;
    _port = port;

    // 会话从这里开始，一直活到战斗结束或返回主菜单。
    if (_isHost) {
        CoopContext::startHost(_port);
    } else {
        CoopContext::startJoin(_ip.empty() ? kDefaultHostIp : _ip, _port);
    }

    buildUI();
    scheduleUpdate();
    return true;
}

void CoopLobbyScene::buildUI() {
    const Size visible = Director::getInstance()->getVisibleSize();
    const Vec2 origin = Director::getInstance()->getVisibleOrigin();
    const Vec2 center(origin.x + visible.width * 0.5f,
                      origin.y + visible.height * 0.5f);

    UIKit::addBackdrop(this, origin, visible, UIKit::Backdrop::Street, 112);

    auto* title = UIKit::label(_isHost ? "创建联机房间" : "加入联机房间", 46,
                               Color3B(232, 236, 244));
    title->setPosition(Vec2(center.x, center.y + 216.0f));
    addChild(title);

    _statusLabel = UIKit::label("", 24, Color3B(148, 200, 208));
    _statusLabel->setPosition(Vec2(center.x, center.y + 148.0f));
    addChild(_statusLabel);

    // 房主把自己的局域网 IP 亮出来，队友照着写进 host_ip.txt 即可加入。
    if (_isHost) {
        std::string myIp = net::getLocalIPv4();
        if (myIp.empty()) {
            myIp = "未知（本机无可用网络）";
        }
        auto* ipLabel = UIKit::label("你的 IP　·　" + myIp, 22, Color3B(148, 200, 208));
        ipLabel->setPosition(Vec2(center.x, center.y + 184.0f));
        addChild(ipLabel);
    }

    // 三选一。角色名从表里取，不在这里写死。
    const std::vector<const ht::CharacterInfo*>& chars = ht::playableCharacters();
    const float spacing = 220.0f;
    const float startX = center.x - spacing * static_cast<float>(chars.size() - 1) * 0.5f;
    for (std::size_t i = 0; i < chars.size(); ++i) {
        Slot slot;
        slot.name = ht::characterName(chars[i]->id);
        auto* button = UIKit::textButton("", Size(190.0f, 240.0f),
                                         [this, i]() { selectCharacter(i); });
        button->setPosition(Vec2(startX + spacing * static_cast<float>(i), center.y - 30.0f));
        addChild(button);

        const std::string path = "res/" + chars[i]->portrait + ".png";
        if (FileUtils::getInstance()->isFileExist(path)) {
            slot.portrait = Sprite::create(path);
            if (slot.portrait != nullptr) {
                const Size art = slot.portrait->getContentSize();
                slot.portrait->setScale(std::min(164.0f / art.width, 178.0f / art.height));
                slot.portrait->setPosition(Vec2(95.0f, 136.0f));
                button->addChild(slot.portrait, 2);
            }
        }
        slot.caption = UIKit::label(slot.name, 21, Theme::kTextPrimary);
        slot.caption->setPosition(Vec2(95.0f, 27.0f));
        button->addChild(slot.caption, 3);
        _slots.push_back(slot);
    }

    _peerLabel = UIKit::label("", 22, Color3B(148, 200, 208));
    _peerLabel->setPosition(Vec2(center.x, center.y - 210.0f));
    addChild(_peerLabel);

    _readyButton = UIKit::textButton("准备", Size(260.0f, 58.0f),
                                     [this]() { onReadyClicked(); }, UIKit::ButtonStyle::Primary);
    _readyButton->setPosition(Vec2(center.x - (_isHost ? 143.0f : 0.0f), origin.y + 69.0f));
    addChild(_readyButton);

    if (_isHost) {
        _startButton = UIKit::textButton("开始战斗", Size(260.0f, 58.0f),
                                         [this]() { onStartClicked(); }, UIKit::ButtonStyle::Primary);
        _startButton->setPosition(Vec2(center.x + 143.0f, origin.y + 69.0f));
        _startButton->setVisible(false);
        addChild(_startButton);
    }

    auto* back = UIKit::textButton("返回", Size(140.0f, 50.0f), [this]() {
        onBackClicked();
    });
    back->setPosition(Vec2(origin.x + visible.width - 100.0f,
                           origin.y + visible.height - 46.0f));
    addChild(back, 5);

    redrawSlots();
}

void CoopLobbyScene::update(float dt) {
    if (!CoopContext::active()) {
        Director::getInstance()->replaceScene(StartScene::createScene());
        return;
    }

    ht::coop::CoopSession* s = CoopContext::session();
    s->update();

    if (s->failed()) {
        _statusLabel->setString("连接失败　·　" + s->failureReason());
        _statusLabel->setColor(Color3B(238, 118, 118));
        return;
    }

    // 双方都进入战斗，切场景。
    if (!_started && s->phase() == ht::coop::CoopSession::Phase::Playing) {
        _started = true;
        Director::getInstance()->replaceScene(BattleScene::createCoop());
        return;
    }

    const bool connected = (s->phase() == ht::coop::CoopSession::Phase::Connected ||
                            s->phase() == ht::coop::CoopSession::Phase::Ready);
    if (s->phase() == ht::coop::CoopSession::Phase::Waiting) {
        _statusLabel->setString(_isHost ? "房间已创建　·　等待队友加入…"
                                        : "正在连接队友…");
        _statusLabel->setColor(Color3B(148, 200, 208));
    } else if (connected) {
        _statusLabel->setString("队友已连接　·　请选择角色");
        _statusLabel->setColor(Color3B(150, 232, 190));
    }

    // 队友的角色与准备状态。
    if (connected) {
        std::string peer = "队友　·　";
        peer += (s->remoteCharacter() != ht::CharacterId::None)
                    ? ht::characterName(s->remoteCharacter())
                    : "未选角色";
        peer += s->remoteReady() ? "　·　已准备" : "　·　未准备";
        _peerLabel->setString(peer);
    }

    // 开始按钮只在双方都选好角色并 ready 后亮出来（仅 host）。
    if (_isHost && _startButton) {
        const bool canStart = connected && s->iAmReady() && s->remoteReady() &&
                              s->myCharacter() != ht::CharacterId::None &&
                              s->remoteCharacter() != ht::CharacterId::None;
        _startButton->setVisible(canStart);
    }
}

void CoopLobbyScene::selectCharacter(std::size_t slotIndex) {
    if (slotIndex >= _slots.size()) {
        return;
    }
    _selected = static_cast<int>(slotIndex);
    const std::vector<const ht::CharacterInfo*>& chars = ht::playableCharacters();
    CoopContext::session()->pickCharacter(chars[slotIndex]->id);
    redrawSlots();
}

void CoopLobbyScene::redrawSlots() {
    for (std::size_t i = 0; i < _slots.size(); ++i) {
        const bool sel = (static_cast<int>(i) == _selected);
        Slot& slot = _slots[i];
        slot.caption->setString(sel ? slot.name + " · 已选" : slot.name);
        slot.caption->setColor(sel ? Theme::kAccent : Theme::kTextPrimary);
        if (slot.portrait != nullptr) {
            slot.portrait->setOpacity(sel ? 255 : 205);
        }
    }
}

void CoopLobbyScene::onReadyClicked() {
    if (_selected < 0) {
        return;  // 没选角色不许准备
    }
    CoopContext::session()->setReady();
    UIKit::setButtonText(_readyButton, "已准备");
}

void CoopLobbyScene::onStartClicked() {
    ht::coop::CoopSession* s = CoopContext::session();
    if (s->remoteCharacter() == ht::CharacterId::None) {
        return;
    }

    // 双方起始血量 / 牌组 / 遗物都从同一份角色配置里取，
    // 保证大厅里看到的角色就是进战斗打的那一套。
    // 牌组走 newCoopRun：C 级攻防各两张，B / A / S 三档每张各一张（共 15 张）。
    // 联机只有这一场，整套流派全在手里，一场就能把角色的牌看全。
    ht::RunState host = ht::RunState::newCoopRun(0u, s->myCharacter());
    ht::RunState guest = ht::RunState::newCoopRun(0u, s->remoteCharacter());

    ht::coop::BattleSetup setup;
    setup.seed = static_cast<std::uint32_t>(std::time(nullptr));
    setup.nodeIndex = stageNode();
    setup.hostMaxHp = host.maxHp();
    setup.hostDeck = host.deck();
    setup.hostRelics = host.relics();
    setup.guestMaxHp = guest.maxHp();
    setup.guestDeck = guest.deck();
    setup.guestRelics = guest.relics();

    s->hostStartBattle(setup);
}

void CoopLobbyScene::onBackClicked() {
    CoopContext::shutdown();
    Director::getInstance()->replaceScene(StartScene::createScene());
}
