#include "coop/CoopSession.h"

#include <cstdlib>

namespace ht {
namespace coop {

namespace {

// 对端的玩家下标：host=0、guest=1，互为 1-自己。
int remoteIndex(int mine) { return 1 - mine; }

// 联机敌人血量倍数。两个人打，敌方血量按人头放大 —— 见 buildBattle。
constexpr int kCoopHpScale = 2;

} // namespace

// —— BattleSetup 编解码 ——

Message encodeBattleSetup(const BattleSetup& s) {
    Message m;
    m.type = static_cast<int>(net::MsgType::StartBattle);
    m.strs.push_back(std::to_string(s.seed));
    m.ints.push_back(s.nodeIndex);
    m.ints.push_back(s.hostMaxHp);
    m.ints.push_back(static_cast<int>(s.hostDeck.size()));
    m.ints.push_back(static_cast<int>(s.hostRelics.size()));
    m.ints.push_back(s.guestMaxHp);
    m.ints.push_back(static_cast<int>(s.guestDeck.size()));
    m.ints.push_back(static_cast<int>(s.guestRelics.size()));
    for (const std::string& id : s.hostDeck) {
        m.strs.push_back(id);
    }
    for (const std::string& id : s.hostRelics) {
        m.strs.push_back(id);
    }
    for (const std::string& id : s.guestDeck) {
        m.strs.push_back(id);
    }
    for (const std::string& id : s.guestRelics) {
        m.strs.push_back(id);
    }
    return m;
}

bool decodeBattleSetup(const Message& m, BattleSetup* s) {
    if (s == nullptr || m.ints.size() < 7 || m.strs.empty()) {
        return false;
    }
    const int hostDeckN = m.ints[2];
    const int hostRelicN = m.ints[3];
    const int guestDeckN = m.ints[5];
    const int guestRelicN = m.ints[6];
    if (hostDeckN < 0 || hostRelicN < 0 || guestDeckN < 0 || guestRelicN < 0) {
        return false;
    }
    const int total = hostDeckN + hostRelicN + guestDeckN + guestRelicN;
    if (static_cast<int>(m.strs.size()) != 1 + total) {
        return false;
    }

    char* end = nullptr;
    const unsigned long long seed = std::strtoull(m.strs[0].c_str(), &end, 10);
    if (end == m.strs[0].c_str()) {
        return false;
    }

    s->seed = static_cast<std::uint32_t>(seed);
    s->nodeIndex = m.ints[0];
    s->hostMaxHp = m.ints[1];
    s->guestMaxHp = m.ints[4];

    std::size_t i = 1;
    s->hostDeck.assign(m.strs.begin() + i, m.strs.begin() + i + hostDeckN);
    i += hostDeckN;
    s->hostRelics.assign(m.strs.begin() + i, m.strs.begin() + i + hostRelicN);
    i += hostRelicN;
    s->guestDeck.assign(m.strs.begin() + i, m.strs.begin() + i + guestDeckN);
    i += guestDeckN;
    s->guestRelics.assign(m.strs.begin() + i, m.strs.begin() + i + guestRelicN);
    return true;
}

// —— 会话 ——

std::unique_ptr<CoopSession> CoopSession::host(int port) {
    std::unique_ptr<CoopSession> s(new CoopSession(Role::Host));
    s->_peer.reset(net::NetPeer::host(port));
    return s;
}

std::unique_ptr<CoopSession> CoopSession::join(const std::string& ip, int port) {
    std::unique_ptr<CoopSession> s(new CoopSession(Role::Guest));
    s->_peer.reset(net::NetPeer::join(ip, port));
    return s;
}

CoopSession::CoopSession(Role role) : _role(role) {}

CoopSession::~CoopSession() {
    leave();
}

void CoopSession::update() {
    if (_failed || _phase == Phase::Closed) {
        return;
    }

    // 底层连接崩了：直接结束会话。
    if (_peer->state() == net::NetPeer::State::Dead) {
        _failed = true;
        _failureReason = _peer->error();
        _phase = Phase::Closed;
        return;
    }

    // guest 连上后主动发 Hello（只发一次，收到 HelloAck 前不重复）。
    if (_role == Role::Guest && _phase == Phase::Waiting && _peer->connected() &&
        !_helloSent) {
        _helloSent = true;
        _peer->send(net::makeHello("guest", "coop"));
    }

    // 把收到的消息一次性搬出来处理。
    std::vector<Message> msgs;
    _peer->poll(msgs);
    for (const Message& msg : msgs) {
        onMessage(msg);
        if (_failed || _phase == Phase::Closed) {
            break;
        }
    }
}

void CoopSession::onMessage(const Message& msg) {
    switch (static_cast<net::MsgType>(msg.type)) {
        case net::MsgType::Hello:
            onHello(msg);
            break;
        case net::MsgType::HelloAck:
            onHelloAck(msg);
            break;
        case net::MsgType::CharacterPick:
            onCharacterPick(msg);
            break;
        case net::MsgType::Ready:
            onReady(msg);
            break;
        case net::MsgType::StartBattle:
            onStartBattle(msg);
            break;
        case net::MsgType::PlayCard:
            onPlayCard(msg);
            break;
        case net::MsgType::EndTurn:
            onEndTurn(msg);
            break;
        case net::MsgType::BattleOver:
            onBattleOver(msg);
            break;
        case net::MsgType::Bye:
            onBye(msg);
            break;
        default:
            break;
    }
}

void CoopSession::onHello(const Message& msg) {
    // 只有 host 会收到 Hello。回一个 Ack，双方正式进入大厅。
    if (_role != Role::Host) {
        return;
    }
    if (msg.intAt(0) != net::kProtocolVersion) {
        _failed = true;
        _failureReason = "协议版本不一致";
        _phase = Phase::Closed;
        return;
    }
    _peer->send(net::makeHelloAck());
    if (_phase == Phase::Waiting) {
        _phase = Phase::Connected;
    }
    announceMyState();
}

void CoopSession::onHelloAck(const Message& msg) {
    if (_role != Role::Guest) {
        return;
    }
    if (msg.intAt(0) != net::kProtocolVersion) {
        _failed = true;
        _failureReason = "协议版本不一致";
        _phase = Phase::Closed;
        return;
    }
    if (_phase == Phase::Waiting) {
        _phase = Phase::Connected;
    }
    announceMyState();
}

void CoopSession::announceMyState() {
    // 大厅的顺序不是「先连上再操作」：房主开完房就挑角色，对手往往还没进来；
    // 访客那边建连也是异步的，刚点完「加入」界面就已经能按了。
    // 这两种情况下 pickCharacter / setReady 的广播被 connected() 挡在门外，
    // 消息根本没发出去 —— 于是对端一直显示「未选角色 · 未准备」。
    // 「有时对有时错」正是因为看谁手快：等连上之后再点的就没问题。
    //
    // 握手成功这一刻把已经定下来的状态补发一遍，代价是两条极小的消息。
    if (_myChar != CharacterId::None) {
        _peer->send(net::makeCharacterPick(static_cast<int>(_myChar)));
    }
    if (_myReady) {
        _peer->send(net::makeReady());
        // setReady() 在 Waiting 阶段不会把相位推到 Ready（那时候还没连上），
        // 补发时一并补上，否则开局条件里的 iAmReady 虽然为真，相位却还停在 Connected。
        if (_phase == Phase::Connected) {
            _phase = Phase::Ready;
        }
    }
}

void CoopSession::onCharacterPick(const Message& msg) {
    _remoteChar = static_cast<CharacterId>(msg.intAt(0));
}

void CoopSession::onReady(const Message& msg) {
    _remoteReady = true;
}

void CoopSession::onStartBattle(const Message& msg) {
    // 只有 guest 会收到开局指令。
    if (_role != Role::Guest) {
        return;
    }
    BattleSetup setup;
    if (!decodeBattleSetup(msg, &setup)) {
        _failed = true;
        _failureReason = "开局配置解析失败";
        _phase = Phase::Closed;
        return;
    }
    buildBattle(setup);
}

void CoopSession::onPlayCard(const Message& msg) {
    if (_phase != Phase::Playing || !_battle) {
        return;
    }
    // 动作必须来自对端（playerIndex == 对端下标），否则是协议乱序。
    if (msg.intAt(0) != remoteIndex(myPlayerIndex())) {
        _failed = true;
        _failureReason = "出牌动作的玩家下标不一致";
        _phase = Phase::Closed;
        return;
    }
    _battle->playCard(msg.intAt(1), msg.intAt(2), msg.intAt(0));
    checkBattleOver();
}

void CoopSession::onEndTurn(const Message& msg) {
    if (_phase != Phase::Playing || !_battle) {
        return;
    }
    if (msg.intAt(0) != remoteIndex(myPlayerIndex())) {
        _failed = true;
        _failureReason = "结束回合的玩家下标不一致";
        _phase = Phase::Closed;
        return;
    }
    _battle->endTurn(msg.intAt(0));
    checkBattleOver();
}

void CoopSession::onBattleOver(const Message& msg) {
    // 双方本地都能算出胜负；这条只是 host 的权威确认，guest 据此收尾。
    if (_phase == Phase::Playing) {
        _phase = Phase::Over;
    }
}

void CoopSession::onBye(const Message& msg) {
    _phase = Phase::Closed;
}

void CoopSession::pickCharacter(CharacterId ch) {
    _myChar = ch;
    // 只要底层 socket 已连上就发。TCP 保序：Hello 一定先于 CharacterPick 到达，
    // 对端处理时已经完成握手进入大厅，不会丢失这条选人。
    if (_peer->connected()) {
        _peer->send(net::makeCharacterPick(static_cast<int>(ch)));
    }
}

void CoopSession::setReady() {
    _myReady = true;
    if (_phase == Phase::Connected) {
        _phase = Phase::Ready;
    }
    if (_peer->connected()) {
        _peer->send(net::makeReady());
    }
}

void CoopSession::playCard(int handIndex, int targetIndex) {
    if (_phase != Phase::Playing || !_battle || !isMyTurn()) {
        return;
    }
    if (!_battle->playCard(handIndex, targetIndex, myPlayerIndex())) {
        return;  // 本地结算失败（费用不够/下标非法）不广播。
    }
    _peer->send(net::makePlayCard(myPlayerIndex(), handIndex, targetIndex));
    checkBattleOver();
}

void CoopSession::endTurn() {
    if (_phase != Phase::Playing || !_battle || !isMyTurn()) {
        return;
    }
    _battle->endTurn(myPlayerIndex());
    _peer->send(net::makeEndTurn(myPlayerIndex()));
    checkBattleOver();
}

void CoopSession::leave() {
    if (_peer && _phase != Phase::Closed) {
        if (_peer->connected()) {
            _peer->send(net::makeBye());
        }
        _phase = Phase::Closed;
    }
}

bool CoopSession::isMyTurn() const {
    // 双人回合模型是「同时」：没有「轮到谁」，只有「我这一轮收手了没有」。
    // 活着、还没点结束回合，就随时可以出牌 —— 和队友出没出过牌无关。
    if (!_battle || _phase != Phase::Playing) {
        return false;
    }
    const int me = myPlayerIndex();
    return _battle->playerHp(me) > 0 && !_battle->hasEndedTurn(me);
}

void CoopSession::buildBattle(const BattleSetup& s) {
    std::vector<int> maxHps{s.hostMaxHp, s.guestMaxHp};
    std::vector<std::vector<std::string>> decks{s.hostDeck, s.guestDeck};
    std::vector<RelicMods> mods{buildRelicMods(s.hostRelics),
                                buildRelicMods(s.guestRelics)};
    _battle.reset(new Battle(maxHps, decks, mods, s.seed));

    // 敌人阵容来自节点表（联机用的是单人流程最后那只首领），双方各按同一份
    // 数据在本机生成，所以这里不能有任何只在一端成立的随机。
    //
    // 血量 ×kCoopHpScale：两个人在打，输出是单人的两倍，血量不跟着放大
    // 这首领还没抬手就被拆了。
    //
    // aoe = true：联机的敌人一动手就打两个人，各自用各自的护盾抵。
    // 单人那三张图的数值是按「一次打一个」调的，所以这个开关只在联机这里打开。
    const MapNode& node = mapNodes()[s.nodeIndex];
    for (const FoeSpec& foe : node.foes) {
        _battle->addEnemy(foe.name, foe.name, foe.hp * kCoopHpScale, foe.attack,
                          foe.guard, foe.cycle, foe.bar, true);
    }
    _battle->startBattle();
    _phase = Phase::Playing;
}

void CoopSession::checkBattleOver() {
    if (_phase == Phase::Playing && _battle && _battle->over()) {
        _phase = Phase::Over;
        // host 广播权威结果；guest 本地也早就算出，收到只是冗余确认。
        if (_role == Role::Host) {
            _peer->send(net::makeBattleOver(_battle->won()));
        }
    }
}

bool CoopSession::hostStartBattle(const BattleSetup& setup) {
    if (_role != Role::Host || !_peer->connected()) {
        return false;
    }
    if (_phase == Phase::Playing || _phase == Phase::Over) {
        return false;
    }
    if (!_myReady || !_remoteReady) {
        return false;
    }
    _peer->send(encodeBattleSetup(setup));
    buildBattle(setup);
    return true;
}

} // namespace coop
} // namespace ht
