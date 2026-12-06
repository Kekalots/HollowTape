#pragma once

#include "cocos2d.h"

#include <functional>
#include <string>
#include <vector>

namespace ht {

class RunState;

// 牌组清单：整副牌摊成一行一行，点一下选中、再点一下确认。
//
// 两个用途共用这一套几何与交互 —— 换乘节点的「升级一张牌」和偶遇事件的
// 「忘掉一张牌」。长得一样，玩家不用重新学；改一次行高也只改这一处。
//
// 这一屏不判断「该不该进来」：牌组里有没有可锻的、删到下限没有，
// 由调用方在打开之前判好，并把原因写在选项面板上 ——
// 它只管摊开、选中、确认、交回来。
class DeckList : public cocos2d::Node {
public:
    enum class Action {
        Upgrade,   // 换成升级形态
        Remove,    // 从牌组里删掉一张
    };

    static DeckList* create(Action action, RunState& run,
                            const std::string& title, const std::string& subtitle);

    // 显示 / 隐藏，同时挂起 / 恢复触摸。
    //
    // 只 setVisible 挡不住点击：引擎的触摸分发不看节点可见性
    // （EventDispatcher 只过滤 target 被 pause 或 disabled），
    // 隐藏之后下面的选项面板照样会隔着这一屏接住点击。
    // 这一条在换乘节点上真出过事：邦布面板和「领一只邦布」重叠摆放，
    // 点一下就同时触发了「打开」和「选中第一只」。
    void setActive(bool on);
    bool active() const { return _active; }

    void setHint(const std::string& text, const cocos2d::Color3B& color);

    // 确认之后回调，参数是给提示行的一句话（「「斩棘」已锻成」）。
    void setOnDone(const std::function<void(const std::string&)>& cb) { _onDone = cb; }

    // 可选：给了就在右下角画一颗「返回」。
    // 不给就是单向承诺 —— 换乘点用它，和整备点的锻打同一条规矩：
    // 能退回选项屏的话，「升级还是邦布」就没有成本了。
    void setOnCancel(const std::function<void()>& cb);

private:
    bool init(Action action, RunState& run,
              const std::string& title, const std::string& subtitle);

    void buildTitle(const std::string& title, const std::string& subtitle);
    void buildRows();

    cocos2d::Vec2 rowOrigin(int deckIndex) const;
    void redrawRows();
    void refreshRow(int deckIndex);
    void clickRow(int deckIndex);
    void confirm(int deckIndex);

    Action _action = Action::Upgrade;
    RunState* _run = nullptr;
    bool _active = false;
    bool _busy = false;

    int _deckCount = 0;
    int _rowsPerCol = 1;
    int _pending = -1;          // 第一次点中的牌组下标，-1 表示没选

    cocos2d::DrawNode* _rowBg = nullptr;
    cocos2d::Label* _hint = nullptr;

    std::vector<cocos2d::Label*> _names;
    std::vector<cocos2d::Label*> _deltas;

    std::function<void(const std::string&)> _onDone;
    std::function<void()> _onCancel;
};

}
