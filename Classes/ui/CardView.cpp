#include "ui/CardView.h"
#include "ui/CardArtwork.h"
#include "ui/UIKit.h"
#include "ui/Theme.h"

#include <algorithm>
#include <cmath>

USING_NS_CC;

namespace CardView {

namespace {

const float kBaseWidth = 138.0f;

struct DeckSkin {
    Color3B accent;
    Color3B bodyInk;
    Color4F caseColor;
    Color4F body;
    Color4F title;
    float cut;
};

DeckSkin deckSkin(ht::CharacterId owner, bool dim) {
    if (dim) {
        return {{154, 174, 184}, {166, 182, 187}, {0.085f, 0.10f, 0.13f, 1.0f},
                {0.093f, 0.11f, 0.14f, 1.0f}, {0.18f, 0.21f, 0.26f, 1.0f}, 12.0f};
    }
    switch (owner) {
        case ht::CharacterId::Ye:
            return {{244, 82, 64}, {45, 37, 35}, {0.145f, 0.112f, 0.105f, 1.0f},
                    {0.94f, 0.887f, 0.80f, 1.0f}, {0.56f, 0.115f, 0.09f, 1.0f}, 16.0f};
        case ht::CharacterId::Liu:
            return {{43, 231, 199}, {220, 233, 229}, {0.125f, 0.15f, 0.15f, 1.0f},
                    {0.063f, 0.085f, 0.085f, 1.0f}, {0.105f, 0.205f, 0.184f, 1.0f}, 8.0f};
        case ht::CharacterId::Wan:
            return {{135, 190, 255}, {221, 233, 251}, {0.066f, 0.118f, 0.22f, 1.0f},
                    {0.037f, 0.066f, 0.135f, 1.0f}, {0.105f, 0.235f, 0.49f, 1.0f}, 12.0f};
        case ht::CharacterId::None:
            break;
    }
    return {{160, 190, 202}, {194, 210, 215}, {0.12f, 0.18f, 0.21f, 1.0f},
            {0.068f, 0.087f, 0.10f, 1.0f}, {0.152f, 0.205f, 0.24f, 1.0f}, 12.0f};
}

void drawDeckMark(DrawNode* draw, ht::CharacterId owner, const Vec2& center,
                  float s, const Color4F& color) {
    const auto p = [&](float x, float y) { return center + Vec2(x, y) * s; };
    switch (owner) {
        case ht::CharacterId::Ye:
            draw->drawTriangle(p(-9, -4), p(1, -1), p(9, 7), color);
            draw->drawTriangle(p(-6, -7), p(4, -4), p(9, 2), color);
            break;
        case ht::CharacterId::Liu:
            draw->drawCircle(center, 6.5f * s, 0.0f, 24, false, color);
            draw->drawDot(p(-3.3f, 0.0f), 0.85f * s, color);
            draw->drawDot(p(-1.7f, 2.8f), 0.85f * s, color);
            draw->drawDot(p(1.7f, 2.8f), 0.85f * s, color);
            draw->drawSegment(p(0, -1), p(5, -4), 0.65f * s, color);
            break;
        case ht::CharacterId::Wan:
            draw->drawTriangle(p(-2, -2), p(0, 8), p(2, -2), color);
            draw->drawTriangle(p(-2, 2), p(0, -8), p(2, 2), color);
            draw->drawTriangle(p(-8, 0), p(2, 2), p(2, -2), color);
            draw->drawTriangle(p(8, 0), p(-2, 2), p(-2, -2), color);
            draw->drawDot(p(10, 3), 1.15f * s, color);
            break;
        case ht::CharacterId::None:
            break;
    }
}

void drawCostBadge(DrawNode* face, ht::CharacterId owner, const Vec2& center,
                   float s, const Color4F& accent, const Color4F& dark) {
    const auto p = [&](float x, float y) { return center + Vec2(x, y) * s; };
    switch (owner) {
        case ht::CharacterId::Ye: {
            const Vec2 slash[] = {p(-16, -14), p(9, -14), p(17, 14), p(-16, 14)};
            face->drawPolygon(slash, 4, accent, 1.0f * s, dark);
            face->drawSegment(p(-11, -14), p(-11, 14), 0.75f * s, dark);
            break;
        }
        case ht::CharacterId::Liu:
            face->drawDot(center, 17.0f * s, dark);
            face->drawDot(center, 14.0f * s, accent);
            face->drawCircle(center, 16.0f * s, 0.0f, 32, false, accent);
            break;
        case ht::CharacterId::Wan:
            UIKit::drawCutPanel(face, p(-16, -14), Size(32.0f * s, 28.0f * s),
                               accent, dark, 7.0f * s);
            face->drawSegment(p(-10, -10), p(10, -10), 0.55f * s, dark);
            break;
        case ht::CharacterId::None:
            UIKit::drawCutPanel(face, p(-14, -14), Size(28.0f * s, 28.0f * s),
                               accent, dark, 5.0f * s);
            break;
    }
}

void drawTitlePlate(DrawNode* face, ht::CharacterId owner, const Rect& strip,
                    float s, const DeckSkin& skin) {
    const float left = strip.getMinX();
    const float right = strip.getMaxX();
    const float low = strip.getMinY();
    const float high = strip.getMaxY();
    const Color4F accent(skin.accent);
    switch (owner) {
        case ht::CharacterId::Ye: {
            const Vec2 ribbon[] = {{left, low}, {right - 8.0f * s, low}, {right, high}, {left, high}};
            face->drawPolygon(ribbon, 4, skin.title, 0.0f, accent);
            face->drawSegment({left + 1.0f * s, low + 1.0f * s},
                              {right - 9.0f * s, low + 1.0f * s}, 0.55f * s, accent);
            break;
        }
        case ht::CharacterId::Liu:
            UIKit::drawPanel(face, strip.origin, strip.size, skin.title, 5.0f * s,
                             Color4F(accent.r, accent.g, accent.b, 0.8f), 0.85f * s);
            face->drawDot({left + 6.0f * s, (low + high) * 0.5f}, 1.55f * s, accent);
            face->drawDot({right - 6.0f * s, (low + high) * 0.5f}, 1.55f * s, accent);
            break;
        case ht::CharacterId::Wan:
            UIKit::drawCutPanel(face, strip.origin, strip.size, skin.title, accent, 7.0f * s);
            face->drawSegment({left + 11.0f * s, low + 2.0f * s},
                              {right - 4.0f * s, low + 2.0f * s}, 0.55f * s, accent);
            break;
        case ht::CharacterId::None:
            face->drawSolidRect(strip.origin, Vec2(right, high), skin.title);
            break;
    }
}

Sprite* createArtwork(const ht::CardDef& card, const Size& window) {
    const auto tile = CardArtwork::find(card);
    if (!tile.path) {
        return nullptr;
    }
    auto* cache = Director::getInstance()->getTextureCache();
    auto* texture = cache->getTextureForKey(tile.path);
    if (!texture && FileUtils::getInstance()->isFileExist(tile.path)) {
        texture = cache->addImage(tile.path);
    }
    if (!texture) {
        return nullptr;
    }

    const Size atlas = texture->getContentSize();
    const Size cell(atlas.width / CardArtwork::kColumns, atlas.height / CardArtwork::kRows);
    const int column = tile.index % CardArtwork::kColumns;
    const int row = tile.index / CardArtwork::kColumns;
    // 留出栅格边线，再按卡面的画窗比例居中裁切。
    const float aspect = window.width / window.height;
    const float width = std::min(cell.width * 0.96f, cell.height * 0.92f * aspect);
    const float height = width / aspect;
    const Rect crop((column + 0.5f) * cell.width - width * 0.5f,
                    (row + 0.5f) * cell.height - height * 0.5f, width, height);
    auto* sprite = Sprite::createWithTexture(texture, crop);
    sprite->setScale(window.width / width);
    return sprite;
}

int fontAt(float base, float scale) {
    const int size = static_cast<int>(std::lround(base * scale));
    return size < 10 ? 10 : size;
}

// 升级前后的对比要用同一批标签，统一在这里取，免得卡面正文和对比行各喊一套名字。
const char* effectLabel(ht::EffectKind kind) {
    switch (kind) {
        case ht::EffectKind::Damage:       return "伤害";
        case ht::EffectKind::Block:        return "护盾";
        case ht::EffectKind::Stagger:      return "失衡";
        case ht::EffectKind::Draw:         return "抽";
        case ht::EffectKind::Energy:       return "回能";
        case ht::EffectKind::KeywordMod:   return "关键字";
        case ht::EffectKind::ForceStagger: return "强制失衡";
        case ht::EffectKind::ExtendStagger: return "续行";
        case ht::EffectKind::EmberBurst:    return "结算";
        case ht::EffectKind::StaggerPct:    return "失衡";
        case ht::EffectKind::SelfDamage:    return "扣血";
        case ht::EffectKind::DamageFromStaggerPct:  return "真伤";
        case ht::EffectKind::BlockFromTargetStagger: return "护盾";
        case ht::EffectKind::EnergyPerHalfStaggered: return "回能";
        case ht::EffectKind::DamagePerStaggerCardPlayed: return "伤害";
        case ht::EffectKind::ReduceStagger: return "失衡";
        case ht::EffectKind::Heal:          return "回复";
        case ht::EffectKind::AddEmber:      return "烬痕";
        case ht::EffectKind::DoubleEmber:   return "烬痕";
        case ht::EffectKind::ClearEmber:    return "烬痕";
        case ht::EffectKind::DamagePerEmberBurst: return "伤害";
        case ht::EffectKind::BlockPerEmberBurst:  return "护盾";
        case ht::EffectKind::CostPerEmberBurst:   return "费用";
    }
    return "";
}

// 连击段数的显示形式。X 是「按实付能量算」，卡面上就该写 X 而不是某个定值；
// 「X-1」同理 —— 写死成 2 的话，玩家永远不知道它随能量涨。
std::string hitsText(int hits) {
    if (hits == ht::kHitsFromEnergy) {
        return std::string("X");
    }
    if (hits == ht::kHitsFromEnergyMinusOne) {
        return std::string("X-1");
    }
    return std::to_string(hits);
}

}

Color3B rarityColor(ht::Rarity rarity) {
    switch (rarity) {
        case ht::Rarity::Common:    return Color3B(112, 196, 138);   // 绿
        case ht::Rarity::Uncommon:  return Color3B(98, 158, 236);    // 蓝
        case ht::Rarity::Rare:      return Color3B(178, 126, 230);   // 紫
        case ht::Rarity::Legendary: return Color3B(238, 166, 88);    // 橙
    }
    return Color3B(112, 196, 138);
}

Color4F rarityStroke(ht::Rarity rarity, bool dim) {
    if (dim) {
        return Color4F(0.17f, 0.19f, 0.22f, 1.0f);
    }
    const Color3B c = rarityColor(rarity);
    // 描边用 0.62 倍的品质色：够认得出是哪一档，又不会盖过顶部的亮色带。
    return Color4F(c.r / 255.0f * 0.62f,
                   c.g / 255.0f * 0.62f,
                   c.b / 255.0f * 0.62f,
                   1.0f);
}

std::string describe(const ht::CardDef& card) {
    std::string text;
    for (const ht::Effect& e : card.effects) {
        switch (e.kind) {
            case ht::EffectKind::Damage: {
                // 「若失衡」「若有烬痕」这两段要和普通伤害区分开，否则一张牌上出现两行
                // 「伤害 10 / 伤害 6」，玩家会以为是打两次 6。
                if (e.cond == ht::EffectCond::TargetStunned) {
                    text += StringUtils::format("若失衡 +%d\n", e.amount);
                } else if (e.cond == ht::EffectCond::TargetHasEmber) {
                    text += StringUtils::format("若有烬痕 +%d\n", e.amount);
                } else if (e.cond == ht::EffectCond::TargetStaggerAboveHalf) {
                    // 剪刀的第二刀。写「若失衡过半」而不是「若失衡」——
                    // 倒地也是失衡，但这里要的是「条过半」，两者不是一件事。
                    text += StringUtils::format("若失衡过半 +%d\n", e.amount);
                } else if (e.cond == ht::EffectCond::HandNoStaggerCard) {
                    // 送客：条件写在伤害前面，因为「没有门槛的 30 点群体」太扎眼。
                    text += "若手牌无失衡牌\n";
                    text += StringUtils::format(card.aoe ? "全体伤害 %d\n" : "伤害 %d\n",
                                                e.amount);
                } else {
                    text += StringUtils::format(card.aoe ? "全体伤害 %d\n" : "伤害 %d\n", e.amount);
                }
                const bool conditional = (e.cond != ht::EffectCond::Always);

                // 连击单独占一行：它是这张牌的核心信息，拼进「伤害 5」后面
                // 会和牌名、其他数值挤成一片，扫牌时最先要看到的反而是这句。
                //
                // 只要是连击流派的牌就显示这一行，哪怕段数是 1 ——
                // 玩家需要一眼认出「这张是吃连击加成的牌」，而不是靠数字去猜。
                // 条件段已经用「若失衡」标过了，不再重复贴连击。
                if (e.hits != 1 || (!conditional && card.keyword == ht::Keyword::Combo)) {
                    text += StringUtils::format("连击 %s\n", hitsText(e.hits).c_str());
                }
                break;
            }
            case ht::EffectKind::Block:
                text += StringUtils::format("护盾 %d\n", e.amount);
                break;
            case ht::EffectKind::Stagger:
                text += StringUtils::format("失衡 %d\n", e.amount);
                break;
            // 写「1/4」而不是「失衡 25」：玩家要判断的是「这一下能推掉多少条」，
            // 一个百分比还得在心里乘一次条长，那就不用写了。
            case ht::EffectKind::StaggerPct:
                text += StringUtils::format("固定失衡 %s\n",
                                            ht::staggerPctText(e.amount).c_str());
                break;
            case ht::EffectKind::ForceStagger:
                text += "强制失衡\n";
                break;
            case ht::EffectKind::ExtendStagger:
                text += StringUtils::format("倒地 +%d 回合\n", e.amount > 0 ? e.amount : 1);
                break;
            case ht::EffectKind::Draw:
                // 「击杀」两个字是这一行唯一要看的东西：此行，共赴前路的抽牌
                // 不是白给的，没打死人就什么都没有。条件不写出来，
                // 卡面读起来就是「打 15 还送一张牌」，那张牌会被当成必组件。
                text += (e.cond == ht::EffectCond::KillThisCard)
                    ? StringUtils::format("击杀 抽 %d 张\n", e.amount)
                    : StringUtils::format("抽 %d 张\n", e.amount);
                break;
            case ht::EffectKind::Energy:
                text += (e.cond == ht::EffectCond::KillThisCard)
                    ? StringUtils::format("击杀 能量 +%d\n", e.amount)
                    : StringUtils::format("能量 +%d\n", e.amount);
                break;
            case ht::EffectKind::KeywordMod: {
                // 关键字修正的卡面写法跟游戏里念出来的一样：「连击 +1」。
                // 改哪个关键字以效果自己声明的为准 —— 归尘不是连击牌，
                // 但它写的是「连击 -1」，这里必须念出连击而不是念出「无」。
                //
                // amount 为 0 表示「这条代价已经没有了」（归尘的升级形态），
                // 卡面上不该出现一行「连击 +0」。
                if (e.amount == 0) {
                    break;
                }
                const ht::Keyword target = (e.keyword != ht::Keyword::None)
                    ? e.keyword : card.keyword;
                text += StringUtils::format("%s %+d\n", ht::keywordName(target), e.amount);
                break;
            }
            case ht::EffectKind::EmberBurst:
                // 卡面写「结算烬痕」而不是内部的「烬爆」：玩家脑子里那句话是
                // 「消耗目标所有烬痕」，卡面就该念同一句。
                // 「结算两次」写成 ×2 而不是「结算 2」—— 读出来是
                // 「同一份烬痕算两遍」，不是「消耗 2 点烬痕」。
                text += (e.amount > 1)
                    ? StringUtils::format("结算烬痕 ×%d\n", e.amount)
                    : std::string("结算烬痕\n");
                break;
            case ht::EffectKind::SelfDamage:
                // 写「扣血」而不是「自伤」：玩家算的是「这一下要花我多少血」，
                // 「伤」字容易被读成挨打，而它恰恰不吃护盾、不吃减伤。
                text += StringUtils::format("扣血 %d\n", e.amount);
                break;

            // —— 琉音那四张「读条」的牌 ——
            //
            // 卡面只写换算关系，不写死点数：点数随目标条长和场面变化，
            // 写死一个「20」会让玩家以为打首领也是 20。
            case ht::EffectKind::DamageFromStaggerPct:
                text += (e.amount == 50)
                    ? std::string("群体真伤\n= 失衡值的一半\n")
                    : StringUtils::format("群体真伤\n= 失衡值的 %d%%\n", e.amount);
                break;
            case ht::EffectKind::BlockFromTargetStagger:
                text += "护盾\n= 目标失衡值\n";
                break;
            case ht::EffectKind::EnergyPerHalfStaggered:
                // 「失衡」两个字必须写出来。原来只写「过半敌数」，
                // 玩家会以为过半的是血量或者回合数 —— 它数的是**条**，不是场面血量。
                //
                // 分成两行是因为「= 失衡过半敌人数」有七个字，一行塞进 138 宽的
                // 卡面里会被整块缩到 0.94，读起来比邻座的字小一号。
                text += "回能\n= 失衡过半敌人数\n";
                if (e.amount > 0) {
                    // 升级那 1 点是「白送的一只」，写「额外」比单写「+1」清楚。
                    text += StringUtils::format("额外 +%d\n", e.amount);
                }
                break;
            case ht::EffectKind::DamagePerStaggerCardPlayed:
                // 「已打出的」是这张牌最容易被读错的地方：不写它，
                // 「失衡牌数」会被当成目标身上还剩几条失衡，而这数的是**本场打出过的张数**。
                //
                // 拆成三行，每行都在六个字以内，卡面正文能保持原字号不缩。
                text += StringUtils::format("伤害\n= 已打出的\n失衡牌数 ×%d\n", e.amount);
                break;
            case ht::EffectKind::ReduceStagger:
                // 写「全体」：这张牌扫全场，不选目标。
                text += StringUtils::format("全体失衡 -%d\n", e.amount);
                break;
            case ht::EffectKind::Heal:
                text += StringUtils::format("回复 %d 血\n", e.amount);
                break;

            // —— 挽昼的四张「直接动烬痕」的牌 ——
            //
            // 它们只在敌人身上那个数字上做文章，一行一个动作，不写换算关系。
            case ht::EffectKind::AddEmber:
                text += StringUtils::format("烬痕 +%d\n", e.amount);
                break;
            case ht::EffectKind::DoubleEmber:
                text += "烬痕翻倍\n";
                break;
            case ht::EffectKind::ClearEmber:
                // 写「清空」而不是「结算」：这张牌最容易被误解的地方就是
                // 玩家以为它会先把烬痕换成伤害。它是撕账本，不是收账。
                text += "清空烬痕\n";
                break;
            case ht::EffectKind::DamagePerEmberBurst:
            case ht::EffectKind::BlockPerEmberBurst: {
                // 基础值 + 每结算一次的增量。写成两行而不是「4(+4/次)」：
                // 卡面本来就窄，括号一挤就折行，折出来的两半谁也读不懂。
                const bool hurt = (e.kind == ht::EffectKind::DamagePerEmberBurst);
                text += StringUtils::format(hurt ? "伤害 %d\n" : "护盾 %d\n", e.amount);
                if (e.amount2 > 0) {
                    text += StringUtils::format("每结算+%d\n", e.amount2);
                }
                break;
            }
            case ht::EffectKind::CostPerEmberBurst:
                text += StringUtils::format("每结算-%d费\n", e.amount);
                break;
        }
    }
    // 带烬痕的伤害牌要让玩家看出「打出去会留痕」，但只写关键字本身，不写比例。
    //
    // 「50%」是流派的定义，不是这张牌的数值：同一句话印在二十张牌上，
    // 既占掉了卡面最紧的那一行，也让人以为每张牌的比例可能不同。
    // 讲机制的地方只有一处 —— 选人界面那一屏。
    bool leavesEmber = false;
    if (card.keyword == ht::Keyword::Ember) {
        for (const ht::Effect& e : card.effects) {
            // 两种伤害出口都要看：普通 Damage，以及永昼之炬那种
            // “基础值 + 每结算一次”的 DamagePerEmberBurst。
            // 后者目前挂在关键字为 None 的牌上（只读账本，不写账本），
            // 但这条判断按「效果会不会掉血」写，而不是按某张牌写 ——
            // 将来谁给它挂上烬痕关键字，卡面就会自动多那一行。
            if (e.kind == ht::EffectKind::Damage ||
                e.kind == ht::EffectKind::DamagePerEmberBurst) {
                leavesEmber = true;
                break;
            }
        }
    }
    if (leavesEmber) {
        text += "\n烬痕";
    }

    if (!text.empty() && text.back() == '\n') {
        text.pop_back();
    }
    return text;
}

Color3B upgradedColor() {
    return Color3B(242, 210, 150);
}

std::string upgradeDelta(const ht::CardDef& base) {
    const ht::CardDef* up = ht::findUpgrade(base.id);
    if (up == nullptr) {
        return std::string();
    }

    std::vector<std::string> parts;

    // 顺序跟着卡面正文走：先费用，再按效果在列表里的顺序。
    // 玩家看到的两行数值顺序一致，扫视时不需要重新定位。
    if (base.cost != up->cost) {
        const std::string from = (base.cost == ht::kCostX) ? std::string("X")
                                                           : std::to_string(base.cost);
        const std::string to = (up->cost == ht::kCostX) ? std::string("X")
                                                        : std::to_string(up->cost);
        parts.push_back(StringUtils::format("费 %s→%s", from.c_str(), to.c_str()));
    }

    // 升级形态的效果与基础牌逐项对应（只改数值，不加新效果），所以按下标对齐就够了。
    // 万一以后真有「拆招换招」式的升级，kind 对不上就跳过，宁可少显示一行，也不写错一句。
    const std::size_t n = std::min(base.effects.size(), up->effects.size());
    for (std::size_t i = 0; i < n; ++i) {
        const ht::Effect& from = base.effects[i];
        const ht::Effect& to = up->effects[i];
        if (from.kind != to.kind) {
            // 此愿的两级不是改数字，是把「清空烬痕」换成「结算烬痕」——
            // 按 kind 直接跳过的话，锻造界面那一行会是空的，
            // 而玩家要判断的恰恰是这一点：多花这一锻，账本是撕还是收。
            if (from.kind == ht::EffectKind::ClearEmber &&
                to.kind == ht::EffectKind::EmberBurst) {
                parts.push_back("清空 → 结算");
            }
            continue;
        }
        if (from.amount != to.amount) {
            // 固定失衡是按比例写的，对比行也得按比例念 ——
            // 「失衡 25→33」没人看得懂，「1/4→1/3」一眼就明白强了多少。
            if (from.kind == ht::EffectKind::StaggerPct) {
                parts.push_back(StringUtils::format("失衡 %s→%s",
                                                    ht::staggerPctText(from.amount).c_str(),
                                                    ht::staggerPctText(to.amount).c_str()));
            } else if (from.kind == ht::EffectKind::KeywordMod) {
                // 关键字的对比要念出改的是哪个流形（「连击 -1→无」）：
                // 归尘的升级不是把 -1 变成 0 点，而是这条代价整个没了。
                const ht::Keyword target = (from.keyword != ht::Keyword::None)
                    ? from.keyword : base.keyword;
                const std::string toText = (to.amount == 0)
                    ? std::string("无")
                    : StringUtils::format("%+d", to.amount);
                parts.push_back(StringUtils::format("%s %+d→%s",
                                                    ht::keywordName(target),
                                                    from.amount, toText.c_str()));
            } else {
                // 条件段的对比也要念出条件，否则「拨打用户即刻停机」的对比行
                // 会写成「伤害 25→33 · 伤害 6→8」，两行都叫伤害，看不出哪个是条件段。
                const char* label = effectLabel(from.kind);
                std::string name = label;
                if (from.cond == ht::EffectCond::TargetStunned) {
                    name = "若失衡";
                } else if (from.cond == ht::EffectCond::TargetHasEmber) {
                    name = "若有烬痕";
                } else if (from.cond == ht::EffectCond::TargetStaggerAboveHalf) {
                    name = "若失衡过半";
                } else if (from.cond == ht::EffectCond::HandNoStaggerCard) {
                    name = "若手牌无失衡牌";
                } else if (from.cond == ht::EffectCond::KillThisCard) {
                    name = "若击杀";
                }
                parts.push_back(StringUtils::format("%s %d→%d", name.c_str(),
                                                    from.amount, to.amount));
            }
        }
        // 「每结算一次的增量」是这一类牌升级的全部内容（永昼之炬 5→8、
        // 长暗终焉 4→6）—— 只比 amount 的话，这两个升级看起来什么都没变。
        if (from.amount2 != to.amount2) {
            parts.push_back(StringUtils::format("每结算 +%d→+%d",
                                                from.amount2, to.amount2));
        }
        if (from.hits != to.hits) {
            parts.push_back(StringUtils::format("连击 %s→%s",
                                                hitsText(from.hits).c_str(),
                                                hitsText(to.hits).c_str()));
        }
    }

    // 升级多出来的效果（斩邪祟的「抽 1 张」）。
    // 按下标对齐只能比到两边都有的那几项，多出来的一条得单独念，
    // 否则「升级了什么」这一行会是空的 —— 而它恰恰是锻打时唯一要看的信息。
    for (std::size_t i = n; i < up->effects.size(); ++i) {
        const ht::Effect& extra = up->effects[i];
        switch (extra.kind) {
            case ht::EffectKind::Draw:
                parts.push_back(StringUtils::format("抽 %d 张", extra.amount));
                break;
            case ht::EffectKind::Energy:
                parts.push_back(StringUtils::format("能量 %+d", extra.amount));
                break;
            case ht::EffectKind::Block:
                parts.push_back(StringUtils::format("护盾 %d", extra.amount));
                break;
            case ht::EffectKind::Damage:
                parts.push_back(StringUtils::format("伤害 %d", extra.amount));
                break;
            case ht::EffectKind::SelfDamage:
                parts.push_back(StringUtils::format("扣血 %d", extra.amount));
                break;
            case ht::EffectKind::EmberBurst:
                // 曦生的升级：翻倍之后接一次结算。多出来的这一条必须念出来，
                // 否则那一锻在界面上等于没写。
                parts.push_back(extra.amount > 1
                    ? StringUtils::format("结算烬痕 ×%d", extra.amount)
                    : std::string("结算烬痕"));
                break;
            case ht::EffectKind::AddEmber:
                parts.push_back(StringUtils::format("烬痕 +%d", extra.amount));
                break;
            case ht::EffectKind::KeywordMod: {
                const ht::Keyword target = (extra.keyword != ht::Keyword::None)
                    ? extra.keyword : up->keyword;
                parts.push_back(StringUtils::format("%s %+d",
                                                    ht::keywordName(target), extra.amount));
                break;
            }
            default:
                // 其他效果在升级里还没出现过，不猜文案 —— 宁可少一行，也不写错一句。
                break;
        }
    }

    std::string out;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i > 0) {
            out += " · ";
        }
        out += parts[i];
    }
    return out;
}

