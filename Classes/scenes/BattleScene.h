#pragma once

#include "cocos2d.h"
#include "core/Battle.h"

#include <memory>
#include <string>
#include <vector>

// 联机会话前置声明：头文件只存指针，实现文件再 include 完整定义。
namespace ht {
namespace coop {
class CoopSession;
}
}  // namespace ht

// 一个敌人的全部视图节点。放在头文件里是因为 BattleScene 要持有一组。
struct FoeView {
    cocos2d::Node* root = nullptr;
    cocos2d::DrawNode* frame = nullptr;
    cocos2d::Sprite* portrait = nullptr;
    cocos2d::Label* nameLabel = nullptr;
    cocos2d::Label* hpLabel = nullptr;
    cocos2d::Label* intentLabel = nullptr;
    cocos2d::Label* stateLabel = nullptr;
    cocos2d::Label* previewLabel = nullptr;
};

class BattleScene : public cocos2d::Scene {
public:
    static BattleScene* create(int nodeIndex);
    // 联机双人战斗入口：从 CoopContext 取出会话，双方各自渲染同一个 Battle。
    static BattleScene* createCoop();

    bool init(int nodeIndex);
    bool initCoop();

    virtual void update(float dt) override;

private:
    void buildFrame();
    void buildFoes();
    void buildRelics();
    void rebuildHand();
    void layoutHand();
    void applyTargetingVisuals();
    void refreshStatus();
    void refreshFoes();
    void drawFoeFrame(FoeView& view, const ht::EnemyState& foe, bool targetable);

    cocos2d::Node* createCardNode(const ht::CardDef& card, int index);
    void onCardClicked(int index);
    void onEnemyClicked(int index);
    void resolveCard(int handIndex, int target);
    void cancelTargeting();
    void onEndTurn();
    void onRetreatClicked();
    void playEvents();
    void floatText(const std::string& text,
                   const cocos2d::Vec2& pos,
                   const cocos2d::Color3B& color,
                   float delay = 0.0f,
                   float anchorX = 0.5f);
    void finishBattle();

    // 单人模式：_battle 由 _ownedBattle 持有；联机模式：_battle 指向会话里的
    // 共享 Battle（会话持有，这里不负责释放），_ownedBattle 为空。
    std::unique_ptr<ht::Battle> _ownedBattle;
    ht::Battle* _battle = nullptr;
    int _nodeIndex = 0;
    int _depth = 1;
    std::string _nodeName;
    bool _busy = false;
    bool _ended = false;
    bool _confirmingRetreat = false;

    // 联机状态。单人模式 _session 为 nullptr、_myIndex 恒 0。
    ht::coop::CoopSession* _session = nullptr;
    int _myIndex = 0;

    // 正在等待选择目标的手牌下标，-1 表示不在选目标状态。
    int _pendingCard = -1;
    float _handScale = 1.0f;

    cocos2d::Size _visible;
    cocos2d::Vec2 _origin;
    cocos2d::Vec2 _center;

    cocos2d::Label* _hpLabel = nullptr;
    cocos2d::Label* _blockLabel = nullptr;
    cocos2d::Label* _energyLabel = nullptr;
    cocos2d::Label* _comboLabel = nullptr;
    // 挽昼的「本场结算次数」。它不在任何一根资源条上，只能靠一行字读。
    cocos2d::Label* _emberLabel = nullptr;
    cocos2d::Label* _pileLabel = nullptr;
    cocos2d::Label* _turnLabel = nullptr;
    cocos2d::Label* _hintLabel = nullptr;
    cocos2d::Label* _relicTip = nullptr;
    cocos2d::Label* _resultLabel = nullptr;
    cocos2d::Label* _resultSubLabel = nullptr;
    cocos2d::Node* _retreatButton = nullptr;
    // 联机时显示对方 HP / 状态的一行字。
    cocos2d::Label* _allyLabel = nullptr;

    std::vector<FoeView> _foeViews;
    std::vector<cocos2d::Node*> _cardNodes;
};
