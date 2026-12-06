#include "scenes/CharacterSelectScene.h"

#include "scenes/MapScene.h"
#include "scenes/RunContext.h"
#include "scenes/StartScene.h"
#include "ui/CardView.h"
#include "ui/UIKit.h"
#include "ui/Theme.h"

#include "core/RelicTable.h"

#include <algorithm>
#include <new>
#include <string>
#include <vector>

USING_NS_CC;

namespace {

// 三张卡横排。980 = 300×3 + 40×2，正好在 1280 里居中留出两侧空白。
//
// 立绘是竖构图的原图，等比缩放不裁剪 —— 于是卡必须够高，图才不会缩成一张邮票。
// 卡高 396 里 328 给了图，剩下的留给名字和流派。
const float kPanelW = 300.0f;
const float kPanelH = 396.0f;
const float kPanelGap = 40.0f;
const float kPanelBottom = 224.0f;   // 面板底边到屏幕底的距离

// 立绘在面板里的可用区域（相对面板左下角）。
// 图的原始比例各不相同（叶瞬光那张更高），按 min 缩放，两侧留边而不是裁脸。
const float kArtX = 10.0f;
const float kArtY = 56.0f;
const float kArtW = 280.0f;
const float kArtH = 328.0f;

// 邦布图鉴：4 列 × 2 行，八只一屏放完。
//
// 卡面比牌库的卡矮一截，因为邦布卡上没有费用、没有数值区，
// 只有一张图、一个名字、一句效果 —— 照搬 138×186 会空出一大块。
// 卡宽 216 是为了让「单次对敌造成 30 点以上伤害后，追加 10 点真伤」
// 这种长句折成两行之后，两侧仍有 8px 内边距，而不是顶着卡沿。
const float kBbCardW = 216.0f;
const float kBbCardH = 244.0f;
const float kBbCardGapX = 20.0f;
const float kBbCardGapY = 20.0f;
const float kBbArtSize = 148.0f;     // 图区边长，正方形
const float kBbArtTop = 10.0f;       // 图区离卡片上沿
const float kBbNameY = 66.0f;        // 名字基线（相对卡片底边）
const float kBbTextTop = 46.0f;      // 效果说明第一行的上沿

// 每个流派的标识色。和战斗里飘字用的颜色是同一套：
// 失衡倒地是紫、烬痕是橙、连击是青 —— 选人界面就已经在教玩家认颜色了。
Color3B accentOf(ht::Keyword keyword) {    switch (keyword) {
        case ht::Keyword::Combo:   return Color3B(130, 226, 246);
        case ht::Keyword::Stagger: return Color3B(196, 150, 230);
        case ht::Keyword::Ember:   return Color3B(226, 138, 86);
        case ht::Keyword::None:
        case ht::Keyword::Count:   break;
    }
    return Color3B(196, 206, 218);
}

Color4F toColor4F(const Color3B& c) {
    return Color4F(c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, 1.0f);
}

// 图文件名。立绘是 res/portrait_xxx，邦布是 res/bangboo_xxx。
//
// 三种扩展名按顺序试：素材格式不受控，png 和 jpg 都得能用。
// 都不存在时返回空串，界面画一个占位框 —— 宁可让人看见「这里该有一张图」，
// 也不要因为缺文件直接崩在 Sprite::create 上。
std::string assetFile(const std::string& base) {
    if (base.empty()) {
        return std::string();
    }
    const char* exts[] = { ".png", ".jpg", ".jpeg" };
    for (const char* ext : exts) {
        const std::string path = "res/" + base + ext;
        if (FileUtils::getInstance()->isFileExist(path)) {
            return path;
        }
    }
    return std::string();
}

// 两个 label 拼成一行居中：左边是强调（名字 / 流派标签），右边是补充说明。
// 宽度当场从 label 上取，所以文案改长了也不用重算什么坐标 —— 唯一的手工数是 gap。
void layoutPair(Label* left, Label* right, float gap, float centerX, float y) {
    const float lw = left->getContentSize().width;
    const float rw = right->getContentSize().width;
    const float start = centerX - (lw + gap + rw) * 0.5f;
    left->setPosition(Vec2(start, y));
    right->setPosition(Vec2(start + lw + gap, y));
}

// 占位立绘：一块比卡底更暗的板 + 名字首字 + 一行小字。
// 有图的时候这段完全不执行，等素材到了不用改任何代码。
void addPlaceholderArt(cocos2d::Node* root, const std::string& name, const Color3B& accent) {
    auto* glyph = UIKit::label(name.substr(0, 3), 88, Color3B(58, 64, 74));
    glyph->setPosition(Vec2(kArtX + kArtW * 0.5f, kArtY + kArtH * 0.5f + 16.0f));
    root->addChild(glyph, 1);

    auto* tip = UIKit::label("立绘待补", 14, Color3B(72, 80, 92));
    tip->setPosition(Vec2(kArtX + kArtW * 0.5f, kArtY + kArtH * 0.5f - 56.0f));
    root->addChild(tip, 1);

    // 一条细的流派色横线，占位框不至于整块死灰。
    auto* bar = DrawNode::create();
    bar->drawSolidRect(Vec2(kArtX + kArtW * 0.5f - 34.0f, kArtY + 26.0f),
                       Vec2(kArtX + kArtW * 0.5f + 34.0f, kArtY + 28.0f),
                       toColor4F(accent));
    root->addChild(bar, 1);
}

// 打开 / 关闭一个全屏浮层。
//
// 这两句话必须成对出现，而且「先 resume 再建内容、先隐藏再 pause」的顺序不能反：
//   · 只 setVisible(false) 挡不住点击 —— 引擎的事件分发不看节点是否可见，
//     隐藏层里的按钮照样会被点到（之前牌库就是这么把点击吞掉的）；
//   · 反过来，在暂停状态下新建的监听器也是暂停状态，卡能看不能点。
// 于是统一收在这里，两个浮层都走这两条路。
void openOverlay(Node* layer) {
    if (layer == nullptr) {
        return;
    }
    Director::getInstance()->getEventDispatcher()
        ->resumeEventListenersForTarget(layer, true);
    layer->setVisible(true);
    layer->setOpacity(0);
    layer->runAction(FadeIn::create(0.14f));
}

void closeOverlay(Node* layer) {
    if (layer == nullptr) {
        return;
    }
    layer->stopAllActions();
    layer->setVisible(false);
    Director::getInstance()->getEventDispatcher()
        ->pauseEventListenersForTarget(layer, true);
}


}

