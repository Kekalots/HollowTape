#pragma once

#include "cocos2d.h"

#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace ht {
class DeckList;
}

// 换乘节点：打完一张图的首领，站在下一张图的入口。
//
// 它做两件事，顺序固定：
//   1) 回满血 —— 跨层不回满的话，第三张图开局必然是残血，
//      那一段就变成了「看你前面省下多少」，而不是「换了一张图」。
//   2) 二选一 —— 升级一张牌（和整备点的锻打同一套清单），
//      或者领一只邦布（二选一）。
//
// 为什么不再发牌：首领战现在固定给三张 S 三选一，紧挨着再发一张 A/S，
// 一次换层就是两张牌，第三张图的强度曲线会被自己抬平。
// 升级是「把已有的牌推高一档」，和「多一张牌」是两件事 ——
// 打完首领拿新的，站台上磨旧的，节奏才对。
//
// 邦布池见底（八只全拿到）时，那一块会压暗并写明「已获得全部邦布」，
// 玩家只能升级或者直接离开 —— 而不是被塞一只重复的。
class PassageScene : public cocos2d::Scene {
public:
    static cocos2d::Scene* createScene(int nodeIndex);

    virtual bool init() override;

private:
    enum class Mode {
        Choice,   // 升级 / 领邦布 两个方向
        Relic,    // 两只邦布二选一
        Forge,    // 牌组清单，选一张锻。单向：进来就没有返回
    };

    // 一块可以点的区域 + 点下去要做的事。
    //
    // 整场只有一个触摸监听器（挂在场景根上，z 最低），命中谁由这张表决定。
    // 之前是「每个面板自己挂监听，再用 pause/resume 让两层互斥」，
    // 结果两层都不响应 —— 引擎的 EventDispatcher 只按 paused 过滤，
    // 而 pause 的时机又落在同一次触摸的分发过程里，谁先谁后全看节点顺序，
    // 换乘页因此在「点不动」和「点一下白得一只」之间来回跳。
    // 一个入口、一张表，就没有第二个人能抢这一下。
    using Hit = std::pair<cocos2d::Rect, std::function<void()>>;

    void buildChoice();
    void buildRelic();
    void buildForge();

    // 一块 380×240 的选项面板。只画，不接触摸。
    cocos2d::Node* makePanel(float cx,
                             const std::string& title,
                             const std::string& line1,
                             const std::string& line2,
                             bool enabled,
                             const cocos2d::Color4F& accent);

    // 切屏：换显示，并按当前模式重排可点区域。
    void setMode(Mode mode);
    void rebuildHits();
    int findHit(const cocos2d::Vec2& p) const;

    void openRelic();
    void pickRelic(int index);
    void backToChoice();
    void openForge();
    void leave();

    void close(const std::string& message, const cocos2d::Color3B& color);
    void setHint(const std::string& text, const cocos2d::Color3B& color);

    int _nodeIndex = 0;
    Mode _mode = Mode::Choice;
    bool _busy = false;

    // 这一格抽出来的两只邦布。空 = 八只已经全拿到了。
    std::vector<std::string> _relics;

    bool _canForge = false;
    bool _hasRelic = false;

    std::vector<Hit> _hits;
    int _pressed = -1;

    cocos2d::Rect _rectForge;
    cocos2d::Rect _rectRelic;
    cocos2d::Rect _rectBack;
    std::vector<cocos2d::Rect> _relicCardRects;

    cocos2d::Node* _choiceLayer = nullptr;
    cocos2d::Node* _relicLayer = nullptr;
    ht::DeckList* _forge = nullptr;
    cocos2d::Label* _hint = nullptr;
};
