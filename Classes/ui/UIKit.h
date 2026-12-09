#pragma once

#include "cocos2d.h"
#include <functional>
#include <string>

namespace UIKit {

enum class Backdrop { Street, Depths };
enum class ButtonStyle { Secondary, Primary };

void addBackdrop(cocos2d::Node* scene,
                 const cocos2d::Vec2& origin,
                 const cocos2d::Size& size,
                 Backdrop backdrop,
                 unsigned char opacity);

cocos2d::Label* label(const std::string& text,
                      int fontSize,
                      const cocos2d::Color3B& color = cocos2d::Color3B::WHITE);

cocos2d::Node* textButton(const std::string& text,
                          const cocos2d::Size& size,
                          const std::function<void()>& onClick,
                          ButtonStyle style = ButtonStyle::Secondary);

// 改按钮上的文字。用于「开始新的深潜」→「确认放弃当前进度」这种二次确认。
void setButtonText(cocos2d::Node* button, const std::string& text);

// 启用 / 禁用按钮。禁用后底色转灰、文字转暗，按下也不再触发回调。
//
// 用它而不是 setOpacity：按钮底色是 DrawNode 画的，顶点色不受 Node::setOpacity
// 影响，压不暗；只能换一套灰底重画。重复设同一个状态不会重绘。
void setButtonEnabled(cocos2d::Node* button, bool enabled);

void drawCutPanel(cocos2d::DrawNode* node,
                  const cocos2d::Vec2& origin,
                  const cocos2d::Size& size,
                  const cocos2d::Color4F& fill,
                  const cocos2d::Color4F& stroke,
                  float cut = 14.0f);

// —— 圆角面板绘制（视觉地基）——
//
// 所有按钮、卡面、面板都从这里取圆角和投影，「手感」只在这里调一次。
// origin 是面板左下角；cornerRadius 会被夹到 min(w,h)/2 以内。
void drawPanel(cocos2d::DrawNode* node,
               const cocos2d::Vec2& origin,
               const cocos2d::Size& size,
               const cocos2d::Color4F& fill,
               float cornerRadius,
               const cocos2d::Color4F& stroke = cocos2d::Color4F(0.0f, 0.0f, 0.0f, 0.0f),
               float strokeWidth = 0.0f,
               const cocos2d::Color4F& shadow = cocos2d::Color4F(0.0f, 0.0f, 0.0f, 0.0f),
               float shadowOffset = 0.0f);

// 只圆顶部两个角（卡面顶部色带、页眉用），底部保持直角。
void drawTopPanel(cocos2d::DrawNode* node,
                  const cocos2d::Vec2& origin,
                  const cocos2d::Size& size,
                  const cocos2d::Color4F& fill,
                  float cornerRadius);

// 把一段中英混排的文字折成几行，宽度按「一个汉字 = 1，一个西文单词 = 每字母 0.55」算。
//
// 为什么不用 Label::setDimensions 自动换行：
//   · 默认只在空格处断行，中文一整句没有空格，会直接横向溢出；
//   · 开了 setLineBreakWithoutSpace 之后确实是逐字断，但会把「10 点」
//     拆成「1」和「0 点」—— 数字被劈开比溢出还难读。
// 所以自己按 token 折：数字和英文连成一串不可拆，标点不许落在行首
// （「，」打头的行读起来像排版坏了，会被上一行的最后一个字一起带下来）。
//
// maxUnits 是「能放下几个汉字」：13px 的正文一行放得下 14 个，就传 14。
// 返回的字符串里带 '\n'，直接塞给 Label 就行。
std::string wrapText(const std::string& text, float maxUnits);

// 鼠标事件的场景坐标（左下原点、设计分辨率）。
//
// 别直接用 EventMouse::getLocation()。桌面版引擎在 onGLFWMouseMoveCallBack 里
// 已经把屏幕坐标换算成设计坐标（除过 _scaleX、翻转了 y）并塞进 setCursorPosition，
// 而 getLocation() 会再调一次 Director::convertToGL() —— 那是给「屏幕像素」准备的
// 投影逆变换。同一个点被换算两遍，鼠标越往下偏得越远，
// 表现就是「指着上面那个节点，下面那个亮起来」。
// getLocationInView() 原样返回引擎算好的那一份，才是场景坐标。
cocos2d::Vec2 mouseWorldPos(cocos2d::EventMouse* event);

}
