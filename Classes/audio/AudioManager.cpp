#include "audio/AudioManager.h"

#include "audio/include/AudioEngine.h"

#include <string>

namespace {

using cocos2d::AudioEngine;

const std::string kSfx = "audio/sfx/";
const std::string kBgm = "audio/bgm/";

const std::string kClick         = kSfx + "click.wav";
const std::string kConfirm       = kSfx + "ui_confirm.wav";
const std::string kError         = kSfx + "ui_error.wav";
const std::string kCassetteStart = kSfx + "cassette_start.wav";
const std::string kDraw          = kSfx + "draw.wav";
const std::string kCard          = kSfx + "card.wav";
const std::string kCardDiscard   = kSfx + "card_discard.wav";
const std::string kDamage        = kSfx + "damage.wav";
const std::string kBlock         = kSfx + "block.wav";
const std::string kHeal          = kSfx + "heal.wav";
const std::string kEnemy         = kSfx + "enemy.wav";
const std::string kStaggerBreak  = kSfx + "stagger_break.wav";
const std::string kRewardCoin    = kSfx + "reward_coin.wav";
const std::string kRelic         = kSfx + "relic.wav";
const std::string kVictory       = kSfx + "victory.wav";
const std::string kDefeat        = kSfx + "defeat.wav";
const std::string kYeCombo       = kSfx + "ye_combo.wav";
const std::string kLiuDial       = kSfx + "liu_dial.wav";
const std::string kLiuHangup     = kSfx + "liu_hangup.wav";
const std::string kWanEmber      = kSfx + "wan_ember.wav";

const std::string kBgmMenu   = kBgm + "menu_funkorama.ogg";
const std::string kBgmMap    = kBgm + "map_machina.ogg";
const std::string kBgmShop   = kBgm + "shop_local_forecast_elevator.ogg";
const std::string kBgmBattle = kBgm + "battle_city_stomper.ogg";
const std::string kBgmBoss   = kBgm + "boss_cyberfighter.ogg";

int gBgmId = AudioEngine::INVALID_AUDIO_ID;
AudioManager::Bgm gCurrentTrack = AudioManager::Bgm::Menu;
bool gBgmStarted = false;
float gBgmVolume = 1.0f;

void play(const std::string& file) {
    AudioEngine::play2d(file, false, 1.0f);
}

const std::string& bgmPath(AudioManager::Bgm track) {
    switch (track) {
        case AudioManager::Bgm::Menu:   return kBgmMenu;
        case AudioManager::Bgm::Map:    return kBgmMap;
        case AudioManager::Bgm::Shop:   return kBgmShop;
        case AudioManager::Bgm::Battle: return kBgmBattle;
        case AudioManager::Bgm::Boss:   return kBgmBoss;
    }
    return kBgmMenu;
}

} // namespace

namespace AudioManager {

void init() {
    // BGM 文件较大，等第一次播放时再加载；这里只预加载高频音效。
    AudioEngine::preload(kClick);
    AudioEngine::preload(kConfirm);
    AudioEngine::preload(kError);
    AudioEngine::preload(kCassetteStart);
    AudioEngine::preload(kDraw);
    AudioEngine::preload(kCard);
    AudioEngine::preload(kCardDiscard);
    AudioEngine::preload(kDamage);
    AudioEngine::preload(kBlock);
    AudioEngine::preload(kHeal);
    AudioEngine::preload(kEnemy);
    AudioEngine::preload(kStaggerBreak);
    AudioEngine::preload(kRewardCoin);
    AudioEngine::preload(kRelic);
    AudioEngine::preload(kVictory);
    AudioEngine::preload(kDefeat);
    AudioEngine::preload(kYeCombo);
    AudioEngine::preload(kLiuDial);
    AudioEngine::preload(kLiuHangup);
    AudioEngine::preload(kWanEmber);
}

void playBgm(Bgm track) {
    if (gBgmStarted && gCurrentTrack == track && gBgmId != AudioEngine::INVALID_AUDIO_ID) {
        return; // 已经在播同一条，别重复起。
    }
    stopBgm();
    gCurrentTrack = track;
    gBgmId = AudioEngine::play2d(bgmPath(track), true, gBgmVolume);
    gBgmStarted = true;
}

void stopBgm() {
    if (gBgmId != AudioEngine::INVALID_AUDIO_ID) {
        AudioEngine::stop(gBgmId);
        gBgmId = AudioEngine::INVALID_AUDIO_ID;
    }
}

void setBgmVolume(float volume) {
    gBgmVolume = volume;
    if (gBgmId != AudioEngine::INVALID_AUDIO_ID) {
        AudioEngine::setVolume(gBgmId, volume);
    }
}

void playClick()         { play(kClick); }
void playConfirm()       { play(kConfirm); }
void playError()         { play(kError); }
void playCassetteStart() { play(kCassetteStart); }
void playDraw()          { play(kDraw); }
void playCard()          { play(kCard); }
void playCardDiscard()   { play(kCardDiscard); }
void playDamage()        { play(kDamage); }
void playBlock()         { play(kBlock); }
void playHeal()          { play(kHeal); }
void playEnemy()         { play(kEnemy); }
void playStaggerBreak()  { play(kStaggerBreak); }
void playRewardCoin()    { play(kRewardCoin); }
void playRelic()         { play(kRelic); }
void playVictory()       { play(kVictory); }
void playDefeat()        { play(kDefeat); }
void playYeCombo()       { play(kYeCombo); }
void playLiuDial()       { play(kLiuDial); }
void playLiuHangup()     { play(kLiuHangup); }
void playWanEmber()      { play(kWanEmber); }

} // namespace AudioManager
