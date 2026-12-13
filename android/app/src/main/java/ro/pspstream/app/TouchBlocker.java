package ro.pspstream.app;

import android.content.Context;
import android.graphics.PixelFormat;
import android.provider.Settings;
import android.view.Gravity;
import android.view.View;
import android.view.WindowManager;

/**
 * An invisible layer over the whole screen that swallows touches, so the
 * phone can sit in a pocket. It also keeps the screen on. The game still
 * gets the gamepad, because the layer never takes the keyboard focus.
 */
final class TouchBlocker {

    private final Context context;
    private View view;

    TouchBlocker(Context context) {
        this.context = context;
    }

    boolean isShown() {
        return view != null;
    }

    boolean show() {
        if (view != null) return true;
        if (!Settings.canDrawOverlays(context)) return false;
        WindowManager wm = context.getSystemService(WindowManager.class);
        View v = new View(context);
        v.setBackgroundColor(0x00000000);
        v.setOnTouchListener((target, event) -> true);
        WindowManager.LayoutParams lp = new WindowManager.LayoutParams(
                WindowManager.LayoutParams.MATCH_PARENT,
                WindowManager.LayoutParams.MATCH_PARENT,
                WindowManager.LayoutParams.TYPE_APPLICATION_OVERLAY,
                WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE
                        | WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON
                        | WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN
                        | WindowManager.LayoutParams.FLAG_LAYOUT_NO_LIMITS,
                PixelFormat.TRANSLUCENT);
        lp.gravity = Gravity.TOP | Gravity.START;
        try {
            wm.addView(v, lp);
            view = v;
            return true;
        } catch (RuntimeException e) {
            return false;
        }
    }

    void hide() {
        if (view == null) return;
        try {
            context.getSystemService(WindowManager.class).removeView(view);
        } catch (RuntimeException ignored) {
        }
        view = null;
    }
}
