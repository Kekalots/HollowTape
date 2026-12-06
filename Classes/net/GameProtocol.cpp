#include "net/GameProtocol.h"

namespace net {

Message makeHello(const std::string& hostName, const std::string& roomName) {
    Message m;
    m.type = static_cast<int>(MsgType::Hello);
    m.ints.push_back(kProtocolVersion);
    m.strs.push_back(hostName);
    m.strs.push_back(roomName);
    return m;
}

Message makeHelloAck() {
    Message m;
    m.type = static_cast<int>(MsgType::HelloAck);
    m.ints.push_back(kProtocolVersion);
    return m;
}

Message makeAssignRole(const std::string& roleId, const std::vector<std::string>& deckIds) {
    Message m;
    m.type = static_cast<int>(MsgType::AssignRole);
    m.strs.push_back(roleId);
    m.strs.insert(m.strs.end(), deckIds.begin(), deckIds.end());
    return m;
}

Message makeCharacterPick(int characterId) {
    Message m;
    m.type = static_cast<int>(MsgType::CharacterPick);
    m.ints.push_back(characterId);
    return m;
}

Message makeReady() {
    Message m;
    m.type = static_cast<int>(MsgType::Ready);
    return m;
}

Message makeStartBattle(std::uint32_t seed, const std::string& enemyList) {
    Message m;
    m.type = static_cast<int>(MsgType::StartBattle);
    m.ints.push_back(static_cast<int>(seed));
    m.strs.push_back(enemyList);
    return m;
}

Message makePlayCard(int playerIndex, int handIndex, int targetIndex) {
    Message m;
    m.type = static_cast<int>(MsgType::PlayCard);
    m.ints.push_back(playerIndex);
    m.ints.push_back(handIndex);
    m.ints.push_back(targetIndex);
    return m;
}

Message makeEndTurn(int playerIndex) {
    Message m;
    m.type = static_cast<int>(MsgType::EndTurn);
    m.ints.push_back(playerIndex);
    return m;
}

Message makeBattleOver(bool won) {
    Message m;
    m.type = static_cast<int>(MsgType::BattleOver);
    m.ints.push_back(won ? 1 : 0);
    return m;
}

Message makeBye() {
    Message m;
    m.type = static_cast<int>(MsgType::Bye);
    return m;
}

Message makeError(const std::string& what) {
    Message m;
    m.type = static_cast<int>(MsgType::Error);
    m.strs.push_back(what);
    return m;
}

} // namespace net
