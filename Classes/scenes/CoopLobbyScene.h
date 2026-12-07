#pragma once

#include "cocos2d.h"

#include <string>
#include <vector>

// 联机大厅：建房 / 加入、选角色、准备、开局。
//
// 会话本身由 CoopContext 持有（场景切换不销毁），这里只负责把它显示出来并
// 推进「选人 → 准备 → 开局」这条流程。双方都 ready 后 host 点「开始战斗」，
// 双方便在各自本地构造同一个 ht::Battle 并切进 BattleScene 的双人模式。
class CoopLobbyScene : public cocos2d::Scene {
public:
    static cocos2d::Scene* createHostScene(int port);
    static cocos2d::Scene* createJoinScene(const std::string& ip, int port);

    bool init(bool isHost, const std::string& ip, int port);

    virtual void update(float dt) override;

private:
    struct Slot {
        cocos2d::Label* caption = nullptr;
        cocos2d::Sprite* portrait = nullptr;
        std::string name;
    };

    void buildUI();
    void selectCharacter(std::size_t slotIndex);
    void redrawSlots();
    void onReadyClicked();
    void onStartClicked();
    void onBackClicked();

    bool _isHost = false;
    std::string _ip;
    int _port = 0;

    // 已经在切战斗场景，防止 update 里重复 replaceScene。
    bool _started = false;

    std::vector<Slot> _slots;
    int _selected = -1;  // 在 playableCharacters() 里的下标

    cocos2d::Label* _statusLabel = nullptr;
    cocos2d::Label* _peerLabel = nullptr;
    cocos2d::Node* _readyButton = nullptr;
    cocos2d::Node* _startButton = nullptr;
};
