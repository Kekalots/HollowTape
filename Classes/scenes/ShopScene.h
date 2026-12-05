#pragma once

#include "cocos2d.h"
#include "core/Economy.h"

#include <cstdint>
#include <string>
#include <vector>

// 集散所。地图上唯一一个「不用打架、也不用赌」的节点。
//
// 它和三选一奖励是互补的两种体验 —— 奖励给的是运气，商店给的是选择。
// 少了商店，玩家整局都在等「下一轮掉什么」；有了商店，构筑才第一次变成主动行为。
//
// 四项服务，对应构筑的四种动作：
//   买牌 —— 加一张想要的
//   刷新 —— 换一批看看有没有更好的
//   删牌 —— 把不想要的拿掉（和加牌同样重要，牌组越薄核心牌越容易抽到）
//   买遗物 —— 买一条永久规则，比一张牌更耐用
class ShopScene : public cocos2d::Scene {
public:
    static cocos2d::Scene* createScene(int nodeIndex);

    virtual bool init() override;

private:
    // 一个货位。卡面和遗物块共用这套结构 —— 它们只是内容不同，
    // 「压暗 / 标价 / 售罄」这三件事的形状是一样的。
    struct Slot {
        cocos2d::Node* root = nullptr;
        cocos2d::Node* body = nullptr;
        cocos2d::Label* price = nullptr;
        cocos2d::Label* sold = nullptr;
    };

    void buildSlots();
    void buildCardSlot(int index);
    void buildRelicSlot(int index);
    void clearSlot(Slot& slot);
    void markSold(Slot& slot);

    void buy(int index);
    void buyRelic(int index);
    void reroll();
    void openRemoval();
    void openDeck();
    void leave();

    void refreshHeader();
    void refreshAffordability();
    void setHint(const std::string& text, const cocos2d::Color3B& color);

    int _nodeIndex = 0;
    bool _busy = false;
    int _rerollCount = 0;
    std::uint32_t _seed = 0;

    // 这一局玩的是谁。付费刷新时还要按同一套牌池重抽，
    // 存成成员就不用每次回 RunContext 再问一遍。
    ht::CharacterId _owner = ht::CharacterId::None;

    // 竖向条带的位置，在 init 里按「设计画面底边」算一次（baseY + 常量）。
    // 写死成 720 高的绝对值也能跑，但窗口一变高，整条竖轴就会贴着屏幕下沿。
    float _bandCardY = 0.0f;
    float _bandPriceY = 0.0f;
    float _bandServiceY = 0.0f;
    float _bandRelicY = 0.0f;

    std::vector<ht::ShopItem> _stock;
    std::vector<ht::ShopItem> _relicStock;
    std::vector<Slot> _slots;
    std::vector<Slot> _relicSlots;
    std::vector<bool> _sold;
    std::vector<bool> _relicSold;

    cocos2d::Label* _coinLabel = nullptr;
    cocos2d::Label* _deckLabel = nullptr;
    cocos2d::Label* _hintLabel = nullptr;
};
