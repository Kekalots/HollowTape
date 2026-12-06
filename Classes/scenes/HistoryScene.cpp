#include "scenes/HistoryScene.h"

#include "scenes/RunContext.h"
#include "scenes/StartScene.h"
#include "ui/UIKit.h"
#include "ui/Theme.h"

#include "core/CardTable.h"
#include "core/RelicTable.h"
#include "core/RunHistory.h"

#include <cmath>
#include <ctime>

USING_NS_CC;

namespace {

// —— 版式 ——
//
// 一行折叠时只有 58 高：这一屏的第一眼要能一口气看完最近的十几局，
// 所以「结果」优先，细节全部藏在展开里。
const float kHeaderH = 58.0f;
const float kRowGap = 8.0f;
const float kPadX = 26.0f;
const float kLabelW = 92.0f;      // 正文里「牌组 / 音擎 / 邦布」这三列标签的宽度
const float kBodyTop = 16.0f;
const float kBodyBottom = 18.0f;
const float kLineH = 26.0f;
const float kSectionGap = 10.0f;

const int kTitleFont = 44;
const int kSubFont = 18;
const int kResultFont = 21;
const int kMetaFont = 19;
const int kDateFont = 18;
const int kBodyFont = 19;
const int kLabelFont = 17;

// 正文一行放得下几个汉字。行宽 = 总宽 - 左右留白 - 标签列，再除以字号。
const float kBodyUnits = 48.0f;

Color3B dim() { return Color3B(120, 132, 150); }Color3B faint() { return Color3B(84, 94, 108); }

Color4F toColor4F(const Color3B& c) {
    return Color4F(c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, 1.0f);
}
Color3B primary() { return Color3B(206, 214, 226); }
Color3B clearedColor() { return Color3B(150, 232, 190); }
Color3B failedColor() { return Color3B(232, 130, 130); }

std::string dateText(std::int64_t stamp) {
    if (stamp <= 0) {
        return std::string();
    }
    const std::time_t t = static_cast<std::time_t>(stamp);
    std::tm buf;
#if defined(_WIN32)
    localtime_s(&buf, &t);
#else
    localtime_r(&t, &buf);
#endif
    char text[32];
    if (std::strftime(text, sizeof(text), "%m-%d %H:%M", &buf) == 0) {
        return std::string();
    }
    return std::string(text);
}

std::string relicName(const std::string& id) {
    if (const ht::RelicDef* relic = ht::findRelic(id)) {
        return relic->name;
    }
    // 表里已经没有这件东西了（改过名的旧档）。显示 id 而不是「未知」：
    // 至少还能看出这一局带的是什么。
    return id;
}

std::string characterText(ht::CharacterId ch) {
    const char* name = ht::characterName(ch);
    return (name != nullptr && name[0] != '\0') ? std::string(name) : std::string("未知角色");
}

// 一段正文：标签 + 已经折好行的文字。
struct Section {
    std::string label;
    std::string text;
    float height = 0.0f;
};

int lineCount(const std::string& text) {
    int lines = 1;
    for (char c : text) {
        if (c == '\n') {
            ++lines;
        }
    }
    return lines;
}

std::vector<Section> sectionsOf(const ht::RunRecord& rec) {
    std::vector<Section> out;

    // 牌组：同 id 合并成「照影 ×2」，顺序按牌组原序（起手牌在前）。
    const std::vector<ht::DeckEntry> entries = ht::summarizeDeck(rec.deck);
    std::string deckLine;
    for (size_t i = 0; i < entries.size(); ++i) {
        if (i > 0) {
            deckLine += "、";
        }
        deckLine += entries[i].name;
        if (entries[i].count > 1) {
            deckLine += StringUtils::format(" ×%d", entries[i].count);
        }
    }
    if (deckLine.empty()) {
        deckLine = "—";
    }

    std::string engines;
    std::string bangboos;
    for (const std::string& id : rec.relics) {
        const ht::RelicDef* relic = ht::findRelic(id);
        const bool engine = (relic != nullptr && ht::isEngine(*relic));
        std::string& target = engine ? engines : bangboos;
        if (!target.empty()) {
            target += "、";
        }
        target += relicName(id);
    }

    Section deckSec;
    deckSec.label = StringUtils::format("牌组 %d 张", static_cast<int>(rec.deck.size()));
    deckSec.text = UIKit::wrapText(deckLine, kBodyUnits);
    out.push_back(deckSec);

    Section engineSec;
    engineSec.label = "音擎";
    engineSec.text = UIKit::wrapText(engines.empty() ? "—" : engines, kBodyUnits);
    out.push_back(engineSec);

    Section bangbooSec;
    bangbooSec.label = "邦布";
    bangbooSec.text = UIKit::wrapText(bangboos.empty() ? "—" : bangboos, kBodyUnits);
    out.push_back(bangbooSec);

    for (Section& sec : out) {
        sec.height = static_cast<float>(lineCount(sec.text)) * kLineH + kSectionGap;
    }
    return out;
}

float bodyHeight(const std::vector<Section>& sections) {
    float total = kBodyTop + kBodyBottom;
    for (const Section& sec : sections) {
        total += sec.height;
    }
    // 最后一段后面不需要段间距。
    total -= kSectionGap;
    return total;
}

}