Scene* CharacterSelectScene::createScene() {
    return CharacterSelectScene::create();
}

bool CharacterSelectScene::init() {
    if (!Scene::init()) {
        return false;
    }

    const Size visible = Director::getInstance()->getVisibleSize();
    const Vec2 origin = Director::getInstance()->getVisibleOrigin();
    const Vec2 center(origin.x + visible.width * 0.5f,
                      origin.y + visible.height * 0.5f);
    const float top = origin.y + visible.height;

    auto* bg = LayerGradient::create(Theme::kBgTop, Theme::kBgBottom);
    bg->setContentSize(visible);
    addChild(bg, -1);

    _chars = ht::playableCharacters();

    auto* title = UIKit::label("选择代理人", 42, Color3B(228, 234, 244));
    title->setPosition(Vec2(center.x, top - 40.0f));
    addChild(title, 5);

    auto* sub = UIKit::label("三位代理人，三套互不共享的牌组", 16, Color3B(108, 120, 138));
    sub->setPosition(Vec2(center.x, top - 76.0f));
    addChild(sub, 5);

    auto* back = UIKit::textButton("返回", Size(104.0f, 42.0f), []() {
        // 旧局在上一屏点「确认放弃」时就已经删掉了，返回不会把它变回来 ——
        // 退回主界面，那边只剩「开始潜航」。
        Director::getInstance()->replaceScene(StartScene::createScene());
    });
    back->setPosition(Vec2(origin.x + 72.0f, top - 46.0f));
    addChild(back, 5);

    buildSlots();
    buildDescription();
    buildLibrary();
    buildBangbooPanel();
    redrawSlots();

    return true;
}

void CharacterSelectScene::onEnter() {
    Scene::onEnter();

    // 刚进来时两个浮层都是关着的，把它们的监听挂起。
    //
    // 只靠 setVisible(false) 是挡不住的：引擎的事件分发
    // （EventDispatcher::dispatchTouchEventToListeners）只过滤
    // enabled / paused / registered，**不看节点是否可见**。
    // 于是隐藏层里的「关闭」按钮照样会被点到 —— 它和「查看牌库」
    // 是同一个坐标同一尺寸（都在 168×46），层级还更高，
    // 结果就是点击被它吞掉，然后执行一次本来就无效的 hideLibrary()。
    //
    // 放在 onEnter 而不是 init：Node::onEnter 会对每个节点调 resume()，
    // 把 init 里挂起的监听又放开，所以在 init 里 pause 等于白写。
    closeOverlay(_libLayer);
    closeOverlay(_bbLayer);
}

