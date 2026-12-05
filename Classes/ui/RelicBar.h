#pragma once

#include "cocos2d.h"
#include "core/RelicTable.h"

#include <functional>
#include <string>
#include <vector>

namespace RelicBar {

// 遗物横排。返回的 Node 以左下角为原点，contentSize = 整条宽 × boxSize。
//
// 抽成组件是因为它出现了三次（地图、战斗、奖励）—— 而「看清这件遗物到底
// 改了什么」这件事只该写一遍。三份拷贝的后果不是多写代码，是三处里总有一处
// 会被漏改，然后玩家在那一个界面上永远查不到效果。
//
// onFocus 为空时纯展示。非空时响应鼠标悬停和点击：
// 命中某件遗物回调它，指针移开回调 nullptr。
cocos2d::Node* create(const std::vector<std::string>& relics,
                      float boxSize,
                      float gap,
                      const std::function<void(const ht::RelicDef*)>& onFocus);

}
