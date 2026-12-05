#pragma once

#include "cocos2d.h"

#include <string>
#include <vector>

// 战后奖励：三选一。
//
// 它读的是「刚刚打过的那个节点」，而不是接一个 NodeKind 参数 ——
// 因为调用它的只有 BattleScene，而 RunState::completeNode() 在胜利后
// 已经把刚打完的那个压进了路径末尾，lastNode() 就是它。
// 少一个参数，就少一处「传错了没人发现」的可能。
class RewardScene : public cocos2d::Scene {
public:
    static RewardScene* createScene();

    bool init();

private:
    void buildCard(int index, const std::string& cardId);
    void choose(int index);
    void leave();
    void setHint(const std::string& text, const cocos2d::Color3B& color);

    std::vector<std::string> _options;
    std::vector<cocos2d::Node*> _cardNodes;
    bool _busy = false;
    bool _deckFull = false;
    cocos2d::Label* _hintLabel = nullptr;
};
