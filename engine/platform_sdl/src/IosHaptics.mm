// Vibration on iPhones (docs/input-devices.md#vibration). SDL has no driver
// for the iPhone's motor, so this uses Apple's own: Core Haptics for a buzz
// of any strength and length, and UIKit's impact feedback for short taps.
// iPads and the simulator have no motor: px_ios_can_vibrate() is false there.
#import <CoreHaptics/CoreHaptics.h>
#import <UIKit/UIKit.h>

#include <algorithm>
#include <cstdio>

namespace {
CHHapticEngine* g_engine = nil;
bool g_tried = false;

bool supported() { return CHHapticEngine.capabilitiesForHardware.supportsHaptics; }

CHHapticEngine* engine() {
    if (!g_tried) {
        g_tried = true;
        if (supported()) {
            NSError* error = nil;
            g_engine = [[CHHapticEngine alloc] initAndReturnError:&error];
            // It stops by itself when idle (saving battery) and starts again below.
            if (g_engine != nil) g_engine.autoShutdownEnabled = YES;
        }
    }
    return g_engine;
}
} // namespace

extern "C" bool px_ios_can_vibrate() { return supported(); }

extern "C" bool px_ios_vibrate(float strength, float seconds) {
    if (!supported() || !(strength > 0.0f) || !(seconds > 0.0f)) return false;
    strength = std::min(strength, 1.0f);
    seconds = std::min(seconds, 2.0f);
    if (seconds <= 0.03f) {
        // A tap: what iOS itself uses for buttons and switches.
        UIImpactFeedbackGenerator* tap =
            [[UIImpactFeedbackGenerator alloc] initWithStyle:UIImpactFeedbackStyleLight];
        [tap impactOccurredWithIntensity:strength];
        return true;
    }
    CHHapticEngine* e = engine();
    if (e == nil) return false;
    NSError* error = nil;
    if (![e startAndReturnError:&error]) return false;
    CHHapticEventParameter* intensity =
        [[CHHapticEventParameter alloc] initWithParameterID:CHHapticEventParameterIDHapticIntensity value:strength];
    CHHapticEventParameter* sharpness =
        [[CHHapticEventParameter alloc] initWithParameterID:CHHapticEventParameterIDHapticSharpness value:0.5f];
    CHHapticEvent* buzz = [[CHHapticEvent alloc] initWithEventType:CHHapticEventTypeHapticContinuous
                                                        parameters:@[ intensity, sharpness ]
                                                      relativeTime:0
                                                          duration:seconds];
    CHHapticPattern* pattern = [[CHHapticPattern alloc] initWithEvents:@[ buzz ] parameters:@[] error:&error];
    if (pattern == nil) return false;
    id<CHHapticPatternPlayer> player = [e createPlayerWithPattern:pattern error:&error];
    if (player == nil) return false;
    return [player startAtTime:CHHapticTimeImmediate error:&error];
}

// Turning the screen to the way a game is held (SdlPlatform::setOrientation):
// SDL keeps to its orientations hint; iOS 16 asks for the update to be made.
extern "C" void px_ios_update_orientation(void* uiWindow, int orientation) {
    UIWindow* window = (__bridge UIWindow*)uiWindow;
    if (window == nil) return;
    UIInterfaceOrientationMask mask = orientation == 0   ? UIInterfaceOrientationMaskLandscape
                                      : orientation == 1 ? UIInterfaceOrientationMaskPortrait
                                                         : UIInterfaceOrientationMaskAllButUpsideDown;
    [window.rootViewController setNeedsUpdateOfSupportedInterfaceOrientations];
    // What iOS made of it, a moment later (the phone checks show it).
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
      const UIInterfaceOrientation showing = window.windowScene.interfaceOrientation;
      const CGSize size = window.bounds.size;
      fprintf(stderr,
              "iOS screen: asked %d, showing orientation %ld, allowed mask %lu, device orientation %ld, "
              "window %.0fx%.0f\n",
              orientation, static_cast<long>(showing),
              static_cast<unsigned long>([window.rootViewController supportedInterfaceOrientations]),
              static_cast<long>([UIDevice currentDevice].orientation), size.width, size.height);
      // The simulator was once seen showing upright while the window kept its
      // sideways size, so the game never heard of the turn: then the window
      // takes the scene's size and is laid out again (SDL reports the resize).
      const bool upright = UIInterfaceOrientationIsPortrait(showing);
      const bool sideways = UIInterfaceOrientationIsLandscape(showing);
      if ((upright && size.width > size.height) || (sideways && size.height > size.width)) {
          const CGRect scene = window.windowScene.coordinateSpace.bounds;
          if ((scene.size.height > scene.size.width) == upright) window.frame = scene;
          [window setNeedsLayout];
          [window layoutIfNeeded];
          [window.rootViewController.view setNeedsLayout];
          [window.rootViewController.view layoutIfNeeded];
          fprintf(stderr, "iOS screen: the window was %.0fx%.0f for that orientation; now %.0fx%.0f\n", size.width,
                  size.height, window.bounds.size.width, window.bounds.size.height);
      }
    });
    // Allowing every way needs no turn; a request for it, made while the app
    // opens, can be carried out late and undo a game's turn after it.
    if (orientation == 2) return;
    UIWindowScene* scene = window.windowScene;
    if (scene == nil) return;
    UIWindowSceneGeometryPreferencesIOS* preferences =
        [[UIWindowSceneGeometryPreferencesIOS alloc] initWithInterfaceOrientations:mask];
    // A refused turn is written to the log (the phone checks read it).
    [scene requestGeometryUpdateWithPreferences:preferences
                                   errorHandler:^(NSError* error) {
                                     fprintf(stderr, "iOS did not turn the screen: %s\n",
                                             error.localizedDescription.UTF8String);
                                   }];
}
