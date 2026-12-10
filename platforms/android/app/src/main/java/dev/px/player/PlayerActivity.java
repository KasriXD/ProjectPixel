package dev.px.player;

import org.libsdl.app.SDLActivity;

import java.io.File;
import java.util.ArrayList;
import java.util.List;

/**
 * px-player on Android. SDL is linked statically into libmain.so (the
 * player), so that is the only native library to load. The app opens the
 * launcher; the game in assets/game.pxpkg plays from its "On this device"
 * list.
 */
public class PlayerActivity extends SDLActivity {
    @Override
    protected String[] getLibraries() {
        return new String[] { "main" };
    }

    /**
     * Test runs pass a few player options as an extra:
     * {@code adb shell am start -n dev.px.player/.PlayerActivity --es args "--open local:0"}.
     * Other apps can start this activity too, so only options that read or
     * write nothing outside the app are taken, and --open by itself only
     * opens a page or a game on this device. Joining online games (--open
     * lan:N, a game on the Wi-Fi, or server:ID:N, a platform game's server)
     * is taken only in a test run (--frames: it saves nothing and ends by
     * itself), and a platform only on the computer an emulator runs on
     * (10.0.2.2) or the phone itself (tools/android/online_check.sh).
     * The renderer can be chosen (--renderer, --render-driver: nothing is
     * saved), and how things move (--movement pixel|smooth). The picture checks (tools/android/picture_check.sh) also give,
     * in a test run, a game package, an input script and a screenshot by
     * file name only: they are in the app's own folder on the phone's
     * storage, where adb puts and takes them.
     */
    @Override
    protected String[] getArguments() {
        String extra = getIntent() != null ? getIntent().getStringExtra("args") : null;
        if (extra == null || extra.trim().isEmpty()) {
            return new String[0];
        }
        String[] words = extra.trim().split("\\s+");
        List<String> args = new ArrayList<>();
        List<String> online = new ArrayList<>();
        boolean test = false;
        for (int i = 0; i < words.length; ++i) {
            String w = words[i];
            String next = i + 1 < words.length ? words[i + 1] : "";
            if (w.equals("--verbose") || w.equals("--touch") || w.equals("--launcher") || w.equals("--performance")
                || w.equals("--check-layout") || w.equals("--effects-on-last-frame")) {
                args.add(w);
            } else if (w.equals("--open") && next.matches("local:[0-9]{1,2}|game:[0-9]{1,18}|friends|you|account|forgot")) {
                args.add(w);
                args.add(words[++i]);
            } else if (w.equals("--renderer") && next.matches("auto|gpu|classic")) {
                args.add(w); // the GPU or classic renderer (docs/gpu-renderer.md)
                args.add(words[++i]);
            } else if (w.equals("--movement") && next.matches("pixel|smooth")) {
                args.add(w); // docs/smooth-movement.md
                args.add(words[++i]);
            } else if (w.equals("--render-driver") && next.matches("vulkan|opengles2|gpu")) {
                args.add(w);
                args.add(words[++i]);
            } else if ((w.equals("--package") && next.matches("[A-Za-z0-9_-]{1,40}\\.pxpkg"))
                       || (w.equals("--input-script") && next.matches("[A-Za-z0-9_-]{1,40}\\.input"))
                       || (w.equals("--screenshot") && next.matches("[A-Za-z0-9_-]{1,40}\\.png"))) {
                File folder = getExternalFilesDir(null);
                ++i;
                if (folder != null) {
                    online.add(w);
                    online.add(new File(folder, words[i]).getAbsolutePath());
                }
            } else if (w.equals("--battery-level") && next.matches("[0-9]{1,2}|100")) {
                args.add(w); // the battery saver, tried without a battery (docs/performance.md)
                args.add(words[++i]);
            } else if (w.equals("--frames") && next.matches("[0-9]{1,7}")) {
                args.add(w);
                args.add(words[++i]);
                test = true;
            } else if (w.equals("--open") && next.matches("lan:[0-9]{1,2}|server:[0-9]{1,18}:[0-9]{1,4}")) {
                online.add(w);
                online.add(words[++i]);
            } else if (w.equals("--platform") && next.matches("http://(10\\.0\\.2\\.2|127\\.0\\.0\\.1|localhost)(:[0-9]{1,5})?")) {
                online.add(w);
                online.add(words[++i]);
            } else if ((w.equals("--name") || w.equals("--user") || w.equals("--password"))
                       && next.matches("[A-Za-z0-9_-]{1,40}")) {
                online.add(w);
                online.add(words[++i]);
            } else if (w.equals("--register")) {
                online.add(w);
            }
        }
        if (test) {
            args.addAll(online);
        }
        return args.toArray(new String[0]);
    }
}
