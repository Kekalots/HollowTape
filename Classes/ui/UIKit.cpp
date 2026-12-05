#include "ui/UIKit.h"

#include <new>
#include <vector>

USING_NS_CC;

namespace {

const char* kFontName = "Microsoft YaHei";

class TextButton : public Node {
public:
    static TextButton* create(const std::string& text,
                              const Size& size,
                              const std::function<void()>& onClick) {
        TextButton* ret = new (std::nothrow) TextButton();
        if (ret && ret->initButton(text, size, onClick)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    void setText(const std::string& text) {
        if (_label) {
            _label->setString(text);
        }
    }

    bool initButton(const std::string& text,
                    const Size& size,
                    const std::function<void()>& onClick) {
        if (!Node::init()) {
            return false;
        }

        _size = size;
        _onClick = onClick;

        setContentSize(size);
        setAnchorPoint(Vec2(0.5f, 0.5f));

        _bg = DrawNode::create();
        addChild(_bg, 0);

        _label = Label::createWithSystemFont(text, kFontName, 26);
        _label->setPosition(Vec2(size.width * 0.5f, size.height * 0.5f));
        addChild(_label, 1);

        redraw(false);

        auto* listener = EventListenerTouchOneByOne::create();
        listener->setSwallowTouches(true);

        listener->onTouchBegan = [this](Touch* touch, Event*) {
            if (!hitTest(touch->getLocation())) {
                return false;
            }
            redraw(true);
            return true;
        };
        listener->onTouchMoved = [this](Touch* touch, Event*) {
            redraw(hitTest(touch->getLocation()));
        };
        listener->onTouchEnded = [this](Touch* touch, Event*) {
            const bool inside = hitTest(touch->getLocation());
            redraw(false);
            if (inside && _onClick) {
                _onClick();
            }
        };
        listener->onTouchCancelled = [this](Touch*, Event*) {
            redraw(false);
        };

        Director::getInstance()->getEventDispatcher()
            ->addEventListenerWithSceneGraphPriority(listener, this);

        return true;
    }

private:
    bool hitTest(const Vec2& worldPos) const {
        const Vec2 local = convertToNodeSpace(worldPos);
        return Rect(0.0f, 0.0f, _size.width, _size.height).containsPoint(local);
    }

    void redraw(bool pressed) {
        _bg->clear();

        const Color4F fill = pressed ? Color4F(0.16f, 0.52f, 0.60f, 0.55f)
                                     : Color4F(0.07f, 0.08f, 0.10f, 0.90f);
        const Color4F stroke = pressed ? Color4F(0.36f, 0.92f, 0.98f, 1.0f)
                                       : Color4F(0.28f, 0.38f, 0.45f, 1.0f);

        const Vec2 bl(0.0f, 0.0f);
        const Vec2 tr(_size.width, _size.height);

        _bg->drawSolidRect(bl, tr, fill);
        _bg->drawRect(bl, tr, stroke);

        if (_label) {
            _label->setColor(pressed ? Color3B(255, 255, 255)
                                     : Color3B(196, 208, 220));
        }
    }

    Size _size;
    DrawNode* _bg = nullptr;
    Label* _label = nullptr;
    std::function<void()> _onClick;
};

}

namespace UIKit {

Label* label(const std::string& text, int fontSize, const Color3B& color) {
    Label* l = Label::createWithSystemFont(text, kFontName, static_cast<float>(fontSize));
    if (l) {
        l->setColor(color);
    }
    return l;
}

Node* textButton(const std::string& text,
                 const Size& size,
                 const std::function<void()>& onClick) {
    return TextButton::create(text, size, onClick);
}

void setButtonText(Node* button, const std::string& text) {
    if (auto* btn = dynamic_cast<TextButton*>(button)) {
        btn->setText(text);
    }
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
