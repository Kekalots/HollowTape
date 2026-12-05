#include "core/RunHistory.h"

#include <algorithm>
#include <cstdlib>

namespace {

// 存档行格式：
//   HTH1
//   1|0|11|43|70|126|1767000000|strike;strike;reflect+|cloudGlow,shark
//   0|2|6|0|70|54|1767001234|ward;ward;mirageCore
//
// 每行一条记录，字段固定 9 个；空列表就是空字段（连续两个 '|'）。
// 牌与遗物的 id 只由小写字母、数字、下划线、加号组成，所以 ',' 和 '|' 不会冲突。
const char* kHeader = "HTH1";
constexpr int kFieldCount = 9;

std::vector<std::string> split(const std::string& text, char sep) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : text) {
        if (c == sep) {
            out.push_back(cur);
            cur.clear();
        } else {
            cur.push_back(c);
        }
    }
    out.push_back(cur);
    return out;
}

std::string join(const std::vector<std::string>& items, char sep) {
    std::string out;
    for (size_t i = 0; i < items.size(); ++i) {
        if (i > 0) {
            out.push_back(sep);
        }
        out += items[i];
    }
    return out;
}

int toInt(const std::string& text) {
    return static_cast<int>(std::strtol(text.c_str(), nullptr, 10));
}

std::int64_t toInt64(const std::string& text) {
    return static_cast<std::int64_t>(std::strtoll(text.c_str(), nullptr, 10));
}

std::string trimCR(std::string line) {
    while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) {
        line.pop_back();
    }
    return line;
}

}

namespace ht {

void pushRecord(std::vector<RunRecord>& list, const RunRecord& record) {
    list.insert(list.begin(), record);
    if (list.size() > kMaxRecords) {
        list.resize(kMaxRecords);
    }
}

std::string serializeHistory(const std::vector<RunRecord>& list) {
    std::string out = kHeader;
    for (const RunRecord& rec : list) {
        out.push_back('\n');
        out += rec.cleared ? "1" : "0";
        out.push_back('|');
        out += std::to_string(static_cast<int>(rec.character));
        out.push_back('|');
        out += std::to_string(rec.steps);
        out.push_back('|');
        out += std::to_string(rec.hp);
        out.push_back('|');
        out += std::to_string(rec.maxHp);
        out.push_back('|');
        out += std::to_string(rec.coins);
        out.push_back('|');
        out += std::to_string(rec.time);
        out.push_back('|');
        out += join(rec.deck, ',');
        out.push_back('|');
        out += join(rec.relics, ',');
    }
    return out;
}

bool deserializeHistory(const std::string& text, std::vector<RunRecord>* out) {
    if (out == nullptr) {
        return false;
    }
    out->clear();
    if (text.empty()) {
        return true;
    }

    std::vector<std::string> lines = split(text, '\n');
    if (lines.empty() || trimCR(lines[0]) != kHeader) {
        return false;
    }

    std::vector<RunRecord> parsed;
    for (size_t i = 1; i < lines.size(); ++i) {
        const std::string line = trimCR(lines[i]);
        if (line.empty()) {
            continue;
        }

        const std::vector<std::string> fields = split(line, '|');
        if (static_cast<int>(fields.size()) != kFieldCount) {
            return false;   // 少一列或多一列都说明这行不是我们写的
        }

        RunRecord rec;
        rec.cleared = (fields[0] == "1");
        rec.character = static_cast<CharacterId>(toInt(fields[1]));
        rec.steps = toInt(fields[2]);
        rec.hp = toInt(fields[3]);
        rec.maxHp = toInt(fields[4]);
        rec.coins = toInt(fields[5]);
        rec.time = toInt64(fields[6]);
        if (!fields[7].empty()) {
            rec.deck = split(fields[7], ',');
        }
        if (!fields[8].empty()) {
            rec.relics = split(fields[8], ',');
        }

        // 角色认不出来的记录没有意义（连"谁打的"都显示不出来），直接判整份坏掉。
        if (rec.character != CharacterId::Ye && rec.character != CharacterId::Liu &&
            rec.character != CharacterId::Wan) {
            return false;
        }
        parsed.push_back(rec);
    }

    *out = parsed;
    return true;
}

std::vector<DeckEntry> summarizeDeck(const std::vector<std::string>& deck) {
    std::vector<DeckEntry> out;
    for (const std::string& id : deck) {
        auto it = std::find_if(out.begin(), out.end(),
                               [&id](const DeckEntry& entry) { return entry.id == id; });
        if (it != out.end()) {
            ++it->count;
            continue;
        }
        DeckEntry entry;
        entry.id = id;
        entry.count = 1;
        if (const CardDef* card = findCard(id)) {
            entry.name = card->name;
        } else {
            // 表里没有这张牌（旧版本存档、或者以后删了某张牌）。
            // 直接把 id 摆出来：显示"未知"的话，玩家看不出这一局到底带了什么。
            entry.name = id;
        }
        out.push_back(entry);
    }
    return out;
}

}
