#include "core/CharacterTable.h"

#include "core/Keyword.h"

#include <vector>

namespace ht {

namespace {

std::string pct(int value) {
    return std::to_string(value) + "%";
}

const std::vector<CharacterInfo>& table() {
    // 说明里的两个百分比是从 Keyword.h 的常数拼出来的，不手打 "50%"：
    // 这两个数是玩法定下来的，改常数时说明必须跟着变，否则界面就开始撒谎。
    static const std::vector<CharacterInfo> kCharacters = {
        // 叶瞬光 —— 连击
        {
            CharacterId::Ye, Keyword::Combo,
            "虚狩、青溟剑剑主、云岿山小师姐",
            "多段伤害，叠加单次伤害实现爆发",
            "cloudGlow", "portrait_ye"
        },

        // 琉音 —— 失衡
        {
            CharacterId::Liu, Keyword::Stagger,
            "工号 2493 金牌客服、黑枝裁决官",
            "将敌人打入失衡状态无法行动，倒地期间受到伤害增加 " +
                pct(kStaggerDamageBonusPct),
            "lastCall", "portrait_liu"
        },

        // 挽昼 —— 烬痕
        {
            CharacterId::Wan, Keyword::Ember,
            "初代虚狩、巢主空洞的结使、邦布的发明人",
            "记录 " + pct(kEmberRecordPct) + " 的伤害，结算烬痕造成真伤；" +
                "烬痕每回合消退 " + std::to_string(kEmberDecayPerTurn) + " 点",
            "mirageCore", "portrait_wan"
        },
    };
    return kCharacters;
}

}

const std::vector<const CharacterInfo*>& playableCharacters() {
    // 指针只在这里取一次：table() 是函数内静态量，地址在整个进程里不变，
    // 界面拿着指针到场景销毁都不会悬空。
    static const std::vector<const CharacterInfo*> kList = []() {
        std::vector<const CharacterInfo*> out;
        for (const CharacterInfo& info : table()) {
            out.push_back(&info);
        }
        return out;
    }();
    return kList;
}

const CharacterInfo* characterInfo(CharacterId id) {
    for (const CharacterInfo& info : table()) {
        if (info.id == id) {
            return &info;
        }
    }
    return nullptr;
}

}
