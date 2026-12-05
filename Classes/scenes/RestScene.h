#pragma once

#include "cocos2d.h"

#include <functional>
#include <string>
#include <vector>

// 整备点。跨过一个整备节点时，玩家二选一：
//   左「静修」—— 按节点配置恢复生命
//   右「锻打」—— 把牌组里的任意一张牌换成它的升级形态
//
// 为什么必须二选一，而不是「先回血再升级」：
// 如果两个都给，整备点就变成了纯粹的白送，玩家不需要做任何判断；
// 一旦要选，它就成了一个真正的决策 —— 血还够就换一张牌，血不够就只能认痛。
class RestScene : public cocos2d::Scene {
public:
    static cocos2d::Scene* createScene(int nodeIndex);

    virtual bool init() override;

private:
    enum class Mode {
        Choice,   // 左回血 / 右锻打
        Forge,    // 牌组列表，选一张锻。单向：进来就没有返回，锻完这一格结束
    };

    void buildChoice();
    void buildForge();

    // 一块 400×300 的选项面板，返回的 Node 以左下角为原点。
    cocos2d::Node* makePanel(float centerX,
                             const std::string& title,
                             const std::string& line1,
                             const std::string& line2,
                             bool enabled,
                             const cocos2d::Color4F& accent,
                             const std::function<void()>& onClick);

    void chooseRest();
    void openForge();
    void clickRow(int deckIndex);
    void confirmForge(int deckIndex);

    // 把第 index 行的文字刷成牌组当前的真实状态（未锻 / 已锻）。
    void refreshRow(int deckIndex);

    void finish(const std::string& message, const cocos2d::Color3B& color);
    void setHint(const std::string& text, const cocos2d::Color3B& color);

    // 牌组下标 → 这一行的左下角。布局参数集中在这里，
    // 画框、摆字、判点击都走同一个函数，改行高不会三处对不上。
    cocos2d::Vec2 rowOrigin(int deckIndex) const;
    void redrawRows();

    int _nodeIndex = 0;
    Mode _mode = Mode::Choice;
    bool _busy = false;
    bool _forgeBuilt = false;

    int _deckCount = 0;
    int _rowsPerCol = 1;
    int _pending = -1;          // 第一次点中的牌组下标，-1 表示没选

    cocos2d::Node* _choiceLayer = nullptr;
    cocos2d::Node* _forgeLayer = nullptr;

    // 两屏各有一条提示。setHint 按当前模式选一条写，
    // 否则从锻打界面退回选择界面后，提示会写进那条已经隐藏的标签里。
    cocos2d::Label* _choiceHint = nullptr;
    cocos2d::Label* _forgeHint = nullptr;

    cocos2d::DrawNode* _rowBg = nullptr;

    std::vector<cocos2d::Label*> _rowNames;
    std::vector<cocos2d::Label*> _rowDeltas;
};
