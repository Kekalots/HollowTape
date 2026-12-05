#pragma once

#include "cocos2d.h"

#include <vector>

// 深潜记录：主界面右上角那本账。
//
// 单独做一个场景而不是主界面上的浮层 —— 这一屏要能滚动、能一条条展开，
// 和弹层那套「pause/resume 监听器」缠在一起只会重演之前那个点穿的 bug。
// 换场景的代价只是一个 replaceScene，换来的是干净得多的触摸处理。
class HistoryScene : public cocos2d::Scene {
public:
    static cocos2d::Scene* createScene();

    virtual bool init() override;

    CREATE_FUNC(HistoryScene);

private:
    void buildRows();
    void toggle(int index);
    void applyScroll(float delta);
    void clampScroll();
    void onBack();

    // 一行的高度：折叠时就是表头，展开时加上正文。
    float rowHeight(int index) const;

    cocos2d::ClippingNode* _clip = nullptr;
    cocos2d::Node* _content = nullptr;

    // 每条记录展开与否。它不进存档：重启之后所有条目收回折叠态，
    // 那一屏的默认形态本来就是「一行一个结果」。
    std::vector<bool> _expanded;

    float _viewW = 0.0f;
    float _viewH = 0.0f;
    float _contentH = 0.0f;
    float _scroll = 0.0f;

    // 触摸追踪：用来区分「拖动列表」和「点一行」。
    cocos2d::Vec2 _touchStart;
    cocos2d::Vec2 _touchLast;
    bool _dragging = false;
};
