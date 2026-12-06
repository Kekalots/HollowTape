#pragma once

#include "cocos2d.h"

#include <string>
#include <vector>

namespace ht {
class DeckList;
}

// 战后奖励：三选一。
//
// 它读的是「刚刚打过的那个节点」，而不是接一个 NodeKind 参数 ——
// 因为调用它的只有 BattleScene，而 RunState::completeNode() 在胜利后
// 已经把刚打完的那个压进了路径末尾，lastNode() 就是它。
// 少一个参数，就少一处「传错了没人发现」的可能。
//
// 牌组满 22 张时，三选一照常亮着。点一张之后不是「收下」，
// 而是转到删牌清单：先删掉一张，再把手里这张放进去 ——
// 把卡压暗、写「已满，只能放弃」，等于让玩家白跑一场战斗。
// 换牌是他自己的决定，界面只负责把账算清楚。
class RewardScene : public cocos2d::Scene {
public:
    static RewardScene* createScene();

    bool init();

private:
    void buildCard(int index, const std::string& cardId);
    void choose(int index);
    void leave();
    void setHint(const std::string& text, const cocos2d::Color3B& color);

    // —— 「牌组满了」那条支线 ——
    void openPurge();
    void buildPurge();
    void closePurge();
    void finishWithPending();
    void freezeCards(bool frozen);
    void restoreCards();

    std::vector<std::string> _options;
    std::vector<cocos2d::Node*> _cardNodes;
    bool _busy = false;
    bool _deckFull = false;
    cocos2d::Label* _hintLabel = nullptr;

    // 三张卡和它们的说明文字都挂在这一层。
    // 要停的是「这一层的触摸」，不是逐张卡去停 —— 少三处漏网。
    cocos2d::Node* _cardLayer = nullptr;

    // 删牌清单：只在牌组满的时候才建，建一次就复用。
    ht::DeckList* _purge = nullptr;

    // 三选一里点中的那张。删完一张之后才真正落进牌组。
    std::string _pendingCard;
};
