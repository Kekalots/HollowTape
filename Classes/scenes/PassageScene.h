#pragma once

#include "cocos2d.h"

#include <functional>
#include <string>
#include <vector>

// 换乘节点：打完一张图的首领，站在下一张图的入口。
//
// 它做两件事，顺序固定：
//   1) 回满血 —— 跨层不回满的话，第三张图开局必然是残血，
//      那一段就变成了「看你前面省下多少」，而不是「换了一张图」。
//   2) 二选一 —— 取一张牌（A/S 三选一），或者领一只邦布（二选一）。
//
// 为什么是二选一而不是都给：它紧跟首领，是全图强度跳一阶的位置。
// 两个都给的话，第三张图开场就会比第二张图结束时强出一个身位，
// 后面所有敌人数值都要跟着重排。二选一让玩家自己决定补哪一半。
//
// 邦布池见底（八只全拿到）时，那一块会压暗并写明「已获得全部邦布」，
// 玩家只能取牌或者直接离开 —— 而不是被塞一只重复的。
class PassageScene : public cocos2d::Scene {
public:
    static cocos2d::Scene* createScene(int nodeIndex);

    virtual bool init() override;

private:
    enum class Mode {
        Choice,   // 取牌 / 领邦布 两个方向
        Relic,    // 两只邦布二选一
    };

    void buildChoice();
    void buildRelic();

    // 一块 380×240 的选项面板，返回的 Node 以左下角为原点。
    cocos2d::Node* makePanel(float cx,
                             const std::string& title,
                             const std::string& line1,
                             const std::string& line2,
                             bool enabled,
                             const cocos2d::Color4F& accent,
                             const std::function<void()>& onClick);

    void takeCard();
    void openRelic();
    void pickRelic(int index);
    void leave();

    void close(const std::string& message, const cocos2d::Color3B& color);
    void setHint(const std::string& text, const cocos2d::Color3B& color);

    int _nodeIndex = 0;
    Mode _mode = Mode::Choice;
    bool _busy = false;

    // 这一格抽出来的两只邦布。空 = 八只已经全拿到了。
    std::vector<std::string> _relics;

    cocos2d::Node* _choiceLayer = nullptr;
    cocos2d::Node* _relicLayer = nullptr;
    cocos2d::Label* _hint = nullptr;
};