Node* create(const ht::CardDef& card, const Size& size, bool dim, int costOverride) {
    const int shownCost = (costOverride == ht::kCostAsIs) ? card.cost : costOverride;
    auto* node = Node::create();
    node->setContentSize(size);
    node->setAnchorPoint(Vec2(0.0f, 0.0f));

    const float w = size.width;
    const float h = size.height;
    const float s = w / kBaseWidth;
    const DeckSkin skin = deckSkin(card.owner, dim);
    const Color4F accent(skin.accent);
    const Color4F edge(accent.r, accent.g, accent.b, dim ? 0.48f : 0.8f);
    const Color4F trim = card.upgraded && !dim ? Color4F(upgradedColor()) : edge;
    const Color4F clear(0.0f, 0.0f, 0.0f, 0.0f);
    const Color4F badgeBase(0.045f, 0.053f, 0.071f, 0.95f);
    const Color3B rankColor = dim ? Color3B(145, 160, 171) : rarityColor(card.rarity);

    const std::string rules = describe(card);
    const auto ruleLines = 1 + std::count(rules.begin(), rules.end(), '\n');
    const float artTop = h - 7.0f * s;
    float artHeight = 71.0f * s;
    if (ruleLines <= 2) {
        artHeight = 87.0f * s;
    } else if (ruleLines > 4) {
        artHeight = 52.0f * s;
    }
    const float artBottom = artTop - artHeight;
    const float artInset = 8.0f * s;
    const Vec2 artOrigin(artInset, artBottom);
    const Size artSize(w - 2.0f * artInset, artHeight);
    const float footerTop = 22.0f * s;
    const Rect titleStrip(6.0f * s, artBottom - 19.0f * s, w - 12.0f * s, 23.0f * s);
    const Vec2 costCenter(23.0f * s, artTop - 16.0f * s);
    const Vec2 markCenter(w - 20.0f * s, artBottom + 14.0f * s);

    auto* frame = DrawNode::create();
    const float cut = skin.cut * s;
    UIKit::drawCutPanel(frame, Vec2(3.0f * s, -3.0f * s), size, Theme::kShadow, clear, cut);
    UIKit::drawCutPanel(frame, Vec2::ZERO, size, skin.caseColor, trim, cut);
    frame->drawSolidRect(Vec2(5.0f * s, footerTop),
                         Vec2(w - 5.0f * s, titleStrip.getMinY() + 2.0f * s), skin.body);
    frame->drawSolidRect(artOrigin, Vec2(w - artInset, artTop), skin.body);
    node->addChild(frame, 0);

    if (auto* artwork = createArtwork(card, artSize)) {
        artwork->setPosition(Vec2(w * 0.5f, artBottom + artHeight * 0.5f));
        if (dim) {
            artwork->setColor(Color3B(126, 132, 148));
        }
        node->addChild(artwork, 1);
    }

    auto* face = DrawNode::create();
    face->drawRect(artOrigin, Vec2(w - artInset, artTop), edge);
    face->drawSolidRect(Vec2(7.0f * s, h - 5.0f * s),
                        Vec2(54.0f * s, h - 3.0f * s), trim);
    face->drawSolidRect(Vec2(5.0f * s, footerTop),
                        Vec2(w - 5.0f * s, footerTop + 1.0f * s), edge);
    drawTitlePlate(face, card.owner, titleStrip, s, skin);
    UIKit::drawCutPanel(face, markCenter - Vec2(12.0f * s, 10.0f * s),
                       Size(24.0f * s, 20.0f * s), badgeBase, clear, 4.0f * s);
    drawDeckMark(face, card.owner, markCenter, s, accent);

    Color4F costFill = accent;
    if (!dim && card.owner == ht::CharacterId::Ye) {
        costFill = Color4F(Color3B(247, 226, 191));
    } else if (!dim && card.owner == ht::CharacterId::Wan) {
        costFill = Color4F(Color3B(192, 223, 251));
    }
    drawCostBadge(face, card.owner, costCenter, s, costFill, badgeBase);
    face->drawDot(Vec2(w - 36.0f * s, 12.0f * s), 1.8f * s, Color4F(rankColor));
    node->addChild(face, 2);

    const std::string costText = (shownCost == ht::kCostX)
        ? std::string("X")
        : StringUtils::format("%d", shownCost);
    auto* cost = UIKit::label(costText, fontAt(21.0f, s), Theme::kInk);
    cost->setPosition(costCenter);
    node->addChild(cost, 3);

    const Color3B nameColor = dim ? Color3B(175, 190, 197)
                                : (card.upgraded ? upgradedColor() : Theme::kTextPrimary);
    auto* nameLabel = UIKit::label(card.name, fontAt(18.5f, s), nameColor);
    nameLabel->setPosition(Vec2(w * 0.5f, titleStrip.getMidY() + 0.35f * s));
    const Size nameSize = nameLabel->getContentSize();
    if (nameSize.width > 0.0f && nameSize.height > 0.0f) {
        const float fit = std::min((w - 31.0f * s) / nameSize.width,
                                   (titleStrip.size.height - 2.0f * s) / nameSize.height);
        nameLabel->setScale(std::min(1.0f, fit));
    }
    node->addChild(nameLabel, 3);

    auto* body = UIKit::label(rules, fontAt(15.0f, s), skin.bodyInk);
    const float bodyTop = titleStrip.getMinY() - 2.0f * s;
    const float bodyBottom = footerTop + 2.0f * s;
    body->setPosition(Vec2(w * 0.5f, (bodyTop + bodyBottom) * 0.5f));
    const Size text = body->getContentSize();
    if (text.width > 0.0f && text.height > 0.0f) {
        const float fit = std::min((w - 19.0f * s) / text.width,
                                   std::max(1.0f, bodyTop - bodyBottom) / text.height);
        body->setScale(std::min(1.0f, fit));
    }
    node->addChild(body, 3);

    const char* footer = ht::needsTarget(card) ? "※ 需目标" : ht::characterName(card.owner);
    if (*footer) {
        auto* mark = UIKit::label(footer, fontAt(11.0f, s),
                                  dim ? skin.bodyInk : Theme::kTextSecondary);
        mark->setAnchorPoint(Vec2(0.0f, 0.5f));
        mark->setPosition(Vec2(18.0f * s, 12.0f * s));
        node->addChild(mark, 3);
    }
    auto* letter = UIKit::label(ht::rarityLetter(card.rarity), fontAt(12.0f, s), rankColor);
    letter->setPosition(Vec2(w - 23.0f * s, 12.0f * s));
    node->addChild(letter, 3);

    return node;
}

}