void CharacterSelectScene::buildSlots() {
    const Size visible = Director::getInstance()->getVisibleSize();
    const Vec2 origin = Director::getInstance()->getVisibleOrigin();

    const int count = std::min(static_cast<int>(_chars.size()), 3);
    const float totalW = kPanelW * static_cast<float>(count) +
                         kPanelGap * static_cast<float>(count > 0 ? count - 1 : 0);
    const float left = origin.x + (visible.width - totalW) * 0.5f;

    for (int i = 0; i < count; ++i) {
        const ht::CharacterInfo& info = *_chars[i];
        const Color3B accent = accentOf(info.keyword);
        const std::string displayName = ht::characterName(info.id);

        Slot slot;
        slot.index = i;

        auto* root = Node::create();
        root->setContentSize(Size(kPanelW, kPanelH));
        root->setAnchorPoint(Vec2(0.0f, 0.0f));
        root->setPosition(Vec2(left + static_cast<float>(i) * (kPanelW + kPanelGap),
                               origin.y + kPanelBottom));
        addChild(root, 2);

        auto* frame = DrawNode::create();
        root->addChild(frame, 0);

        const std::string file = assetFile(info.portrait);
        Sprite* art = file.empty() ? nullptr : Sprite::create(file);
        if (art != nullptr) {
            const Size tex = art->getContentSize();
            if (tex.width > 0.0f && tex.height > 0.0f) {
                // 等比缩放塞进框里，居中。宁可两侧留黑边，也不裁掉脸。
                const float scale = std::min(kArtW / tex.width, kArtH / tex.height);
                art->setScale(scale);
            }
            art->setPosition(Vec2(kArtX + kArtW * 0.5f, kArtY + kArtH * 0.5f));
            root->addChild(art, 1);
        } else {
            addPlaceholderArt(root, displayName, accent);
        }

        auto* name = UIKit::label(displayName, 21, Color3B(196, 206, 218));
        name->setPosition(Vec2(kPanelW * 0.5f, 34.0f));
        root->addChild(name, 2);

        auto* tag = UIKit::label(ht::keywordName(info.keyword), 13, Color3B(104, 114, 128));
        tag->setPosition(Vec2(kPanelW * 0.5f, 13.0f));
        root->addChild(tag, 2);

        auto* listener = EventListenerTouchOneByOne::create();
        listener->setSwallowTouches(true);
        listener->onTouchBegan = [root](Touch* touch, Event*) {
            const Vec2 local = root->convertToNodeSpace(touch->getLocation());
            return Rect(0.0f, 0.0f, kPanelW, kPanelH).containsPoint(local);
        };
        listener->onTouchEnded = [this, root, i](Touch* touch, Event*) {
            const Vec2 local = root->convertToNodeSpace(touch->getLocation());
            if (Rect(0.0f, 0.0f, kPanelW, kPanelH).containsPoint(local)) {
                select(i);
            }
        };
        Director::getInstance()->getEventDispatcher()
            ->addEventListenerWithSceneGraphPriority(listener, root);

        slot.root = root;
        slot.frame = frame;
        slot.name = name;
        slot.tag = tag;
        _slots.push_back(slot);
    }
}

