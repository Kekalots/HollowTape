#pragma once

#include "cocos2d.h"

#include "core/CharacterTable.h"

#include <vector>

// 选人界面：三张立绘左中右排开，点一张，下面才出现这一位是谁、怎么玩。
//
// 只负责「选谁」和「开局」。开局要写的东西（起始牌组、起始音擎、存档）
// 全在 RunState::newRun 里 —— 这里多写一行，就等于多出一份会走样的规则。
class CharacterSelectScene : public cocos2d::Scene {
public:
    static cocos2d::Scene* createScene();

    virtual bool init() override;
    virtual void onEnter() override;

    CREATE_FUNC(CharacterSelectScene);

private:
    // 一张立绘卡。放在 struct 里而不是几个并列的 vector：
    // 选中的时候要对同一张卡的框、名字、描边一起改，分开存迟早会错位。
    struct Slot {
        cocos2d::Node* root = nullptr;
        cocos2d::DrawNode* frame = nullptr;
        cocos2d::Label* name = nullptr;
        cocos2d::Label* tag = nullptr;
        int index = 0;
    };

    void buildSlots();
    void buildDescription();
    void buildLibrary();
    void buildBangbooPanel();
    void select(int index);
    void redrawSlots();
    void startRun();

    void showLibrary(int index);
    void hideLibrary();

    void showBangboo();
    void hideBangboo();

    std::vector<Slot> _slots;
    std::vector<const ht::CharacterInfo*> _chars;
    int _selected = -1;
    bool _starting = false;

    cocos2d::Node* _descLayer = nullptr;
    cocos2d::Label* _descName = nullptr;
    cocos2d::Label* _descTitle = nullptr;
    cocos2d::Label* _descTag = nullptr;
    cocos2d::Label* _descBody = nullptr;
    cocos2d::Label* _descRelic = nullptr;
    cocos2d::Label* _hint = nullptr;
    cocos2d::Node* _startButton = nullptr;
    cocos2d::Node* _libraryButton = nullptr;
    cocos2d::Node* _bangbooButton = nullptr;

    // 牌库浏览。整层挂在场景最上面，自己吞触摸 —— 它盖住的东西不该还能点。
    cocos2d::Node* _libLayer = nullptr;
    cocos2d::Label* _libTitle = nullptr;
    cocos2d::Label* _libSub = nullptr;
    cocos2d::Node* _libCards = nullptr;

    // 邦布图鉴。和牌库是同一套开关逻辑，只是内容不随选谁变 ——
    // 八只邦布谁都能捡到，所以这一层在没选人之前也可以打开。
    cocos2d::Node* _bbLayer = nullptr;
    cocos2d::Node* _bbCards = nullptr;
};
