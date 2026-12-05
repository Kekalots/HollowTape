#pragma once

#include "cocos2d.h"

#include <functional>
#include <string>
#include <vector>

// 牌组查看层。整屏盖住，把「这一局到底带了多少张、都是什么」一次摊开。
//
// 存在的理由很实际：牌组是玩家唯一能主动构筑的东西，但主界面只有一个数字。
// 数字变大变小时玩家感觉不到「我删掉了一张斩击」，只看到 12 变成 11。
//
// onPick 为空 = 纯查看，点空白关闭。
// onPick 非空 = 选择模式，点一张牌选中、再点一次确认，回调牌组里的原下标。
class DeckOverlay : public cocos2d::Layer {
public:
    static DeckOverlay* create(const std::vector<std::string>& deck,
                               const std::string& title,
                               const std::function<void(int)>& onPick);

    bool initOverlay(const std::vector<std::string>& deck,
                     const std::string& title,
                     const std::function<void(int)>& onPick);

private:
    void close();

    // 渲染顺序 → 牌组原下标。按品质降序排，但绝不重排真实牌组：
    // 删牌要按下标删，顺序一旦错位就会删掉另一张。
    std::vector<int> _order;
    std::vector<cocos2d::Rect> _rects;

    std::function<void(int)> _onPick;
    int _picked = -1;
    bool _closing = false;

    cocos2d::DrawNode* _mark = nullptr;
    cocos2d::Label* _hint = nullptr;
};