void CharacterSelectScene::buildDescription() {
    const Size visible = Director::getInstance()->getVisibleSize();
    const Vec2 origin = Director::getInstance()->getVisibleOrigin();
    const Vec2 center(origin.x + visible.width * 0.5f,
                      origin.y + visible.height * 0.5f);

    _descLayer = Node::create();
    _descLayer->setCascadeOpacityEnabled(true);
    _descLayer->setVisible(false);
    addChild(_descLayer, 3);

    // 第一行：名字 + 身份头衔。两个字的名字和五个字的头衔并排，靠 layoutPair 居中。
    _descName = UIKit::label("", 28, Color3B(232, 238, 248));
    _descName->setAnchorPoint(Vec2(0.0f, 0.5f));
    _descLayer->addChild(_descName);

    _descTitle = UIKit::label("", 15, Color3B(140, 152, 168));
    _descTitle->setAnchorPoint(Vec2(0.0f, 0.5f));
    _descLayer->addChild(_descTitle);

    // 第二行：[流派] + 一句机制。标签跟着流派色，说明保持中性灰 ——
    // 一行里只有一个东西是彩色的，眼睛才知道先看哪儿。
    _descTag = UIKit::label("", 17, Color3B(196, 206, 218));
    _descTag->setAnchorPoint(Vec2(0.0f, 0.5f));
    _descLayer->addChild(_descTag);

    _descBody = UIKit::label("", 17, Color3B(158, 172, 190));
    _descBody->setAnchorPoint(Vec2(0.0f, 0.5f));
    _descLayer->addChild(_descBody);

    _descRelic = UIKit::label("", 14, Color3B(148, 138, 116));
    _descRelic->setPosition(Vec2(center.x, origin.y + 128.0f));
    _descLayer->addChild(_descRelic);

    // 没选人之前这里只有一句话。不摆一个灰掉的「开始」按钮 ——
    // 灰按钮只会让人点它，然后什么都没发生。
    _hint = UIKit::label("点选一位代理人", 18, Color3B(96, 108, 124));
    _hint->setPosition(Vec2(center.x, origin.y + 176.0f));
    addChild(_hint, 3);

    _startButton = UIKit::textButton("开始潜航", Size(260.0f, 52.0f), [this]() {
        startRun();
    });
    _startButton->setPosition(Vec2(center.x, origin.y + 62.0f));
    _startButton->setVisible(false);
    addChild(_startButton, 4);

    // 牌库入口放右下角，和居中的「开始潜航」拉开距离。
    // 这颗按钮是「看一眼」，不是「开局」—— 挨着主按钮迟早会有人点错。
    _libraryButton = UIKit::textButton("查看牌库", Size(168.0f, 46.0f), [this]() {
        if (_selected >= 0) {
            showLibrary(_selected);
        }
    });
    _libraryButton->setPosition(Vec2(origin.x + visible.width - 106.0f,
                                    origin.y + 62.0f));
    _libraryButton->setVisible(false);
    addChild(_libraryButton, 4);

    // 邦布图鉴入口放左下角，和牌库一左一右对称。
    //
    // 这一颗从进屏就亮着，不等选人 —— 它讲的是「这局能捡到什么」，
    // 和选谁无关；而且新玩家往往正是先想知道这个，再去挑角色。
    _bangbooButton = UIKit::textButton("查看邦布", Size(168.0f, 46.0f), [this]() {
        showBangboo();
    });
    _bangbooButton->setPosition(Vec2(origin.x + 106.0f, origin.y + 62.0f));
    addChild(_bangbooButton, 4);
}

void CharacterSelectScene::buildLibrary() {
    const Size visible = Director::getInstance()->getVisibleSize();
    const Vec2 origin = Director::getInstance()->getVisibleOrigin();
    const Vec2 center(origin.x + visible.width * 0.5f,
                      origin.y + visible.height * 0.5f);

    auto* layer = LayerColor::create(Color4B(6, 7, 10, 234),
                                     visible.width, visible.height);
    layer->setPosition(origin);
    layer->setVisible(false);
    addChild(layer, 20);
    _libLayer = layer;

    _libTitle = UIKit::label("", 34, Color3B(232, 238, 248));
    _libTitle->setPosition(Vec2(center.x, origin.y + 686.0f));
    layer->addChild(_libTitle);

    _libSub = UIKit::label("", 16, Color3B(112, 124, 140));
    _libSub->setPosition(Vec2(center.x, origin.y + 652.0f));
    layer->addChild(_libSub);

    _libCards = Node::create();
    layer->addChild(_libCards);

    // 关闭按钮放在右下角，和「查看牌库」是同一个位置 ——
    // 在哪儿打开就在哪儿关，手不用回去找。
    auto* close = UIKit::textButton("关闭", Size(168.0f, 46.0f), [this]() {
        hideLibrary();
    });
    close->setPosition(Vec2(origin.x + visible.width - 106.0f,
                            origin.y + 62.0f));
    layer->addChild(close);

    // 遮罩要自己吞触摸。不吞的话，牌库盖在角色卡上面，
    // 点一下「看牌库」的位置仍然会选中底下那张卡 —— 「看图」变成「换人」。
    // 隐藏时返回 false，事件照常往下传，否则整屏都点不动。
    auto* touch = EventListenerTouchOneByOne::create();
    touch->setSwallowTouches(true);
    touch->onTouchBegan = [this](Touch*, Event*) {
        return _libLayer != nullptr && _libLayer->isVisible();
    };
    Director::getInstance()->getEventDispatcher()
        ->addEventListenerWithSceneGraphPriority(touch, layer);

    // ESC 也能关。全屏层上找「关闭」按钮不如直接按键快。
    auto* key = EventListenerKeyboard::create();
    key->onKeyPressed = [this](EventKeyboard::KeyCode code, Event*) {
        if (code == EventKeyboard::KeyCode::KEY_ESCAPE &&
            _libLayer != nullptr && _libLayer->isVisible()) {
            hideLibrary();
        }
    };
    Director::getInstance()->getEventDispatcher()
        ->addEventListenerWithSceneGraphPriority(key, layer);
}

