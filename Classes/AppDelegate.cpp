/****************************************************************************
 Copyright (c) 2017-2018 Xiamen Yaji Software Co., Ltd.
 
 http://www.cocos2d-x.org
 
 Permission is hereby granted, free of charge, to any person obtaining a copy
 of this software and associated documentation files (the "Software"), to deal
 in the Software without restriction, including without limitation the rights
 to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 copies of the Software, and to permit persons to whom the Software is
 furnished to do so, subject to the following conditions:
 
 The above copyright notice and this permission notice shall be included in
 all copies or substantial portions of the Software.
 
 THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 THE SOFTWARE.
 ****************************************************************************/

#include "AppDelegate.h"
#include "scenes/RunContext.h"
#include "scenes/StartScene.h"
#include "audio/AudioManager.h"

#include <algorithm>

#define USE_AUDIO_ENGINE 1

#if USE_AUDIO_ENGINE
#include "audio/include/AudioEngine.h"
#endif

USING_NS_CC;

static cocos2d::Size designResolutionSize = cocos2d::Size(1280, 720);

// 启动窗口取设计分辨率的 1.25 倍。
// 1280×720 摆在 1080p 屏上只占中间一小块，卡面上的中文挤成一团；
// 放大到 1600×900 之后，所有场景仍然按 1280×720 排版，
// 由 SHOW_ALL 统一等比放大 —— 布局代码一行都不用改。
static const float kWindowScale = 1.25f;

// 从全屏切回窗口时要知道回多大。GLFW 自己不记这个，得我们留着。
static cocos2d::Size g_windowedSize(1600.0f, 900.0f);

namespace {

// F11：全屏 / 窗口来回切。桌面上跑的游戏没有这一条，
// 玩家就只能一直盯着一个 1600×900 的框看图。
void toggleFullscreen() {
    auto* view = dynamic_cast<cocos2d::GLViewImpl*>(
        cocos2d::Director::getInstance()->getOpenGLView());
    if (view == nullptr) {
        return;
    }
    if (view->isFullscreen()) {
        view->setWindowed(static_cast<int>(g_windowedSize.width),
                          static_cast<int>(g_windowedSize.height));
    } else {
        view->setFullscreen();
    }
}

}

AppDelegate::AppDelegate()
{
}

AppDelegate::~AppDelegate()
{
    // 这里**不能**再调 AudioEngine::end()。
    //
    // AppDelegate 是 _tWinMain 里的一个局部对象，它析构时 Application::run() 已经返回，
    // 而 run() 末尾的 director->mainLoop() 已经把 Director 整个 purge 掉了 ——
    // Scheduler 被释放、Director 单例置空。AudioEngineImpl 的析构里有一句
    // `_scheduler->unschedule(update, this)`，此时读的就是一块已释放的内存
    // （调试器里 _hashForTimers 是 0xDDDDDDDD），表现为 CCScheduler.cpp 里
    // HASH_FIND_PTR 那一行的读取访问冲突。
    //
    // 真正的关闭点挪到了 Director 的 EVENT_RESET 上（见 applicationDidFinishLaunching）：
    // 那个事件是 reset() 里发的，发完之后才 unscheduleAll、才释放 Scheduler。
}

// if you want a different context, modify the value of glContextAttrs
// it will affect all platforms
void AppDelegate::initGLContextAttrs()
{
    // set OpenGL context attributes: red,green,blue,alpha,depth,stencil,multisamplesCount
    GLContextAttrs glContextAttrs = {8, 8, 8, 8, 24, 8, 0};

    GLView::setGLContextAttrs(glContextAttrs);
}

// if you want to use the package manager to install more packages,  
// don't modify or remove this function
static int register_all_packages()
{
    return 0; //flag for packages manager
}

