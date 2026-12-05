#include "ui/RelicBar.h"

#include "ui/UIKit.h"

#include <algorithm>
#include <memory>

USING_NS_CC;

namespace {

const Color4F kBoxFill(0.13f, 0.12f, 0.08f, 1.0f);
const Color4F kBoxStroke(0.62f, 0.50f, 0.26f, 1.0f);
const Color3B kGlyphColor(236, 206, 138);

}

namespace RelicBar {

Node* create(const std::vector<std::string>& relics,
             float boxSize,
             float gap,
             const std::function<void(const ht::RelicDef*)>& onFocus) {
    Node* root = Node::create();
    if (root == nullptr) {
        return nullptr;
    }

    // 先把非法 id 滤掉再排版，否则「查不到的那一件」也会占一格空白，
    // 玩家会以为是自己的存档坏了。
    std::vector<const ht::RelicDef*> defs;
    defs.reserve(relics.size());
    for (const std::string& id : relics) {
        if (const ht::RelicDef* def = ht::findRelic(id)) {
            defs.push_back(def);
        }
    }

    const float step = boxSize + gap;
    const float totalW = defs.empty()
        ? 0.0f
        : defs.size() * boxSize + static_cast<float>(defs.size() - 1) * gap;

    root->setContentSize(Size(totalW, boxSize));
    root->setAnchorPoint(Vec2(0.0f, 0.0f));

    const int glyphSize = std::max(11, static_cast<int>(boxSize * 0.66f));

    for (std::size_t i = 0; i < defs.size(); ++i) {
        const float x = static_cast<float>(i) * step;

        auto* box = DrawNode::create();
        box->drawSolidRect(Vec2(0.0f, 0.0f), Vec2(boxSize, boxSize), kBoxFill);
        box->drawRect(Vec2(0.0f, 0.0f), Vec2(boxSize, boxSize), kBoxStroke);
        box->setPosition(Vec2(x, 0.0f));
        root->addChild(box, 0);

        Label* glyph = UIKit::label(defs[i]->glyph, glyphSize, kGlyphColor);
        glyph->setPosition(Vec2(x + boxSize * 0.5f, boxSize * 0.5f));
        root->addChild(glyph, 1);
    }

    if (onFocus == nullptr || defs.empty()) {
        return root;
    }

    // 只在「焦点真的换了」的时候回调。鼠标每移动一个像素都会触发 MOUSE_MOVE，
    // 不记状态的话，场景那头的提示会每帧重设一次，
    // 「移开恢复原文」的逻辑就永远等不到触发时机。
    auto focus = std::make_shared<const ht::RelicDef*>(nullptr);

    auto apply = [root, defs, boxSize, gap, onFocus, focus](const Vec2& world) {
        const Vec2 local = root->convertToNodeSpace(world);

        const ht::RelicDef* hit = nullptr;
        if (local.y >= 0.0f && local.y <= boxSize) {
            for (std::size_t i = 0; i < defs.size(); ++i) {
                const float x0 = static_cast<float>(i) * (boxSize + gap);
                if (local.x >= x0 && local.x < x0 + boxSize) {
                    hit = defs[i];
                    break;
                }
            }
        }

        if (hit == *focus) {
            return;
        }
        *focus = hit;
        onFocus(hit);
    };

    auto* mouse = EventListenerMouse::create();
    mouse->onMouseMove = [apply](Event* event) {
        auto* mouseEvent = static_cast<EventMouse*>(event);
        apply(UIKit::mouseWorldPos(mouseEvent));
    };
    Director::getInstance()->getEventDispatcher()
        ->addEventListenerWithSceneGraphPriority(mouse, root);

    // 触屏和「点一下」也要能用：有些场合（比如笔记本触控板）鼠标事件不一定来。
    auto* touch = EventListenerTouchOneByOne::create();
    touch->setSwallowTouches(true);
    touch->onTouchBegan = [apply](Touch* t, Event*) {
        apply(t->getLocation());
        return false;   // 不吞事件，方块下面没有别的东西要抢，让场景照常收到
    };
    Director::getInstance()->getEventDispatcher()
        ->addEventListenerWithSceneGraphPriority(touch, root);

    return root;
}

}