Scene* HistoryScene::createScene() {
    return HistoryScene::create();
}

bool HistoryScene::init() {
    if (!Scene::init()) {
        return false;
    }

    const Size visible = Director::getInstance()->getVisibleSize();
    const Vec2 origin = Director::getInstance()->getVisibleOrigin();
    const Vec2 center(origin.x + visible.width * 0.5f, origin.y + visible.height * 0.5f);

    auto* bg = LayerGradient::create(Theme::kBgTop, Theme::kBgBottom);
    bg->setContentSize(visible);
    addChild(bg, -1);

    const std::vector<ht::RunRecord>& list = RunContext::history();

    auto* title = UIKit::label("深潜记录", kTitleFont, Color3B(232, 236, 244));
    title->setPosition(Vec2(center.x, origin.y + visible.height - 76.0f));
    addChild(title);

    const std::string subText = list.empty()
        ? std::string("还没有记录　·　打通或者倒在半路，都会留下一条")
        : StringUtils::format("共 %d 次　·　点一条展开，再点收起　·　滚轮或拖动翻看",
                              static_cast<int>(list.size()));
    auto* sub = UIKit::label(subText, kSubFont, dim());
    sub->setPosition(Vec2(center.x, origin.y + visible.height - 120.0f));
    addChild(sub);

    // —— 列表区 ——
    _viewW = visible.width - 192.0f;
    _viewH = visible.height - 254.0f;     // 上面留标题，下面留返回键
    const float viewX = origin.x + 96.0f;
    const float viewY = origin.y + 104.0f;

    auto* stencil = DrawNode::create();
    stencil->drawSolidRect(Vec2(0.0f, 0.0f), Vec2(_viewW, _viewH), Color4F::WHITE);

    _clip = ClippingNode::create(stencil);
    _clip->setContentSize(Size(_viewW, _viewH));
    _clip->setPosition(Vec2(viewX, viewY));
    // alphaThreshold 保持默认的 1：它判的是「模板像素的 alpha 小于阈值就丢弃」。
    // 写成 0 会让模板外的透明像素也通过（0 < 0 不成立），裁切就整个失效了 ——
    // 表现是列表直接画到标题上去。
    addChild(_clip, 2);

    _content = Node::create();
    // 内容以「列表顶部」为原点向下排：每一行用负 y 定位，滚动只是整体平移。
    _content->setPosition(Vec2(0.0f, _viewH));
    _clip->addChild(_content, 1);

    _expanded.assign(list.size(), false);
    buildRows();

    // —— 触摸：拖动滚动 + 点击展开 ——
    auto* touch = EventListenerTouchOneByOne::create();
    touch->setSwallowTouches(true);
    touch->onTouchBegan = [this](Touch* t, Event*) {
        _touchStart = t->getLocation();
        _touchLast = _touchStart;
        _dragging = false;
        return true;
    };
    touch->onTouchMoved = [this](Touch* t, Event*) {
        const Vec2 cur = t->getLocation();
        if (std::fabs(cur.y - _touchStart.y) > 6.0f ||
            std::fabs(cur.x - _touchStart.x) > 6.0f) {
            _dragging = true;
        }
        if (_dragging) {
            // 手指往上（y 变大）= 想看下面的内容 = 内容整体上移。
            applyScroll(cur.y - _touchLast.y);
        }
        _touchLast = cur;
    };
    touch->onTouchEnded = [this](Touch* t, Event*) {
        if (_dragging) {
            _dragging = false;
            return;
        }
        // 没拖动才算点击：否则每次拖完列表都会顺手翻开一条。
        const Vec2 inClip = _clip->convertToNodeSpace(t->getLocation());
        if (inClip.x < 0.0f || inClip.x > _viewW || inClip.y < 0.0f || inClip.y > _viewH) {
            return;
        }
        const Vec2 inContent = _content->convertToNodeSpace(t->getLocation());
        const float y = -inContent.y;    // 距列表顶部多少像素
        float top = 0.0f;
        for (int i = 0; i < static_cast<int>(_expanded.size()); ++i) {
            const float h = rowHeight(i);
            if (y >= top && y <= top + h) {
                toggle(i);
                return;
            }
            top += h + kRowGap;
        }
    };
    Director::getInstance()->getEventDispatcher()
        ->addEventListenerWithSceneGraphPriority(touch, this);

    auto* wheel = EventListenerMouse::create();
    wheel->onMouseScroll = [this](EventMouse* e) {
        // 滚轮往上（正值）= 往回看 = 内容下移。
        applyScroll(-e->getScrollY() * 36.0f);
    };
    Director::getInstance()->getEventDispatcher()
        ->addEventListenerWithSceneGraphPriority(wheel, this);

    auto* key = EventListenerKeyboard::create();
    key->onKeyPressed = [this](EventKeyboard::KeyCode code, Event*) {
        if (code == EventKeyboard::KeyCode::KEY_ESCAPE) {
            onBack();
        }
    };
    Director::getInstance()->getEventDispatcher()
        ->addEventListenerWithSceneGraphPriority(key, this);

    auto* back = UIKit::textButton("返回", Size(168.0f, 52.0f), []() {
        Director::getInstance()->replaceScene(StartScene::createScene());
    });
    back->setPosition(Vec2(origin.x + 180.0f, origin.y + 52.0f));
    addChild(back, 5);

    return true;
}

