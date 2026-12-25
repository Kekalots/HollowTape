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
    // 挨打时铺满整个框闪一下的那层。用 LayerColor 而不是 DrawNode：
    // DrawNode 的顶点色是自己画的，Node::setOpacity / FadeTo 对它不起作用。
    cocos2d::Node* flash = nullptr;
};

// 玩家自己的角色框。摆在左侧状态栏和敌人之间，比敌人框大一圈 ——
// 「你在这头，它们在那头」这件事得有个实体，否则中间那块空地读起来是空的。
struct PlayerView {
    cocos2d::Node* root = nullptr;
    cocos2d::DrawNode* frame = nullptr;
    cocos2d::Sprite* portrait = nullptr;
    cocos2d::Label* nameLabel = nullptr;
    // 框上方那根长血条：一个 DrawNode 铺底槽和填充，一个 Label 叠数字。
    cocos2d::DrawNode* bar = nullptr;
    cocos2d::Label* hpText = nullptr;
    // 掉血时整框泛红闪一下。
    cocos2d::Node* flash = nullptr;
    // 倒下之后盖在整框上的暗罩。不直接给立绘 setColor：没有立绘时有剪影占位，
    // 两条路都要变暗，一层罩子两边都管。
    cocos2d::LayerColor* downVeil = nullptr;
    // 暗罩之上那两个字。中央那句红字会淡出，框里这个不会 ——
    // 任何时候看一眼角色框就知道他还站不站得住。
    cocos2d::Label* downMark = nullptr;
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
    void buildPlayer();
    void buildRelics();
    void rebuildHand();
    void layoutHand();
    void applyTargetingVisuals();
    void refreshStatus();
    void refreshFoes();
    void drawFoeFrame(FoeView& view, const ht::EnemyState& foe, bool targetable);
    // 血条重画。血量变了才需要调，跟 refreshFoes 那种每帧都跑的不是一回事。
    void refreshPlayerBar();
    // 受击反馈：整框闪一下。delay 用来跟飘字对齐，多段伤害才不会齐闪。
    void flashPlayer(float delay);
    void flashFoe(int index, float delay);

    cocos2d::Node* createCardNode(const ht::CardDef& card, int index);
    void onCardClicked(int index);
    void onEnemyClicked(int index);
    void resolveCard(int handIndex, int target);
    void presentCard(int handIndex, const std::string& playedId, ht::Keyword playedKeyword);
    void cancelTargeting();
    void onEndTurn();
    void onRetreatClicked();
    void playEvents();
    // 联机里自己倒下：红字提示一次（随后淡出），并把整条操作链关掉。
    void showPlayerDown();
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
    // 访客收到确认时手牌可能已经换位，保留出手时的动画、音效信息。
    int _submittedIndex = -1;
    std::string _submittedId;
    ht::Keyword _submittedKeyword = ht::Keyword::None;
    float _handScale = 1.0f;

    cocos2d::Size _visible;
    cocos2d::Vec2 _origin;
    cocos2d::Vec2 _center;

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
    // 结束回合。联机时自己收手后要改成「等待队友…」——不然按钮还在那儿摆着，
    // 玩家会反复点，只能从「牌全灰了」猜出自己已经结束过了。
    cocos2d::Node* _endTurnButton = nullptr;
    // 联机时显示对方 HP / 状态的一行字。
    cocos2d::Label* _allyLabel = nullptr;
    // 「你已倒下 · 队友仍在战斗」。只在联机里弹出一次，然后自己淡出。
    cocos2d::Label* _downLabel = nullptr;
    bool _downShown = false;

    std::vector<FoeView> _foeViews;
    PlayerView _player;
    std::vector<cocos2d::Node*> _cardNodes;
};
