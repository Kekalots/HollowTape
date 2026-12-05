#pragma once

#include "cocos2d.h"

#include <string>
#include <vector>

// 深潜地图。一张手工画的分叉图，从上往下十一层，末段合流到一家商店再进首领。
//
// 这一版和前几版最大的区别是「地图上有字」这件事被收回去了：
// 上一版每个节点右边都挂着「名字 · 类型」和一行敌人预告，单线时还能看，
// 一旦同一层横排三个节点，那些字就会互相压住、还会盖到连线。
// 所以现在圆点里只留一个单字（战 / 备 / 精 / 店 / 首），
// 名字只贴在「此刻能去的那几个」右边，完整信息统一挪到最底下一行。
class MapScene : public cocos2d::Scene {
public:
    static cocos2d::Scene* createScene();

    virtual bool init() override;

    CREATE_FUNC(MapScene);

private:
    void selectNode(int index);

    void setStatus(const std::string& text, const cocos2d::Color3B& color);

    // 鼠标停到某个节点上时，把详情写进状态行；传 -1 表示移开了。
    void describeNode(int index);

    void restoreStatus();

    void openDeck();

    cocos2d::Label* _statusLabel = nullptr;
    cocos2d::DrawNode* _hoverRing = nullptr;

    // 没有悬停时状态行该显示什么。悬停是临时占用，移开要能原样还回去 ——
    // 所以把「默认那句话」和颜色存下来，而不是靠 reinit 整个场景。
    std::string _idleText;
    cocos2d::Color3B _idleColor = cocos2d::Color3B::WHITE;

    int _hoverNode = -1;
    bool _busy = false;
};