void CharacterSelectScene::buildBangbooPanel() {
    const Size visible = Director::getInstance()->getVisibleSize();
    const Vec2 origin = Director::getInstance()->getVisibleOrigin();
    const float centerX = origin.x + visible.width * 0.5f;

    auto* layer = LayerColor::create(Color4B(6, 7, 10, 234),
                                     visible.width, visible.height);
    layer->setPosition(origin);
    layer->setVisible(false);
    addChild(layer, 20);
    _bbLayer = layer;

    auto* title = UIKit::label("邦布图鉴", 34, Color3B(232, 238, 248));
    title->setPosition(Vec2(centerX, origin.y + 686.0f));
    layer->addChild(title);

    // 这句是给「八只都一样强」定调：不写「稀有」「强力」，
    // 否则玩家会按字面去找哪只更值钱，而这里八只是同一个等级。
    auto* sub = UIKit::label(
        "战场上捡到的八只　·　任意战斗都有机会遇到，精英与首领更常见",
        16, Color3B(112, 124, 140));
    sub->setPosition(Vec2(centerX, origin.y + 652.0f));
    layer->addChild(sub);

    _bbCards = Node::create();
    layer->addChild(_bbCards);

    // 关闭按钮和「查看邦布」同坐标：在哪儿打开就在哪儿关。
    auto* close = UIKit::textButton("关闭", Size(168.0f, 46.0f), [this]() {
        hideBangboo();
    });
    close->setPosition(Vec2(origin.x + 106.0f, origin.y + 62.0f));
    layer->addChild(close);

    // 遮罩自己吞触摸，理由和牌库一样：不吞的话点下去会选到底下那张立绘。
    auto* touch = EventListenerTouchOneByOne::create();
    touch->setSwallowTouches(true);
    touch->onTouchBegan = [this](Touch*, Event*) {
        return _bbLayer != nullptr && _bbLayer->isVisible();
    };
    Director::getInstance()->getEventDispatcher()
        ->addEventListenerWithSceneGraphPriority(touch, layer);

    auto* key = EventListenerKeyboard::create();
    key->onKeyPressed = [this](EventKeyboard::KeyCode code, Event*) {
        if (code == EventKeyboard::KeyCode::KEY_ESCAPE &&
            _bbLayer != nullptr && _bbLayer->isVisible()) {
            hideBangboo();
        }
    };
    Director::getInstance()->getEventDispatcher()
        ->addEventListenerWithSceneGraphPriority(key, layer);
}

