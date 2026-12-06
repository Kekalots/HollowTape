#pragma once

#include "cocos2d.h"

#include <functional>
#include <string>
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

    void buildChoice();
    void buildRelic();
    void buildForge();

    // 一块 380×240 的选项面板，返回的 Node 以左下角为原点。
    cocos2d::Node* makePanel(float cx,
                             const std::string& title,
                             const std::string& line1,
                             const std::string& line2,
                             bool enabled,
                             const cocos2d::Color4F& accent,
                             const std::function<void()>& onClick);

    // 切换这一屏显示哪一层，并同时挂起 / 恢复触摸。
    //
    // 只 setVisible 会把点击漏给下层：引擎的触摸分发不看节点可见性
    // （EventDispatcher 只过滤 paused），而邦布面板和「领一只邦布」
    // 那块选项是叠在一起摆的 —— 点一下会同时触发「打开面板」和
    // 「选中第一只」，表现就是点一下就白得一只邦布，二选一界面压根不出现。
    //
    // 三层互斥，不是「这个开那个关」：进锻打时两个面板层都必须停掉，
    // 只写 if/else 会有一边被 resume 回来，那层看不见，监听却是活的。
    void setMode(Mode mode);

    void openRelic();
    void pickRelic(int index);
    void openForge();
    void leave();

    void close(const std::string& message, const cocos2d::Color3B& color);
    void setHint(const std::string& text, const cocos2d::Color3B& color);

    int _nodeIndex = 0;
    Mode _mode = Mode::Choice;
    bool _busy = false;

    // 邦布层被打开的时刻。选中的回调要等过了这个时刻 0.25 秒才认，
    // 用来挡掉「打开这一下」本身顺着 dispatch 列表落到面板上的那一次触摸。
    float _relicOpenedAt = 0.0f;

    // 这一格抽出来的两只邦布。空 = 八只已经全拿到了。
    std::vector<std::string> _relics;

    cocos2d::Node* _choiceLayer = nullptr;
    cocos2d::Node* _relicLayer = nullptr;
    ht::DeckList* _forge = nullptr;
    cocos2d::Label* _hint = nullptr;
};
