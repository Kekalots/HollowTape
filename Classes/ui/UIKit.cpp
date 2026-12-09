#include "ui/UIKit.h"
#include "ui/Theme.h"
#include "audio/AudioManager.h"

#include <algorithm>
#include <cmath>
#include <new>
#include <vector>

USING_NS_CC;

namespace {

const char* kFontName = "Microsoft YaHei";

constexpr float kPi = 3.14159265358979f;

// 生成全圆角矩形的一圈顶点（逆时针），供 DrawNode::drawPolygon 填充。
//
// 为什么不直接用 drawSolidRect + drawRect：那两个只有直角。圆角要自己铺顶点，
// 每段圆弧拆 4 段，肉眼已经分不出是折线。
void roundedRectPoly(std::vector<Vec2>& pts, const Vec2& o, const Size& s, float r) {
    r = std::min(r, std::min(s.width, s.height) * 0.5f);
    const int seg = 3;
    const float x0 = o.x;
    const float y0 = o.y;
    const float x1 = o.x + s.width;
    const float y1 = o.y + s.height;
    auto arc = [&](float cx, float cy, float a0, float a1) {
        for (int i = 0; i <= seg; ++i) {
            const float t = (a0 + (a1 - a0) * static_cast<float>(i) / seg) * kPi / 180.0f;
            pts.push_back(Vec2(cx + r * std::cos(t), cy + r * std::sin(t)));
        }
    };
    arc(x0 + r, y0 + r, 180.0f, 270.0f);  // 左下
    arc(x0 + r, y1 - r, 90.0f, 180.0f);   // 左上
    arc(x1 - r, y1 - r, 0.0f, 90.0f);     // 右上
    arc(x1 - r, y0 + r, 270.0f, 360.0f);  // 右下
}

// 只圆顶部两个角（卡面顶部色带、页眉用），底部保持直角。
void roundedRectTopPoly(std::vector<Vec2>& pts, const Vec2& o, const Size& s, float r) {
    r = std::min(r, std::min(s.width, s.height) * 0.5f);
    const int seg = 3;
    const float x0 = o.x;
    const float y0 = o.y;
    const float x1 = o.x + s.width;
    const float y1 = o.y + s.height;
    pts.push_back(Vec2(x0, y0));
    pts.push_back(Vec2(x1, y0));
    pts.push_back(Vec2(x1, y1 - r));
    for (int i = 0; i <= seg; ++i) {  // 右上角 0°→90°
        const float t = (0.0f + 90.0f * static_cast<float>(i) / seg) * kPi / 180.0f;
        pts.push_back(Vec2(x1 - r + r * std::cos(t), y1 - r + r * std::sin(t)));
    }
    pts.push_back(Vec2(x0 + r, y1));
    for (int i = 0; i <= seg; ++i) {  // 左上角 90°→180°
        const float t = (90.0f + 90.0f * static_cast<float>(i) / seg) * kPi / 180.0f;
        pts.push_back(Vec2(x0 + r + r * std::cos(t), y1 - r + r * std::sin(t)));
    }
}

class TextButton : public Node {
public:
    static TextButton* create(const std::string& text,
                              const Size& size,
                              const std::function<void()>& onClick,
                              UIKit::ButtonStyle style) {
        TextButton* ret = new (std::nothrow) TextButton();
        if (ret && ret->initButton(text, size, onClick, style)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    void setText(const std::string& text) {
        if (_label) {
            _label->setString(text);
            const float width = _label->getContentSize().width;
            const float available = std::max(1.0f, _size.width - 28.0f);
            _label->setScale(width > available ? available / width : 1.0f);
        }
    }

    void setEnabled(bool enabled) {
        if (_enabled == enabled) {
            return;
        }
        _enabled = enabled;
        if (!enabled) {
            _hovered = false;
            _pressed = false;
        }
        redraw(false);
    }

    bool enabled() const { return _enabled; }

    bool initButton(const std::string& text,
                    const Size& size,
                    const std::function<void()>& onClick,
                    UIKit::ButtonStyle style) {
        if (!Node::init()) {
            return false;
        }

        _size = size;
        _onClick = onClick;
        _style = style;

        setContentSize(size);
        setAnchorPoint(Vec2(0.5f, 0.5f));

        _bg = DrawNode::create();
        addChild(_bg, 0);

        _label = UIKit::label(text, style == UIKit::ButtonStyle::Primary ? 26 : 21);
        _label->setPosition(Vec2(size.width * 0.5f, size.height * 0.5f));
        addChild(_label, 1);
        setText(text);

        redraw(false);

        auto* listener = EventListenerTouchOneByOne::create();
        listener->setSwallowTouches(true);

        listener->onTouchBegan = [this](Touch* touch, Event*) {
            if (!_enabled) {
                return false;   // 禁用的按钮连按下态都不给，免得看着像能点
            }
            if (!hitTest(touch->getLocation())) {
                return false;
            }
            redraw(true);
            return true;
        };
        listener->onTouchMoved = [this](Touch* touch, Event*) {
            if (!_enabled) {
                return;
            }
            redraw(hitTest(touch->getLocation()));
        };
        listener->onTouchEnded = [this](Touch* touch, Event*) {
            if (!_enabled) {
                return;
            }
            const bool inside = hitTest(touch->getLocation());
            redraw(false);
            if (inside && _onClick) {
                AudioManager::playClick();
                _onClick();
            }
        };
        listener->onTouchCancelled = [this](Touch*, Event*) {
            redraw(false);
        };

        Director::getInstance()->getEventDispatcher()
            ->addEventListenerWithSceneGraphPriority(listener, this);

        auto* mouse = EventListenerMouse::create();
        mouse->onMouseMove = [this](Event* event) {
            const bool hovered = hitTest(UIKit::mouseWorldPos(static_cast<EventMouse*>(event)));
            if (hovered != _hovered) {
                _hovered = hovered;
                redraw(_pressed);
            }
        };
        Director::getInstance()->getEventDispatcher()
            ->addEventListenerWithSceneGraphPriority(mouse, this);

        return true;
    }

private:
    bool hitTest(const Vec2& worldPos) const {
        for (const Node* node = this; node != nullptr; node = node->getParent()) {
            if (!node->isVisible()) {
                return false;
            }
        }
        const Vec2 local = convertToNodeSpace(worldPos);
        return Rect(0.0f, 0.0f, _size.width, _size.height).containsPoint(local);
    }

    void redraw(bool pressed) {
        _pressed = pressed;
        _bg->clear();

        const bool primary = _style == UIKit::ButtonStyle::Primary;
        const bool active = _hovered || pressed;
        const Color4F fill = primary ? (active ? Theme::kPrimaryHover : Theme::kPrimaryFill)
            : (active ? Theme::kButtonFillPressed : Theme::kButtonFill);
        const Color4F edge = (primary || active) ? Theme::kPrimaryFill : Theme::kButtonStroke;
        const Color4F clear(0.0f, 0.0f, 0.0f, 0.0f);

        if (!_enabled) {
            // 禁用态：灰底、暗边、暗字，外加把左边那道竖条也收掉。
            // 保留形状和文字，玩家仍能读出「这里本来是按结束回合」，
            // 但一眼就知道它已经按不动了。
            UIKit::drawCutPanel(_bg, Vec2(3.0f, -3.0f), _size, Theme::kShadow, clear);
            UIKit::drawCutPanel(_bg, Vec2::ZERO, _size,
                                Color4F(0.135f, 0.150f, 0.160f, 1.0f),
                                Color4F(0.215f, 0.235f, 0.245f, 1.0f));
            _label->setColor(Color3B(104, 112, 118));
            return;
        }

        UIKit::drawCutPanel(_bg, Vec2(3.0f, -3.0f), _size, Theme::kShadow, clear);
        UIKit::drawCutPanel(_bg, Vec2::ZERO, _size, fill, edge);
        _bg->drawSolidRect(Vec2(10.0f, 12.0f), Vec2(13.0f, _size.height - 12.0f),
                           primary ? Color4F(Theme::kInk) : edge);
        _label->setColor(primary ? Theme::kInk : Theme::kTextButton);
    }

    Size _size;
    DrawNode* _bg = nullptr;
    Label* _label = nullptr;
    UIKit::ButtonStyle _style = UIKit::ButtonStyle::Secondary;
    bool _hovered = false;
    bool _pressed = false;
    bool _enabled = true;
    std::function<void()> _onClick;
};

}

namespace UIKit {

void addBackdrop(Node* scene, const Vec2& origin, const Size& size,
                 Backdrop backdrop, unsigned char opacity) {
    auto* base = LayerGradient::create(Theme::kBgTop, Theme::kBgBottom);
    base->setPosition(origin);
    base->setContentSize(size);
    scene->addChild(base, -100);

    const char* path = backdrop == Backdrop::Street
        ? "ui/street-tapes.png" : "ui/transit-depths.png";
    if (!FileUtils::getInstance()->isFileExist(path)) {
        return;
    }
    auto* art = Sprite::create(path);
    if (art != nullptr) {
        const Size image = art->getContentSize();
        art->setScale(std::max(size.width / image.width, size.height / image.height));
        art->setOpacity(opacity);
        art->setPosition(origin + Vec2(size.width * 0.5f, size.height * 0.5f));
        scene->addChild(art, -99);
    }
}

Label* label(const std::string& text, int fontSize, const Color3B& color) {
    Label* l = Label::createWithSystemFont(text, kFontName, static_cast<float>(fontSize));
    if (l) {
        l->setColor(color);
    }
    return l;
}

Node* textButton(const std::string& text,
                 const Size& size,
                 const std::function<void()>& onClick,
                 ButtonStyle style) {
    return TextButton::create(text, size, onClick, style);
}

void setButtonText(Node* button, const std::string& text) {
    if (auto* btn = dynamic_cast<TextButton*>(button)) {
        btn->setText(text);
    }
}

void setButtonEnabled(Node* button, bool enabled) {
    if (auto* btn = dynamic_cast<TextButton*>(button)) {
        btn->setEnabled(enabled);
    }
}

void drawCutPanel(DrawNode* node, const Vec2& origin, const Size& size,
                  const Color4F& fill, const Color4F& stroke, float cut) {
    const float w = size.width;
    const float h = size.height;
    cut = std::min(cut, std::min(w, h) * 0.45f);
    const Vec2 points[] = {
        origin + Vec2(cut, 0.0f), origin + Vec2(w, 0.0f),
        origin + Vec2(w, h - cut), origin + Vec2(w - cut, h),
        origin + Vec2(0.0f, h), origin + Vec2(0.0f, cut),
    };
    node->drawPolygon(points, 6, fill, stroke.a > 0.0f ? 1.0f : 0.0f, stroke);
}

void drawPanel(DrawNode* node, const Vec2& origin, const Size& size,
               const Color4F& fill, float cornerRadius,
               const Color4F& stroke, float strokeWidth,
               const Color4F& shadow, float shadowOffset) {
    if (node == nullptr) {
        return;
    }
    const float r = std::min(std::max(0.0f, cornerRadius),
                             std::min(size.width, size.height) * 0.5f);

    auto drawOne = [&](const Vec2& off, const Color4F& c,
                       float border, const Color4F& borderColor) {
        std::vector<Vec2> pts;
        if (r <= 0.5f) {
            pts.push_back(off);
            pts.push_back(off + Vec2(size.width, 0.0f));
            pts.push_back(off + Vec2(size.width, size.height));
            pts.push_back(off + Vec2(0.0f, size.height));
        } else {
            roundedRectPoly(pts, off, size, r);
        }
        node->drawPolygon(pts.data(), static_cast<int>(pts.size()), c, border,
                          borderColor);
    };

    // 投影先画（往右下偏），面板再盖上去 —— 露出来的那一圈就是「影子」。
    if (shadow.a > 0.0f && shadowOffset != 0.0f) {
        drawOne(Vec2(shadowOffset, -shadowOffset), shadow, 0.0f,
                Color4F(0.0f, 0.0f, 0.0f, 0.0f));
    }
    drawOne(Vec2::ZERO, fill,
            (strokeWidth > 0.0f && stroke.a > 0.0f) ? strokeWidth : 0.0f, stroke);
}

void drawTopPanel(DrawNode* node, const Vec2& origin, const Size& size,
                  const Color4F& fill, float cornerRadius) {
    if (node == nullptr) {
        return;
    }
    const float r = std::min(std::max(0.0f, cornerRadius),
                             std::min(size.width, size.height) * 0.5f);
    std::vector<Vec2> pts;
    if (r <= 0.5f) {
        pts.push_back(origin);
        pts.push_back(origin + Vec2(size.width, 0.0f));
        pts.push_back(origin + Vec2(size.width, size.height));
        pts.push_back(origin + Vec2(0.0f, size.height));
    } else {
        roundedRectTopPoly(pts, origin, size, r);
    }
    node->drawPolygon(pts.data(), static_cast<int>(pts.size()), fill, 0.0f,
                      Color4F(0.0f, 0.0f, 0.0f, 0.0f));
}

std::string wrapText(const std::string& text, float maxUnits) {
    // token 化：每个 token 是折行时不可再分的一段。
    std::vector<std::string> tokens;
    std::vector<float> widths;
    const size_t n = text.size();
    size_t i = 0;
    while (i < n) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        if (c < 0x80) {
            // ASCII：把连着的字母数字收成一串，并把紧跟的空格一起带走，
            // 免得折行后行首多出一个空格。空格按 0.3 算，不按 0 ——
            // 一句里有七八个空格时，「按 0 算」会低估一整行的宽度。
            size_t j = i;
            while (j < n && static_cast<unsigned char>(text[j]) < 0x80 &&
                   text[j] != ' ') {
                ++j;
            }
            const size_t wordLen = j - i;
            size_t spaces = 0;
            while (j < n && text[j] == ' ') {
                ++j;
                ++spaces;
            }
            tokens.push_back(text.substr(i, j - i));
            widths.push_back(static_cast<float>(wordLen) * 0.55f +
                             static_cast<float>(spaces) * 0.30f);
            i = j;
            continue;
        }

        size_t len = 1;
        if ((c & 0xE0) == 0xC0) {
            len = 2;
        } else if ((c & 0xF0) == 0xE0) {
            len = 3;
        } else if ((c & 0xF8) == 0xF0) {
            len = 4;
        }
        if (i + len > n) {
            len = n - i;
        }
        tokens.push_back(text.substr(i, len));
        widths.push_back(1.0f);
        i += len;
    }