void CharacterSelectScene::showBangboo() {
    if (_bbCards == nullptr) {
        return;
    }

    _bbCards->removeAllChildren();

    // 内容全部读遗物表，界面不抄数值：改一只邦布的数字，
    // 这一屏跟着变，不会出现「图鉴写 +1、实战给 +2」。
    // 只挑 owner == None 的 —— 音擎不带进来，它不是捡的，
    // 而且每个人只认自己那一件，摆在一起等于劝人去找别家的。
    std::vector<const ht::RelicDef*> bangboos;
    for (const ht::RelicDef& relic : ht::relicTable()) {
        if (!ht::isEngine(relic)) {
            bangboos.push_back(&relic);
        }
    }

    openOverlay(_bbLayer);

    const Size visible = Director::getInstance()->getVisibleSize();
    const Vec2 origin = Director::getInstance()->getVisibleOrigin();
    const float centerX = origin.x + visible.width * 0.5f;

    const int n = static_cast<int>(bangboos.size());
    const int perRow = 4;
    // 两行卡正好落在副标题（652）和左下角「关闭」（62）之间：
    // 上沿 624 留 28，下沿 116 留 54 —— 下面是按钮，宁可空得多一点。
    const float firstRowBottom = 380.0f;

    for (int i = 0; i < n; ++i) {
        const ht::RelicDef& relic = *bangboos[i];
        const int row = i / perRow;
        const int col = i % perRow;
        const int inRow = std::min(perRow, n - row * perRow);
        const float rowW = kBbCardW * static_cast<float>(inRow) +
                           kBbCardGapX * static_cast<float>(inRow - 1);
        const float left = centerX - rowW * 0.5f;

        auto* card = Node::create();
        card->setContentSize(Size(kBbCardW, kBbCardH));
        card->setAnchorPoint(Vec2(0.0f, 0.0f));
        card->setPosition(Vec2(left + static_cast<float>(col) * (kBbCardW + kBbCardGapX),
                               origin.y + firstRowBottom -
                                   static_cast<float>(row) * (kBbCardH + kBbCardGapY)));
        _bbCards->addChild(card);

        auto* plate = DrawNode::create();
        plate->drawSolidRect(Vec2(0.0f, 0.0f), Vec2(kBbCardW, kBbCardH),
                             Color4F(0.074f, 0.081f, 0.100f, 1.0f));
        plate->drawRect(Vec2(0.0f, 0.0f), Vec2(kBbCardW, kBbCardH),
                        Color4F(0.17f, 0.19f, 0.22f, 1.0f));
        // 顶沿一条暖色细线：八只同一个等级，用同一条线把它们框成一套。
        plate->drawSolidRect(Vec2(0.0f, kBbCardH - 2.0f), Vec2(kBbCardW, kBbCardH),
                             Color4F(0.42f, 0.36f, 0.24f, 1.0f));
        card->addChild(plate, 0);

        const float artCY = kBbCardH - kBbArtTop - kBbArtSize * 0.5f;
        const std::string file = assetFile("bangboo_" + relic.id);
        Sprite* art = file.empty() ? nullptr : Sprite::create(file);
        if (art != nullptr) {
            // 图已经统一成正方形、四角透明，所以直接按边长缩放就够，
            // 不用像立绘那样判断原始比例。
            const Size tex = art->getContentSize();
            if (tex.width > 0.0f && tex.height > 0.0f) {
                art->setScale(kBbArtSize / std::max(tex.width, tex.height));
            }
            art->setPosition(Vec2(kBbCardW * 0.5f, artCY));
            card->addChild(art, 1);
        } else {
            // 缺图时用表里的单字顶着，至少还认得出是哪一只。
            auto* glyph = UIKit::label(relic.glyph, 68, Color3B(52, 58, 68));
            glyph->setPosition(Vec2(kBbCardW * 0.5f, artCY));
            card->addChild(glyph, 1);
        }

        auto* name = UIKit::label(relic.name, 20, Color3B(226, 232, 242));
        name->setPosition(Vec2(kBbCardW * 0.5f, kBbNameY));
        card->addChild(name, 2);

        auto* text = UIKit::label(UIKit::wrapText(relic.text, 15.0f), 13,
                                  Color3B(146, 158, 176));
        text->setAnchorPoint(Vec2(0.5f, 1.0f));
        text->setPosition(Vec2(kBbCardW * 0.5f, kBbTextTop));
        card->addChild(text, 2);
    }
}

void CharacterSelectScene::hideBangboo() {
    closeOverlay(_bbLayer);
    if (_bbCards != nullptr) {
        // 内容不随角色变，但每次重开都重建一遍没坏处 ——
        // 将来往表里加邦布，这一屏不用再改任何代码。
        _bbCards->removeAllChildren();
    }
}

