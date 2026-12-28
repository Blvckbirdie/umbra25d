// iOS bridge: MoltenVK / CAMetalLayer + CoreAudio + UIKit multitouch -> MobileTouchBridge.
#include "umbra/platform/MobileTouchBridge.hpp"

#if defined(__APPLE__)
#include <TargetConditionals.h>
#if TARGET_OS_IPHONE
#import <AudioToolbox/AudioToolbox.h>
#import <QuartzCore/CAMetalLayer.h>
#import <UIKit/UIKit.h>
#include <vulkan/vulkan.h>
#include <vulkan/vulkan_metal.h>
#endif
#endif

static umbra::platform::MobileTouchBridge g_ios_touch_bridge{};
extern "C" void umbra_ios_on_touch(int32_t id, float x, float y, int32_t phase) {
    g_ios_touch_bridge.on_touch(id, x, y, static_cast<umbra::platform::TouchEventPhase>(phase));
}
