#pragma once

#include "core/CardTable.h"

#include <string>
#include <vector>

namespace ht {

// 选人界面上的一张卡。
//
// 名字、流派、音擎说明都不在这里重复抄一遍 —— 它们分别来自 characterName()、
// Keyword 和遗物表。这里只放「只有这一屏才需要」的两样东西：身份头衔，
// 和一行讲机制的说明。
//
// 为什么机制说明放在这儿而不是卡面上：卡面一次只塞得下三四行。
// 把「烬痕 = 掉血的 50%」印在每一张烬痕牌上，等于同一句话印二十遍，
// 还把那点数值空间挤没了。于是三层各说各的那一层：
//   选人界面讲机制（只说一次），卡面只留关键字（「烬痕」），
//   战斗里只留结果（「易伤」）。
struct CharacterInfo {
    CharacterId id = CharacterId::None;
    Keyword keyword = Keyword::None;
    std::string title;      // 身份头衔，跟在名字后面一行
    std::string headline;   // 流派说明，一行。显示在「[流派]」后面
    std::string relicId;    // 起始音擎，说明从遗物表里取，不在这里再写一遍
    std::string portrait;   // 立绘文件名（不含扩展名），放在 Resources/res/ 下
};

// 三位可玩角色，按界面上的左中右顺序：叶瞬光 / 琉音 / 挽昼。
const std::vector<const CharacterInfo*>& playableCharacters();

// 找不到返回 nullptr。
const CharacterInfo* characterInfo(CharacterId id);

}
