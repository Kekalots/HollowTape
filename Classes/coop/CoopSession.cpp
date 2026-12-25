#include "coop/CoopSession.h"

#include <cstdlib>

namespace ht {
namespace coop {

namespace {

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
    const std::int64_t total = static_cast<std::int64_t>(hostDeckN) + hostRelicN + guestDeckN + guestRelicN;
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

void CoopSession::fail(const std::string& reason) {
    _pending = Message{};
    _failed = true;
    _failureReason = reason;
    _phase = Phase::Closed;
}

void CoopSession::update() {
    if (_failed || _phase == Phase::Closed) {
        return;
    }

    // guest 连上后主动发 Hello（只发一次，收到 HelloAck 前不重复）。
    if (_role == Role::Guest && _phase == Phase::Waiting && _peer->connected() &&
        !_helloSent) {
        _helloSent = true;
        _peer->send(net::makeHello("guest", "coop"));
    }

    // 先读取连接状态再排空收件箱，避免 FIN 盖掉最后一个动作。
    const bool disconnected = _peer->state() == net::NetPeer::State::Dead;
    std::vector<Message> msgs;
    _peer->poll(msgs);
    for (const Message& msg : msgs) {
        onMessage(msg);
        if (_failed || _phase == Phase::Closed) {
            return;
        }
    }
    if (_phase == Phase::Over) return;
    if (disconnected) {
        fail(_peer->error());
    } else if (actionPending() && std::chrono::steady_clock::now() - _sentAt >
                                      std::chrono::seconds(10)) {
        fail("房主确认超时，请重新加入");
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
        case net::MsgType::EndTurn:
            onAction(msg);
            break;
        case net::MsgType::ActionRejected:
            if (_role != Role::Guest || !actionPending()) {
                fail("无对应的联机请求");
                return;
            }
            _pending = Message{};
            _rejected = true;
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
    // 即使版本不匹配，也让旧访客收到版本号并退出等待。
    _peer->send(net::makeHelloAck());
    if (msg.intAt(0) != net::kProtocolVersion) {
        fail("联机版本不一致，请双方使用同一份新版游戏包");
        return;
    }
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
        fail("联机版本不一致，请双方使用同一份新版游戏包");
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
    if (_role != Role::Guest || _phase != Phase::Ready) {
        return;
    }
    BattleSetup setup;
    if (!decodeBattleSetup(msg, &setup) || setup.nodeIndex < 0 ||
        setup.nodeIndex >= static_cast<int>(mapNodes().size()) ||
        mapNodes()[setup.nodeIndex].foes.empty()) {
        fail("开局配置解析失败");
        return;
    }
    buildBattle(setup);
}

// 两端共用这一条校验路径。房主可以拒绝请求，访客不能自行跳过已确认动作。
bool CoopSession::applyAction(const Message& msg) {
    const int actor = msg.intAt(0);
    if (msg.ints.back() != _battle->turn() || _battle->playerHp(actor) <= 0 ||
        _battle->hasEndedTurn(actor) || _battle->over()) {
        return false;
    }
    if (msg.type == static_cast<int>(net::MsgType::PlayCard)) {
        return _battle->playCard(msg.intAt(1), msg.intAt(2), actor);
    }
    _battle->endTurn(actor);
    return true;
}

void CoopSession::onAction(const Message& msg) {
    // 最后一击之后在途的访客请求由终局动作自动取消。
    if (_phase == Phase::Over && _role == Role::Host) return;
    const bool card = msg.type == static_cast<int>(net::MsgType::PlayCard);
    const int actor = msg.intAt(0);
    if (_phase != Phase::Playing || !_battle || msg.ints.size() != (card ? 4u : 2u) ||
        (actor != 0 && actor != 1) || (_role == Role::Host && actor != 1)) {
        fail("联机动作格式或玩家不一致");
        return;
    }
    if (_role == Role::Host) {
        if (!applyAction(msg)) {
            Message rejected;
            rejected.type = static_cast<int>(net::MsgType::ActionRejected);
            _peer->send(rejected);
            return;
        }
        _peer->send(msg);
    } else {
        if (actor == 1 && (_pending.type != msg.type || _pending.ints != msg.ints)) {
            fail("房主确认与请求不一致");
            return;
        }
        if (!applyAction(msg)) {
            fail("无法重放房主动作，请检查双方版本");
            return;
        }
        if (actor == 1) _pending = Message{};
    }
    checkBattleOver();
}

void CoopSession::onBattleOver(const Message& msg) {
    if (_role != Role::Guest || _phase != Phase::Over || !_battle ||
        msg.ints.size() != 1 || msg.intAt(0) != static_cast<int>(_battle->won())) {
        fail("联机结算结果不一致");
    }
}

void CoopSession::onBye(const Message&) {
    if (_phase != Phase::Over) fail("队友已离开房间");
}

void CoopSession::pickCharacter(CharacterId ch) {
    _myChar = ch;
    // 握手前的操作由 announceMyState 补发。
    if (_phase == Phase::Connected || _phase == Phase::Ready) {
        _peer->send(net::makeCharacterPick(static_cast<int>(ch)));
    }
}

void CoopSession::setReady() {
    _myReady = true;
    if (_phase == Phase::Connected) {
        _phase = Phase::Ready;
    }
    if (_phase == Phase::Connected || _phase == Phase::Ready) {
        _peer->send(net::makeReady());
    }
}

bool CoopSession::submit(Message msg) {
    if (!isMyTurn()) return false;
    msg.ints.push_back(_battle->turn());
    if (_role == Role::Host) {
        if (!applyAction(msg)) return false;
    } else {
        _pending = msg;
        _rejected = false;
        _sentAt = std::chrono::steady_clock::now();
    }
    if (!_peer->send(msg)) {
        fail("联机动作发送失败");
        return false;
    }
    if (_role == Role::Host) checkBattleOver();
    return true;
}

bool CoopSession::playCard(int handIndex, int targetIndex) {
    return submit(net::makePlayCard(myPlayerIndex(), handIndex, targetIndex));
}

bool CoopSession::endTurn() {
    return submit(net::makeEndTurn(myPlayerIndex()));
}

void CoopSession::leave() {
    _pending = Message{};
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
    if (!_battle || _phase != Phase::Playing || actionPending()) {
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
        if (actionPending()) {
            _pending = Message{};
            _rejected = true;
        }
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
    if (_phase != Phase::Ready || setup.nodeIndex < 0 ||
        setup.nodeIndex >= static_cast<int>(mapNodes().size()) ||
        mapNodes()[setup.nodeIndex].foes.empty()) {
        return false;
    }
    if (!_myReady || !_remoteReady) {
        return false;
    }
    if (!_peer->send(encodeBattleSetup(setup))) return false;
    buildBattle(setup);
    return true;
}

} // namespace coop
} // namespace ht
