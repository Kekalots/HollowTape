#pragma once

#include "cocos2d.h"

#include "core/EventTable.h"

#include <functional>
#include <string>
#include <vector>

namespace ht {
class DeckList;
class RunState;
}

// 事件房间。一张描述处境的正文 + 两三个选项 + 永远存在的「离开」。
//
// 和整备点的分工写在 EventTable.h 里。这里只负责两件事：
//   1. 把选项翻译成看得懂的代价（「−45 ◈ → +34 HP」），而不是让玩家去读数据；
//   2. 点完之后把结果说出来再走 —— 直接跳场景的话，玩家不知道刚才那一下换到了什么。
//
// 有两种选项点下去之后不能立刻结算：
//   忘掉一张（PurgeCard）→ 摊开牌组让玩家挑，挑中才算；
//   带走一张（GainCard）→ 摊开三张候选，挑中才算。
// 所以这一屏有三个模式，切换时除了显隐，还要挂起下层面板的触摸 ——
// 引擎的触摸分发不看可见性，光 setVisible 会让点击漏到下面那三块选项上。
class EventScene : public cocos2d::Scene {
public:
    static cocos2d::Scene* createScene(int nodeIndex);

    virtual bool init() override;

private:
    enum class Mode {
        Options,   // 三块选项 + 离开
        Purge,     // 牌组清单，删一张
        Take,      // 三张候选，拿一张
        Swap,      // 牌组清单：牌组满时为「带走一张」腾位置
    };

    void buildOptions();
    void buildPurge();
    void buildTake();
    void buildSwap();

    void setMode(Mode mode);

    // 一块 380×240 的选项面板，返回的 Node 以左下角为原点。
    // 和整备点那块是同一个样式：顶部色带 + 标题 + 两行说明。
    cocos2d::Node* makePanel(float centerX,
                             const std::string& title,
                             const std::string& line1,
                             const std::string& line2,
                             bool enabled,
                             const cocos2d::Color4F& accent,
                             const std::function<void()>& onClick);

    void choose(int optionIndex);
    void openPurge();
    void openTake();
    void openSwap();
    void takeCard(int index);
    void leave();
    void finish(const std::string& message, const cocos2d::Color3B& color);
    void setHint(const std::string& text, const cocos2d::Color3B& color);

    int _nodeIndex = 0;
    Mode _mode = Mode::Options;
    bool _busy = false;

    // 事件表是静态数据，这里只借一个指针，不用拷一份。
    const ht::EventDef* _def = nullptr;

    // 第 i 个选项对应的遗物 id。非遗物选项留空串。
    // 和 _def->options 一一对应，长度相同 —— 这样 choose() 里不用再数
    // 「这是第几个拿遗物的选项」，那种计数最容易在改了表之后错位。
    std::vector<std::string> _optionRelics;

    // 「带走一张」的三张候选。种子由节点下标派生，退出重进看到的是同一组。
    std::vector<std::string> _cards;

    // 牌组满时选中的那张，暂时搁在这里：先让玩家删掉一张腾位置，
    // 删完再加回来。空串 = 当前不是在「腾位置」。
    //
    // 换牌清单和「忘掉一张」是两张独立的清单，标题不同（那边是「忘掉一张」，
    // 这边是「先删一张」），也各有各的返回语义 —— 所以不共用一个实例。
    std::string _pendingCard;

    cocos2d::Node* _optionLayer = nullptr;
    ht::DeckList* _purgeList = nullptr;
    ht::DeckList* _swapList = nullptr;
    cocos2d::Node* _takeLayer = nullptr;
    cocos2d::Node* _leaveButton = nullptr;
    cocos2d::Label* _hint = nullptr;
};