void CharacterSelectScene::showLibrary(int index) {
    if (index < 0 || index >= static_cast<int>(_chars.size()) || _libCards == nullptr) {
        return;
    }
    const ht::CharacterInfo& info = *_chars[index];

    // 这里是「这个角色能抽到的全部牌」，不是他开局那 8 张。
    // allCardIds 走的是奖励池那套过滤（跳过升级形态、跳过别人的牌），
    // 和牌库之间不会出现「界面上有、局内抽不到」的错位。
    std::vector<std::string> ids = ht::allCardIds(info.id);
    std::stable_sort(ids.begin(), ids.end(),
                     [](const std::string& a, const std::string& b) {
                         const ht::CardDef* ca = ht::findCard(a);
                         const ht::CardDef* cb = ht::findCard(b);
                         if (ca == nullptr || cb == nullptr) {
                             return false;
                         }
                         // C → B → A → S：读一屏牌是从「天天见的基础件」
                         // 看到「还没摸到过的那张」。stable_sort 保住同档内的
                         // 表内顺序，于是低费在前、高费在后。
                         return static_cast<int>(ca->rarity) < static_cast<int>(cb->rarity);
                     });

    _libTitle->setString(StringUtils::format("%s · 牌库",
                                             ht::characterName(info.id)));
    _libSub->setString(StringUtils::format(
        "该角色可获得的全部 %d 张牌　·　点卡牌可切换升级形态", static_cast<int>(ids.size())));

    _libCards->removeAllChildren();

    // 先放开整层的监听，再建卡 —— 卡片的点击监听必须在「已运行」状态下注册，
    // 否则新注册的会被当成暂停状态，卡片能看不能翻。
    openOverlay(_libLayer);

    const Size visible = Director::getInstance()->getVisibleSize();
    const Vec2 origin = Director::getInstance()->getVisibleOrigin();
    const float centerX = origin.x + visible.width * 0.5f;

    const int n = static_cast<int>(ids.size());
    const int perRow = 7;
    int rows = (n + perRow - 1) / perRow;
    if (rows < 1) {
        rows = 1;
    }

    // 138×186 就是 CardView 的基准尺寸，也就是战斗里手牌的原始大小：
    // 调整数值的时候看见的应该和打牌时看见的一样大。
    // 卡池涨到三行时整块按行数缩，而不是让第三行压到关闭按钮上。
    const float fit = (rows > 2) ? (2.0f / static_cast<float>(rows)) : 1.0f;
    const float cardW = 138.0f * fit;
    const float cardH = 186.0f * fit;
    const float gapX = 12.0f * fit;
    const float gapY = 18.0f * fit;
    const float firstRowBottom = 396.0f;

    for (int i = 0; i < n; ++i) {
        const ht::CardDef* base = ht::findCard(ids[i]);
        if (base == nullptr) {
            continue;
        }
        const ht::CardDef* upgraded = ht::findUpgrade(base->id);
        const Size cardSize(cardW, cardH);

        const int row = i / perRow;
        const int col = i % perRow;
        const int inRow = std::min(perRow, n - row * perRow);
        const float rowW = cardW * static_cast<float>(inRow) +
                           gapX * static_cast<float>(inRow - 1);
        const float left = centerX - rowW * 0.5f;

        Node* holder = Node::create();
        holder->setContentSize(cardSize);
        holder->setAnchorPoint(Vec2(0.0f, 0.0f));
        holder->setPosition(Vec2(left + static_cast<float>(col) * (cardW + gapX),
                                 origin.y + firstRowBottom -
                                     static_cast<float>(row) * (cardH + gapY)));
        _libCards->addChild(holder);

        // 翻面：holder 的 tag 记「现在看的是哪一面」（0 基础 / 1 升级）。
        //
        // 每次翻整张重建，而不是去改某个 label：升级会同时动费用、名字、
        // 每一条数值，逐项改等于在 CardView 外面再抄一遍它的排版逻辑，
        // 迟早有一处忘改。建一张 138×186 的卡很便宜，翻得再快也不会卡。
        auto paint = [holder, base, upgraded, cardSize](bool showUpgraded) {
            holder->removeAllChildren();
            const ht::CardDef* def = (showUpgraded && upgraded != nullptr)
                ? upgraded : base;
            holder->addChild(CardView::create(*def, cardSize, false));

            if (upgraded != nullptr) {
                // 右上角一个小记号：这张能翻。没升级形态的牌不挂它 ——
                // 标了却点不动，比不标更让人起疑。
                auto* mark = UIKit::label(showUpgraded ? "-" : "+", 15,
                                          showUpgraded ? Color3B(120, 130, 146)
                                                       : CardView::upgradedColor());
                mark->setAnchorPoint(Vec2(1.0f, 1.0f));
                mark->setPosition(Vec2(cardSize.width - 7.0f,
                                       cardSize.height - 7.0f));
                holder->addChild(mark, 5);
            }
        };
        holder->setTag(0);
        paint(false);

        auto* tap = EventListenerTouchOneByOne::create();
        tap->setSwallowTouches(true);
        tap->onTouchBegan = [holder](Touch* touch, Event*) {
            const Vec2 local = holder->convertToNodeSpace(touch->getLocation());
            const Size size = holder->getContentSize();
            return Rect(0.0f, 0.0f, size.width, size.height).containsPoint(local);
        };
        tap->onTouchEnded = [holder, paint, upgraded](Touch*, Event*) {
            if (upgraded == nullptr) {
                return;
            }
            const bool next = (holder->getTag() == 0);
            holder->setTag(next ? 1 : 0);
            paint(next);
        };
        Director::getInstance()->getEventDispatcher()
            ->addEventListenerWithSceneGraphPriority(tap, holder);
    }
}

void CharacterSelectScene::hideLibrary() {
    if (_libLayer == nullptr) {
        return;
    }

    // 挂起整层的监听。这一句是修 bug 的那一句：
    // 隐藏层里的「关闭」按钮和「查看牌库」站在同一个位置，不挂起就会抢走点击。
    closeOverlay(_libLayer);

    if (_libCards != nullptr) {
        // 清掉卡片：下次打开的是另一个人，留着只会让 13 张旧牌多活一帧。
        _libCards->removeAllChildren();
    }
}