void HistoryScene::onBack() {
    Director::getInstance()->replaceScene(StartScene::createScene());
}

float HistoryScene::rowHeight(int index) const {
    const std::vector<ht::RunRecord>& list = RunContext::history();
    if (index < 0 || index >= static_cast<int>(list.size())) {
        return 0.0f;
    }
    return kHeaderH + (index < static_cast<int>(_expanded.size()) && _expanded[index]
                           ? bodyHeight(sectionsOf(list[index]))
                           : 0.0f);
}

void HistoryScene::toggle(int index) {
    if (index < 0 || index >= static_cast<int>(_expanded.size())) {
        return;
    }
    _expanded[index] = !_expanded[index];

    // 展开点的那一条，尽量让它整条留在视野里：展开之后如果正文全在屏幕外，
    // 玩家会以为「点了没反应」。
    const std::vector<ht::RunRecord>& list = RunContext::history();
    float top = 0.0f;
    for (int i = 0; i < index && i < static_cast<int>(list.size()); ++i) {
        top += rowHeight(i) + kRowGap;
    }
    const float h = rowHeight(index);
    const float visibleTop = top - _scroll;
    if (h <= _viewH) {
        if (visibleTop + h > _viewH) {
            _scroll = top + h - _viewH;
        }
        if (top - _scroll < 0.0f) {
            _scroll = top;
        }
    }

    buildRows();
}

void HistoryScene::applyScroll(float delta) {
    _scroll += delta;
    clampScroll();
    _content->setPosition(Vec2(0.0f, _viewH + _scroll));
}

void HistoryScene::clampScroll() {
    const float maxScroll = (_contentH > _viewH) ? (_contentH - _viewH) : 0.0f;
    if (_scroll < 0.0f) {
        _scroll = 0.0f;
    }
    if (_scroll > maxScroll) {
        _scroll = maxScroll;
    }
}

