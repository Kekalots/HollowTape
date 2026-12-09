#include "scenes/StartScene.h"
#include "scenes/CharacterSelectScene.h"
#include "scenes/CoopLobbyScene.h"
#include "scenes/HistoryScene.h"
#include "scenes/MapScene.h"
#include "scenes/RunContext.h"
#include "ui/UIKit.h"
#include "ui/Theme.h"
#include "audio/AudioManager.h"

#include "coop/CoopContext.h"

#include "core/MapData.h"

USING_NS_CC;

Scene* StartScene::createScene() {
    return StartScene::create();
}

bool StartScene::init() {
    if (!Scene::init()) {
        return false;
    }

    AudioManager::playBgm(AudioManager::Bgm::Menu);

    const Size visible = Director::getInstance()->getVisibleSize();
    const Vec2 origin = Director::getInstance()->getVisibleOrigin();
    const float top = origin.y + visible.height;
    const float right = origin.x + visible.width;
    const float panelX = right - 442.0f;
    const float panelCenter = panelX + 194.0f;
    const float inset = panelX + 32.0f;

    UIKit::addBackdrop(this, origin, visible, UIKit::Backdrop::Street, 255);

    auto* frame = DrawNode::create();
    UIKit::drawCutPanel(frame, Vec2(panelX, origin.y + 94.0f), Size(388.0f, 546.0f),
                        Color4F(0.045f, 0.06f, 0.07f, 0.96f), Theme::kPanelStroke, 27.0f);
    frame->drawSolidRect(Vec2(inset, top - 143.0f),
                         Vec2(inset + 62.0f, top - 140.0f), Theme::kPrimaryFill);
    frame->drawSegment(Vec2(inset, origin.y + 338.0f), Vec2(inset + 324.0f, origin.y + 338.0f),
                       0.6f, Theme::kPanelStroke);
    frame->drawSegment(Vec2(origin.x + 68.0f, origin.y + 78.0f),
                       Vec2(origin.x + 305.0f, origin.y + 78.0f),
                       2.0f, Theme::kPrimaryFill);
    addChild(frame, -1);

    auto* title = UIKit::label("空洞磁带", 84, Theme::kTextPrimary);
    title->enableOutline(Color4B(10, 13, 12, 255), 4);
    title->setAnchorPoint(Vec2(0.0f, 0.5f));
    title->setPosition(Vec2(origin.x + 65.0f, origin.y + 157.0f));
    addChild(title);

    auto* wordmark = Label::createWithSystemFont("HOLLOW TAPE", "Arial Black", 25.0f);
    wordmark->setColor(Theme::kAccent);
    wordmark->enableOutline(Color4B(10, 13, 12, 255), 2);
    wordmark->setAnchorPoint(Vec2(0.0f, 0.5f));
    wordmark->setPosition(Vec2(origin.x + 69.0f, origin.y + 104.0f));
    addChild(wordmark);

    auto* heading = UIKit::label("深潜委托", 34, Theme::kTextPrimary);
    heading->setAnchorPoint(Vec2(0.0f, 0.5f));
    heading->setPosition(Vec2(inset, top - 119.0f));
    addChild(heading);

    const bool resumable = RunContext::hasRun();

    if (resumable) {
        const ht::RunState& run = RunContext::run();
        const std::vector<ht::MapNode>& nodes = ht::mapNodes();

        // 分叉图之后「下一站」不再唯一：可能是一个正停在门口的关卡，
        // 也可能是一个有三条路的路口。这两种情况说的话不一样，
        // 否则会在路口写成「下一站 某关」，而其实玩家还没选。
        std::string nextName;
        const int pending = run.pendingNode();
        const std::vector<int> options = run.nextOptions();
        if (pending >= 0 && pending < static_cast<int>(nodes.size())) {
            nextName = StringUtils::format("%s（%s · 进行中）",
                                           nodes[pending].name.c_str(),
                                           nodes[pending].kindLabel());
        } else if (options.size() == 1) {
            const int only = options.front();
            nextName = StringUtils::format("%s（%s）",
                                           nodes[only].name.c_str(),
                                           nodes[only].kindLabel());
        } else if (options.size() > 1) {
            nextName = StringUtils::format("岔路口 · %d 条路可选",
                                           static_cast<int>(options.size()));
        } else {
            nextName = "深层裂隙";
        }

        auto* saveInfo = UIKit::label(
            StringUtils::format("第 %d / %d 层　·　下一站 %s",
                                run.currentFloor() + 1, ht::kMapFloorCount, nextName.c_str()), 18,
            Theme::kTextPrimary);
        saveInfo->setAnchorPoint(Vec2(0.0f, 0.5f));
        saveInfo->setPosition(Vec2(inset, top - 170.0f));
        const float infoWidth = saveInfo->getContentSize().width;
        if (infoWidth > 324.0f) {
            saveInfo->setScale(324.0f / infoWidth);
        }
        addChild(saveInfo);

        // 「已走几关」比「进度 x / 总数」有意义：分叉图上不可能走完全部节点，
        // 23 个节点里走到的永远是其中一条路上的 11 个。
        auto* saveDetail = UIKit::label(
            StringUtils::format("已走 %d 关　·　HP %d / %d　·　牌组 %d 张　·　¥ %d",
                                run.stepsTaken(),
                                run.hp(), run.maxHp(),
                                static_cast<int>(run.deck().size()),
                                run.coins()),
            15, Theme::kTextSecondary);
        saveDetail->setAnchorPoint(Vec2(0.0f, 0.5f));
        saveDetail->setPosition(Vec2(inset, top - 200.0f));
        addChild(saveDetail);

        auto* resumeButton = UIKit::textButton("继续深潜", Size(324.0f, 60.0f), []() {
            Director::getInstance()->replaceScene(MapScene::createScene());
        }, UIKit::ButtonStyle::Primary);
        resumeButton->setPosition(Vec2(panelCenter, top - 250.0f));
        addChild(resumeButton);

        _newRunButton = UIKit::textButton("开始新的深潜", Size(324.0f, 46.0f), [this]() {
            onNewRunClicked();
        });
        _newRunButton->setPosition(Vec2(panelCenter, top - 314.0f));
        addChild(_newRunButton);

        _hintLabel = UIKit::label("", 15, Color3B(255, 160, 124));
        _hintLabel->setPosition(Vec2(panelCenter, top - 357.0f));
        addChild(_hintLabel);
    } else {
        auto* startButton = UIKit::textButton("开始潜航", Size(324.0f, 66.0f), []() {
            // 先选人再开局。牌组、音擎、发牌池全都由角色决定，
            // 所以这里不能直接 beginNewRun —— 那是「先上车再决定上哪辆车」。
            AudioManager::playCassetteStart();
            Director::getInstance()->replaceScene(CharacterSelectScene::createScene());
        }, UIKit::ButtonStyle::Primary);
        startButton->setPosition(Vec2(panelCenter, top - 233.0f));
        addChild(startButton);

        auto* tip = UIKit::label("选择代理人，沿分支路线前往空洞深处。", 16,
                                 Theme::kTextSecondary);
        tip->setPosition(Vec2(panelCenter, top - 297.0f));
        addChild(tip);
    }

    auto* coopTitle = UIKit::label("局域网协作", 18, Theme::kTextSecondary);
    coopTitle->setAnchorPoint(Vec2(0.0f, 0.5f));
    coopTitle->setPosition(Vec2(inset, origin.y + 308.0f));
    addChild(coopTitle);

    auto* hostButton = UIKit::textButton("创建房间", Size(154.0f, 53.0f), []() {
        Director::getInstance()->replaceScene(
            CoopLobbyScene::createHostScene(CoopContext::kCoopPort));
    });
    hostButton->setPosition(Vec2(panelCenter - 85.0f, origin.y + 258.0f));
    addChild(hostButton);

    auto* joinButton = UIKit::textButton("加入房间", Size(154.0f, 53.0f), []() {
        Director::getInstance()->replaceScene(
            CoopLobbyScene::createJoinScene(CoopContext::hostIpOverride("127.0.0.1"),
                                            CoopContext::kCoopPort));
    });
    joinButton->setPosition(Vec2(panelCenter + 85.0f, origin.y + 258.0f));
    addChild(joinButton);

    auto* historyButton = UIKit::textButton("深潜记录", Size(324.0f, 50.0f), []() {
        Director::getInstance()->replaceScene(HistoryScene::createScene());
    });
    historyButton->setPosition(Vec2(panelCenter, origin.y + 191.0f));
    addChild(historyButton, 5);

    auto* fullscreen = UIKit::label("F11 全屏", 16, Theme::kTextMuted);
    fullscreen->setPosition(Vec2(panelCenter, origin.y + 137.0f));
    addChild(fullscreen, 5);

    return true;
}

void StartScene::onNewRunClicked() {
    if (!_confirming) {
        _confirming = true;
        UIKit::setButtonText(_newRunButton, "确认放弃当前进度");
        if (_hintLabel) {
            _hintLabel->setString("再点一次，当前深潜记录将被清除");
        }

        // 放着不管就自己恢复，免得玩家误触第一步之后按钮一直是「确认」态。
        scheduleOnce([this](float) {
            _confirming = false;
            UIKit::setButtonText(_newRunButton, "开始新的深潜");
            if (_hintLabel) {
                _hintLabel->setString("");
            }
        }, 4.0f, "confirm-reset");
        return;
    }

    // 点下「确认放弃」就是同意放弃，删档在这一刻发生，不往后拖。
    // 拖到选人界面点「开始潜航」才删的话，他中途按返回，主界面还会装作
    // 「记录还在」—— 而这一屏问的本来就是要不要它。
    RunContext::abandonRun();
    Director::getInstance()->replaceScene(CharacterSelectScene::createScene());
}
