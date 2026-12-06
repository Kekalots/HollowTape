#include "scenes/StartScene.h"
#include "scenes/CharacterSelectScene.h"
#include "scenes/CoopLobbyScene.h"
#include "scenes/HistoryScene.h"
#include "scenes/MapScene.h"
#include "scenes/RunContext.h"
#include "ui/UIKit.h"
#include "ui/Theme.h"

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

    const Size visible = Director::getInstance()->getVisibleSize();
    const Vec2 origin = Director::getInstance()->getVisibleOrigin();
    const Vec2 center(origin.x + visible.width * 0.5f,
                      origin.y + visible.height * 0.5f);

    auto* bg = LayerGradient::create(Theme::kBgTop, Theme::kBgBottom);
    bg->setContentSize(visible);
    addChild(bg, -1);

    auto* title = UIKit::label("空洞磁带", 76, Color3B(232, 236, 244));
    title->setPosition(Vec2(center.x, center.y + 220.0f));
    addChild(title);

    auto* subtitle = UIKit::label("深潜委托", 30, Color3B(112, 126, 148));
    subtitle->setPosition(Vec2(center.x, center.y + 152.0f));
    addChild(subtitle);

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
                                run.currentFloor() + 1, ht::kMapFloorCount, nextName.c_str()), 24,
            Color3B(148, 200, 208));
        saveInfo->setPosition(Vec2(center.x, center.y + 78.0f));
        addChild(saveInfo);

        // 「已走几关」比「进度 x / 总数」有意义：分叉图上不可能走完全部节点，
        // 23 个节点里走到的永远是其中一条路上的 11 个。
        auto* saveDetail = UIKit::label(
            StringUtils::format("已走 %d 关　·　HP %d / %d　·　牌组 %d 张　·　¥ %d",
                                run.stepsTaken(),
                                run.hp(), run.maxHp(),
                                static_cast<int>(run.deck().size()),
                                run.coins()),
            20, Color3B(96, 108, 124));
        saveDetail->setPosition(Vec2(center.x, center.y + 40.0f));
        addChild(saveDetail);

        auto* resumeButton = UIKit::textButton("继续深潜", Size(320.0f, 74.0f), []() {
            Director::getInstance()->replaceScene(MapScene::createScene());
        });
        resumeButton->setPosition(Vec2(center.x, center.y - 40.0f));
        addChild(resumeButton);

        _newRunButton = UIKit::textButton("开始新的深潜", Size(320.0f, 58.0f), [this]() {
            onNewRunClicked();
        });
        _newRunButton->setPosition(Vec2(center.x, center.y - 134.0f));
        addChild(_newRunButton);

        _hintLabel = UIKit::label("", 18, Color3B(150, 96, 96));
        _hintLabel->setPosition(Vec2(center.x, center.y - 190.0f));
        addChild(_hintLabel);
    } else {
        auto* startButton = UIKit::textButton("开始潜航", Size(320.0f, 74.0f), []() {
            // 先选人再开局。牌组、音擎、发牌池全都由角色决定，
            // 所以这里不能直接 beginNewRun —— 那是「先上车再决定上哪辆车」。
            Director::getInstance()->replaceScene(CharacterSelectScene::createScene());
        });
        startButton->setPosition(Vec2(center.x, center.y - 10.0f));
        addChild(startButton);

        auto* tip = UIKit::label("进入空洞后无法回头，死亡即失去本次记录", 18,
                                 Color3B(88, 98, 112));
        tip->setPosition(Vec2(center.x, center.y - 110.0f));
        addChild(tip);
    }

    // 联机入口。和单机是两条独立流程：联机不碰存档，所以和「有没有存档」无关，
    // 放在两屏都有的固定位置。加入方默认连本机（双开自测）；局域网对战在
    // 运行目录放一个 host_ip.txt、第一行写房主 IP 即可（见 README「双人联机」）。
    auto* hostButton = UIKit::textButton("创建联机房间", Size(260.0f, 58.0f), []() {
        Director::getInstance()->replaceScene(
            CoopLobbyScene::createHostScene(CoopContext::kCoopPort));
    });
    hostButton->setPosition(Vec2(center.x - 150.0f, center.y - 280.0f));
    addChild(hostButton);

    auto* joinButton = UIKit::textButton("加入联机房间", Size(260.0f, 58.0f), []() {
        Director::getInstance()->replaceScene(
            CoopLobbyScene::createJoinScene(CoopContext::hostIpOverride("127.0.0.1"),
                                            CoopContext::kCoopPort));
    });
    joinButton->setPosition(Vec2(center.x + 150.0f, center.y - 280.0f));
    addChild(joinButton);

    auto* version = UIKit::label("v0.3  ·  cocos2d-x 4.0  ·  F11 全屏", 18, Color3B(64, 72, 86));
    version->setPosition(Vec2(center.x, origin.y + 34.0f));
    addChild(version);

    // 历史记录入口放右上角：它是「回头看」的东西，不参与「现在要不要开一局」
    // 这个决定，所以不该挤在屏幕中间那两颗按钮旁边。
    // 有没有存档都在这儿 —— 记录和存档是两回事，刚通关的人正是最想翻它的时候。
    auto* historyButton = UIKit::textButton("深潜记录", Size(168.0f, 46.0f), []() {
        Director::getInstance()->replaceScene(HistoryScene::createScene());
    });
    historyButton->setPosition(Vec2(origin.x + visible.width - 118.0f,
                                    origin.y + visible.height - 46.0f));
    addChild(historyButton, 5);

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