void HistoryScene::buildRows() {
    _content->removeAllChildren();

    const std::vector<ht::RunRecord>& list = RunContext::history();

    if (list.empty()) {
        _contentH = 0.0f;
        _scroll = 0.0f;
        _content->setPosition(Vec2(0.0f, _viewH));

        auto* hint = UIKit::label("这里会是你的战绩", 26, faint());
        hint->setPosition(Vec2(_viewW * 0.5f, -_viewH * 0.5f + 16.0f));
        _content->addChild(hint);

        auto* hint2 = UIKit::label("每次深潜结束（通关或阵亡）都会自动记一条", 19,
                                   Color3B(70, 78, 90));
        hint2->setPosition(Vec2(_viewW * 0.5f, -_viewH * 0.5f - 26.0f));
        _content->addChild(hint2);
        return;
    }

    float top = 0.0f;
    for (int i = 0; i < static_cast<int>(list.size()); ++i) {
        const ht::RunRecord& rec = list[i];
        const bool open = (i < static_cast<int>(_expanded.size())) && _expanded[i];
        const std::vector<Section> sections = open ? sectionsOf(rec) : std::vector<Section>();
        const float h = kHeaderH + (open ? bodyHeight(sections) : 0.0f);

        auto* row = Node::create();
        // 行节点的原点就是「这一行的上沿」，子节点用负 y 往下排。
        //
        // 故意不给它 contentSize / anchorPoint：Node 的 anchorPointInPoints 是
        // contentSize × anchor，一旦有尺寸再配 (0,1) 的锚点，整个节点会被上移一个行高
        // （引擎在 nodeToParent 里减掉 anchor），布局就整体错位。
        // 行高由 rowHeight() 算，不需要靠包围盒。
        row->setPosition(Vec2(0.0f, -top));
        _content->addChild(row, 1);

        auto* bg = DrawNode::create();
        const Color4F fill = open ? Color4F(0.098f, 0.106f, 0.125f, 1.0f)
                                 : Color4F(0.066f, 0.071f, 0.086f, 1.0f);
        const Color4F edge = open ? Color4F(0.20f, 0.26f, 0.30f, 1.0f)
                                  : Color4F(0.14f, 0.16f, 0.20f, 1.0f);
        bg->drawSolidRect(Vec2(0.0f, -h), Vec2(_viewW, 0.0f), fill);
        bg->drawRect(Vec2(0.0f, -h), Vec2(_viewW, 0.0f), edge);

        // 左边一条结果色带：折叠时一眼能数出赢了几局、输了几局。
        const Color3B accent = rec.cleared ? clearedColor() : failedColor();
        bg->drawSolidRect(Vec2(0.0f, -h), Vec2(4.0f, 0.0f), toColor4F(accent));
        row->addChild(bg, 0);

        const float midY = -kHeaderH * 0.5f;

        auto addText = [row](const std::string& text, int font, const Color3B& color,
                             const Vec2& pos, const Vec2& anchor) {
            auto* label = UIKit::label(text, font, color);
            label->setAnchorPoint(anchor);
            label->setPosition(pos);
            row->addChild(label, 2);
            return label;
        };

        addText(rec.cleared ? "深潜完成" : "深潜失败", kResultFont, accent,
                Vec2(24.0f, midY), Vec2(0.0f, 0.5f));
        addText(characterText(rec.character), kMetaFont, primary(),
                Vec2(150.0f, midY), Vec2(0.0f, 0.5f));
        addText(StringUtils::format("第 %d 关", rec.steps), kMetaFont, dim(),
                Vec2(250.0f, midY), Vec2(0.0f, 0.5f));
        addText(StringUtils::format("HP %d / %d", rec.hp, rec.maxHp), kMetaFont, dim(),
                Vec2(360.0f, midY), Vec2(0.0f, 0.5f));
        addText(StringUtils::format("¥ %d", rec.coins), kMetaFont, dim(),
                Vec2(494.0f, midY), Vec2(0.0f, 0.5f));
        addText(StringUtils::format("牌组 %d　邦布 %d",
                                    static_cast<int>(rec.deck.size()),
                                    static_cast<int>(rec.relics.size())),
                kMetaFont, Color3B(96, 108, 124), Vec2(586.0f, midY), Vec2(0.0f, 0.5f));

        addText(dateText(rec.time), kDateFont, faint(),
                Vec2(_viewW - 44.0f, midY), Vec2(1.0f, 0.5f));
        addText(open ? "▲" : "▼", kDateFont, faint(),
                Vec2(_viewW - 20.0f, midY), Vec2(1.0f, 0.5f));

        if (open) {
            float y = -kHeaderH - kBodyTop;
            for (const Section& sec : sections) {
                auto* lab = UIKit::label(sec.label, kLabelFont, Color3B(112, 124, 142));
                lab->setAnchorPoint(Vec2(0.0f, 1.0f));
                lab->setPosition(Vec2(kPadX, y));
                row->addChild(lab, 2);

                auto* body = UIKit::label(sec.text, kBodyFont, Color3B(152, 162, 178));
                body->setAnchorPoint(Vec2(0.0f, 1.0f));
                body->setPosition(Vec2(kPadX + kLabelW, y));
                row->addChild(body, 2);

                y -= sec.height;
            }
        }

        top += h + kRowGap;
    }

    _contentH = top - kRowGap;
    clampScroll();
    _content->setPosition(Vec2(0.0f, _viewH + _scroll));

    // 内容不满一屏时把滚动位置拉回 0 —— 否则展开/收起之后列表会停在空处。
    if (_contentH <= _viewH) {
        _scroll = 0.0f;
        _content->setPosition(Vec2(0.0f, _viewH));
    }
}