bool AppDelegate::applicationDidFinishLaunching() {
    // initialize director
    auto director = Director::getInstance();

#if USE_AUDIO_ENGINE
    // 音频引擎必须在 Director 重置的那一刻关掉。
    //
    // 关窗口的顺序是：Application::run() 末尾 → director->end() → mainLoop() →
    // purgeDirector() → reset()（发 EVENT_RESET、unscheduleAll、释放 Scheduler）
    // → ~Director（释放 Scheduler）。而 AppDelegate 是 main 里的局部对象，
    // 要等 run() 返回之后才析构 —— 也就是在 Scheduler 已经被 free 之后。
    //
    // 所以挂在这个事件上：它是 reset() 里第一个发出去的，此时 Scheduler 还活着，
    // ~AudioEngineImpl 里那句 unschedule 才是安全的。
    auto* resetAudio = EventListenerCustom::create(
        Director::EVENT_RESET, [](EventCustom*) { AudioEngine::end(); });
    director->getEventDispatcher()->addEventListenerWithFixedPriority(resetAudio, -1);
#endif

    auto glview = director->getOpenGLView();
    if(!glview) {
        g_windowedSize = cocos2d::Size(designResolutionSize.width * kWindowScale,
                                       designResolutionSize.height * kWindowScale);
#if (CC_TARGET_PLATFORM == CC_PLATFORM_WIN32) || (CC_TARGET_PLATFORM == CC_PLATFORM_MAC) || (CC_TARGET_PLATFORM == CC_PLATFORM_LINUX)
        // 最后一个参数 true = 允许拖边改大小。窗口比例变了也不会变形，
        // 下面的 SHOW_ALL 会自己加黑边。
        glview = GLViewImpl::createWithRect("HollowTape",
            cocos2d::Rect(0, 0, g_windowedSize.width, g_windowedSize.height), 1.0f, true);
#else
        glview = GLViewImpl::create("HollowTape");
#endif
        director->setOpenGLView(glview);

        // 1366×768 的笔记本装不下 1600×900：按屏幕的九成收一档，保持 16:9。
        auto* desktop = dynamic_cast<GLViewImpl*>(glview);
        if (desktop != nullptr) {
            const cocos2d::Size monitor = desktop->getMonitorSize();
            if (monitor.width > 0.0f && monitor.height > 0.0f) {
                const float maxW = monitor.width * 0.90f;
                const float maxH = monitor.height * 0.86f;
                float w = g_windowedSize.width;
                float h = g_windowedSize.height;
                if (w > maxW) {
                    w = maxW;
                    h = w * designResolutionSize.height / designResolutionSize.width;
                }
                if (h > maxH) {
                    h = maxH;
                    w = h * designResolutionSize.width / designResolutionSize.height;
                }
                if (w < g_windowedSize.width) {
                    g_windowedSize = cocos2d::Size(w, h);
                    desktop->setFrameSize(w, h);
                }
            }
        }
    }

    // 左下角那串 GL verts / GL calls 是引擎自带的调试计数器。
    // 开发和调性能时才需要，正式玩的时候它只会挡住界面。
    director->setDisplayStats(false);

    // set FPS. the default value is 1.0/60 if you don't call this
    director->setAnimationInterval(1.0f / 60);

    // Set the design resolution
    // SHOW_ALL 而不是 EXACT_FIT：窗口比例一旦不是 16:9（拖过窗口、超宽屏），
    // EXACT_FIT 会把整个画面拉扁 —— 圆变椭圆、字变胖。
    // SHOW_ALL 宁可上下留一条黑边，也不让画面变形。
    glview->setDesignResolutionSize(designResolutionSize.width, designResolutionSize.height, ResolutionPolicy::SHOW_ALL);
    director->setContentScaleFactor(1.0f);

    // F11 全屏切换。挂在固定优先级上，换场景也不会掉。
    {
        auto* keyboard = EventListenerKeyboard::create();
        keyboard->onKeyPressed = [](EventKeyboard::KeyCode code, Event* event) {
            (void)event;
            if (code == EventKeyboard::KeyCode::KEY_F11) {
                toggleFullscreen();
            }
        };
        director->getEventDispatcher()->addEventListenerWithFixedPriority(keyboard, 1);
    }

    register_all_packages();

    // 读一次存档，决定主界面显示「开始潜航」还是「继续深潜」。
    RunContext::loadFromDisk();

    // 预加载全部音效（文件缺失也不会崩，play2d 会静默返回 -1）。
    AudioManager::init();

    // create a scene. it's an autorelease object
    auto scene = StartScene::createScene();

    // run
    director->runWithScene(scene);

    return true;
}

// This function will be called when the app is inactive. Note, when receiving a phone call it is invoked.
void AppDelegate::applicationDidEnterBackground() {
    Director::getInstance()->stopAnimation();

    RunContext::saveRun();

#if USE_AUDIO_ENGINE
    AudioEngine::pauseAll();
#endif
}

// this function will be called when the app is active again
void AppDelegate::applicationWillEnterForeground() {
    Director::getInstance()->startAnimation();

#if USE_AUDIO_ENGINE
    AudioEngine::resumeAll();
#endif
}
