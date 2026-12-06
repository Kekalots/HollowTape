#include "audio/AudioManager.h"

#include "audio/include/AudioEngine.h"

#include <string>

namespace {

using cocos2d::experimental::AudioEngine;

const std::string kClick   = "audio/click.wav";
const std::string kCard    = "audio/card.wav";
const std::string kDraw    = "audio/draw.wav";
const std::string kDamage  = "audio/damage.wav";
const std::string kBlock   = "audio/block.wav";
const std::string kHeal    = "audio/heal.wav";
const std::string kEnemy   = "audio/enemy.wav";
const std::string kVictory = "audio/victory.wav";
const std::string kDefeat  = "audio/defeat.wav";
const std::string kRelic   = "audio/relic.wav";

void play(const std::string& file) {
    AudioEngine::play2d(file, false, 1.0f);
}

} // namespace

namespace AudioManager {

void init() {
    AudioEngine::preload(kClick);
    AudioEngine::preload(kCard);
    AudioEngine::preload(kDraw);
    AudioEngine::preload(kDamage);
    AudioEngine::preload(kBlock);
    AudioEngine::preload(kHeal);
    AudioEngine::preload(kEnemy);
    AudioEngine::preload(kVictory);
    AudioEngine::preload(kDefeat);
    AudioEngine::preload(kRelic);
}

void playClick()   { play(kClick); }
void playCard()    { play(kCard); }
void playDraw()    { play(kDraw); }
void playDamage()  { play(kDamage); }
void playBlock()   { play(kBlock); }
void playHeal()    { play(kHeal); }
void playEnemy()   { play(kEnemy); }
void playVictory() { play(kVictory); }
void playDefeat()  { play(kDefeat); }
void playRelic()   { play(kRelic); }

} // namespace AudioManager
