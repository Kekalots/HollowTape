#pragma once

#include "cocos2d.h"

#include "core/EventTable.h"

#include <functional>
#include <string>
#include <vector>

// 事件房间。一张描述处境的正文 + 两三个选项 + 永远存在的「离开」。
//
// 和整备点的分工写在 EventTable.h 里。这里只负责两件事：
//   1. 把选项翻译成看得懂的代价（「−45 ◈ → +34 HP」），而不是让玩家去读数据；
//   2. 点完之后把结果说出来再走 —— 直接跳场景的话，玩家不知道刚才那一下换到了什么。
class EventScene : public cocos2d::Scene {
public:
    static cocos2d::Scene* createScene(int nodeIndex);

    virtual bool init() override;

private:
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
    void leave();
    void finish(const std::string& message, const cocos2d::Color3B& color);
    void setHint(const std::string& text, const cocos2d::Color3B& color);

    int _nodeIndex = 0;
    bool _busy = false;

    // 事件表是静态数据，这里只借一个指针，不用拷一份。
    const ht::EventDef* _def = nullptr;

    // 第 i 个选项对应的遗物 id。非遗物选项留空串。
    // 和 _def->options 一一对应，长度相同 —— 这样 choose() 里不用再数
    // 「这是第几个拿遗物的选项」，那种计数最容易在改了表之后错位。
    std::vector<std::string> _optionRelics;

    cocos2d::Label* _hint = nullptr;
};
