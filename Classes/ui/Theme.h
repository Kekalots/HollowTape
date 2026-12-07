#pragma once

#include "cocos2d.h"

// 全局配色与视觉常量 ——「空洞磁带」的统一暗色基调。
//
// 之前每个场景各写各的底色、按钮色、文字色，时间一长会越改越花。
// 这里把散落的颜色收拢到一处：以后换肤、调对比度、做色弱模式，只动这一个文件。
//
// 注意：这些常量用 namespace 作用域的 `const`（内部链接），不用 C++17 的
// `inline const` 变量 —— 主工程目标未必以 C++17 编译，得迁就最低公共版本。
namespace Theme {

    // —— 背景：从深蓝灰过渡到更深的底，替代原来各场景的纯黑 ——
    const cocos2d::Color4B kBgTop(24, 29, 34, 255);
    const cocos2d::Color4B kBgBottom(8, 10, 12, 255);

    // —— 面板 ——
    const cocos2d::Color4F kPanelFill(0.08f, 0.10f, 0.12f, 0.96f);
    const cocos2d::Color4F kPanelStroke(0.35f, 0.40f, 0.42f, 1.0f);

    // —— 按钮 ——
    const cocos2d::Color4F kButtonFill(0.09f, 0.12f, 0.14f, 0.98f);
    const cocos2d::Color4F kButtonStroke(0.31f, 0.36f, 0.39f, 1.0f);
    const cocos2d::Color4F kButtonFillPressed(0.22f, 0.29f, 0.19f, 1.0f);
    const cocos2d::Color4F kPrimaryFill(0.82f, 0.94f, 0.31f, 1.0f);
    const cocos2d::Color4F kPrimaryHover(0.91f, 1.0f, 0.48f, 1.0f);

    // —— 投影 ——
    const cocos2d::Color4F kShadow(0.0f, 0.0f, 0.0f, 0.30f);

    // —— 文字 ——
    const cocos2d::Color3B kTextPrimary(241, 244, 234);
    const cocos2d::Color3B kTextSecondary(178, 194, 197);
    const cocos2d::Color3B kTextMuted(139, 157, 162);
    const cocos2d::Color3B kTextButton(225, 233, 226);

    const cocos2d::Color3B kAccent(212, 240, 78);
    const cocos2d::Color3B kInk(17, 23, 14);

}  // namespace Theme