void CharacterSelectScene::select(int index) {
    if (index < 0 || index >= static_cast<int>(_chars.size())) {
        return;
    }

    _selected = index;

    // 换了人就把上一位的牌库收掉：留着的话，标题写着「叶瞬光 · 牌库」，
    // 卡片其实是琉音的，而且全屏层盖着，他连换人这一步都看不见。
    hideLibrary();
    const ht::CharacterInfo& info = *_chars[index];
    const Color3B accent = accentOf(info.keyword);
    const Size visible = Director::getInstance()->getVisibleSize();
    const Vec2 origin = Director::getInstance()->getVisibleOrigin();
    const float centerX = origin.x + visible.width * 0.5f;

    _hint->setVisible(false);
    _descLayer->setVisible(true);

    _descName->setString(ht::characterName(info.id));
    _descTitle->setString(info.title);
    layoutPair(_descName, _descTitle, 16.0f, centerX, origin.y + 200.0f);

    _descTag->setString(StringUtils::format("[%s]", ht::keywordName(info.keyword)));
    _descTag->setColor(accent);
    _descBody->setString(info.headline);
    layoutPair(_descTag, _descBody, 8.0f, centerX, origin.y + 166.0f);

    const ht::RelicDef* relic = ht::findRelic(info.relicId);
    if (relic != nullptr) {
        // 音擎的说明直接读遗物表。写死在这里的话，改数值时这一行会悄悄变成谎话。
        _descRelic->setString(StringUtils::format("音擎　%s · %s",
                                                  relic->name.c_str(),
                                                  relic->text.c_str()));
    } else {
        _descRelic->setString("");
    }

    // 淡入：点一下就有反应，但不要弹跳 —— 这一屏是选人，不是抽卡。
    _descLayer->stopAllActions();
    _descLayer->setOpacity(0);
    _descLayer->runAction(FadeIn::create(0.16f));

    _startButton->setVisible(true);
    if (_libraryButton != nullptr) {
        _libraryButton->setVisible(true);
    }

    redrawSlots();
}

void CharacterSelectScene::redrawSlots() {
    for (Slot& slot : _slots) {
        const bool on = (slot.index == _selected);
        const Color3B accent = accentOf(_chars[slot.index]->keyword);
        const Color4F accentF = toColor4F(accent);

        slot.frame->clear();

        // 选中的卡只是「亮一档 + 换描边」，不做缩放位移：
        // 三张图并排时，任何尺寸变化都会让旁边两张跟着晃一下。
        const Color4F fill = on ? Color4F(0.115f, 0.128f, 0.158f, 1.0f)
                                : Color4F(0.072f, 0.079f, 0.098f, 1.0f);
        const Color4F stroke = on ? accentF : Color4F(0.17f, 0.19f, 0.22f, 1.0f);

        slot.frame->drawSolidRect(Vec2(0.0f, 0.0f), Vec2(kPanelW, kPanelH), fill);
        slot.frame->drawRect(Vec2(0.0f, 0.0f), Vec2(kPanelW, kPanelH), stroke);
        if (on) {
            // DrawNode 只有 1px 的 drawRect，没有线宽参数。选中态就多画一圈内描边，
            // 看上去是 2px；换成画四条实心矩形反而要写四个坐标，不值。
            slot.frame->drawRect(Vec2(1.0f, 1.0f),
                                 Vec2(kPanelW - 1.0f, kPanelH - 1.0f), stroke);
        }

        // 立绘框。图没铺满时，这个框就是「这张卡属于谁」的边界。
        slot.frame->drawSolidRect(Vec2(kArtX, kArtY),
                                  Vec2(kArtX + kArtW, kArtY + kArtH),
                                  Color4F(0.048f, 0.053f, 0.066f, 1.0f));
        slot.frame->drawRect(Vec2(kArtX, kArtY),
                             Vec2(kArtX + kArtW, kArtY + kArtH),
                             on ? Color4F(stroke.r, stroke.g, stroke.b, 0.55f)
                                : Color4F(0.13f, 0.145f, 0.17f, 1.0f));

        if (on) {
            slot.frame->drawSolidRect(Vec2(0.0f, 0.0f), Vec2(kPanelW, 3.0f), accentF);
        }

        slot.name->setColor(on ? accent : Color3B(196, 206, 218));
        slot.tag->setColor(on ? Color3B(accent.r * 0.82f, accent.g * 0.82f, accent.b * 0.82f)
                              : Color3B(104, 114, 128));
    }
}

void CharacterSelectScene::startRun() {
    if (_starting || _selected < 0 || _selected >= static_cast<int>(_chars.size())) {
        return;
    }
    // 旧局在上一屏点「确认放弃」时就已经删掉了，这里只负责开新的。
    // 从「没有存档」那条路进来时同样什么都不用删。
    _starting = true;

    const ht::CharacterId ch = _chars[_selected]->id;
    RunContext::beginNewRun(ch);
    Director::getInstance()->replaceScene(MapScene::createScene());
}
