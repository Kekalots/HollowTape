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
    const cocos2d::Color4B kBgTop(11, 15, 22, 255);
    const cocos2d::Color4B kBgBottom(6, 7, 10, 255);

    // —— 面板 ——
    const cocos2d::Color4F kPanelFill(0.10f, 0.12f, 0.16f, 0.96f);
    const cocos2d::Color4F kPanelStroke(0.30f, 0.38f, 0.46f, 1.0f);

    // —— 按钮 ——
    const cocos2d::Color4F kButtonFill(0.08f, 0.10f, 0.13f, 0.94f);
    const cocos2d::Color4F kButtonStroke(0.30f, 0.40f, 0.48f, 1.0f);
    const cocos2d::Color4F kButtonFillPressed(0.16f, 0.50f, 0.58f, 0.94f);
    const cocos2d::Color4F kButtonStrokePressed(0.36f, 0.92f, 0.98f, 1.0f);

    // —— 投影 ——
    const cocos2d::Color4F kShadow(0.0f, 0.0f, 0.0f, 0.30f);

    // —— 文字 ——
    const cocos2d::Color3B kTextPrimary(228, 236, 246);
    const cocos2d::Color3B kTextSecondary(148, 162, 184);
    const cocos2d::Color3B kTextMuted(96, 108, 124);
    const cocos2d::Color3B kTextButton(196, 208, 220);

    // —— 主强调色（品牌青） ——
    const cocos2d::Color3B kAccent(130, 226, 246);

}  // namespace Theme