    // 贪心塞行。
    std::vector<std::vector<std::string>> lines;
    lines.emplace_back();
    float lineW = 0.0f;
    for (size_t t = 0; t < tokens.size(); ++t) {
        if (lineW > 0.0f && lineW + widths[t] > maxUnits) {
            lines.emplace_back();
            lineW = 0.0f;
        }
        lines.back().push_back(tokens[t]);
        lineW += widths[t];
    }

    // 标点不许落行首：新行开头是逗号之类，就把上一行的最后一个字一起带下来。
    // 只带一个 token，不会把行拉长到溢出 —— 带下来的那个字本来就在上一行末尾。
    static const char* kForbidden[] = {
        "，", "。", "、", "；", "：", "！", "？", "）", "》", "」", "』",
        "】", "…", "—", "·",
    };
    auto startsWithPunct = [](const std::string& tok) {
        for (const char* p : kForbidden) {
            if (tok == p) {
                return true;
            }
        }
        return false;
    };
    for (size_t l = 1; l < lines.size(); ++l) {
        while (!lines[l].empty() && startsWithPunct(lines[l].front()) &&
               lines[l - 1].size() > 1) {
            lines[l].insert(lines[l].begin(), lines[l - 1].back());
            lines[l - 1].pop_back();
        }
    }

    std::string out;
    for (size_t l = 0; l < lines.size(); ++l) {
        if (l > 0) {
            out += '\n';
        }
        for (const std::string& tok : lines[l]) {
            out += tok;
        }
        // 行尾空格看不见但会被算进宽度，去掉。
        while (!out.empty() && out.back() == ' ') {
            out.pop_back();
        }
    }
    return out;
}

Vec2 mouseWorldPos(EventMouse* event) {
    if (event == nullptr) {
        return Vec2::ZERO;
    }
    // 见头文件注释：getLocation() 会二次变换，getLocationInView() 才是场景坐标。
    return event->getLocationInView();
}

}
