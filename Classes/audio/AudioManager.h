#pragma once

// HollowTape 音频层：所有 BGM 和音效都从这里出，业务代码不直接碰 AudioEngine。
// 正式素材位于 Resources/audio/bgm/（五首 Ogg 背景音乐）和 Resources/audio/sfx/（二十个 WAV 音效）。
// 文件缺失时 play2d 返回 -1，静默失败，不会崩。
namespace AudioManager {

// 五首背景音乐，对应不同场景。
enum class Bgm {
    Menu,   // 主菜单、选人
    Map,    // 地图与探索
    Shop,   // 商店
    Battle, // 普通战斗
    Boss,   // Boss 战
};

// 进入第一个场景前调用一次，预加载常用音效。
void init();

// ---- 背景音乐 ----
void playBgm(Bgm track);         // 切换到指定轨道（循环播放；已在该轨道则忽略）
void stopBgm();                  // 停止背景音乐
void setBgmVolume(float volume); // 0.0 ~ 1.0，作用于当前轨道和之后播放的轨道

// ---- 音效 ----
void playClick();         // 按钮点击
void playConfirm();       // 确认
void playError();         // 操作无效
void playCassetteStart(); // 开始游戏时按下磁带播放键
void playDraw();          // 抽牌
void playCard();          // 出牌
void playCardDiscard();   // 弃牌
void playDamage();        // 受击
void playBlock();         // 获得护盾
void playHeal();          // 回血
void playEnemy();         // 敌人攻击
void playStaggerBreak();  // 失衡打断
void playRewardCoin();    // 获得金币
void playRelic();         // 获得遗物
void playVictory();       // 战斗胜利
void playDefeat();        // 战斗失败
void playYeCombo();       // 叶瞬光 · 连击剑风
void playLiuDial();       // 琉音 · 拨号
void playLiuHangup();     // 琉音 · 挂断
void playWanEmber();      // 挽昼 · 烬痕爆发

} // namespace AudioManager
