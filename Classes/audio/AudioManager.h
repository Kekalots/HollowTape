#pragma once

// HollowTape 音频层：所有音效都从这里出，业务代码不直接碰 AudioEngine。
// 音效文件是程序生成的占位 WAV（Resources/audio/*.wav），
// 以后拿到正式素材直接同名覆盖即可，这里一行都不用改。
namespace AudioManager {

// 进入第一个场景前调用一次，预加载全部音效。
void init();

// 各游戏事件音效。文件缺失时 play2d 返回 -1，静默失败，不会崩。
void playClick();   // 按钮点击
void playCard();    // 出牌
void playDraw();    // 抽牌
void playDamage();  // 受击
void playBlock();   // 获得护盾
void playHeal();    // 回血
void playEnemy();   // 敌人攻击
void playVictory(); // 战斗胜利
void playDefeat();  // 战斗失败
void playRelic();   // 获得遗物

} // namespace AudioManager
