package ro.pspstream.app;

import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.RectF;
import android.view.View;

/** A toggle drawn like the iOS one: green rounded track, white knob. */
final class IosSwitch extends View {

    interface Listener {
        void onChanged(IosSwitch s, boolean on);
    }

    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final RectF rect = new RectF();
    private final float density;
    private final int offColor;
    private boolean on;
    private float pos;           // 0 = off, 1 = on
    private Listener listener;

    IosSwitch(Context c, boolean dark) {
        super(c);
        density = c.getResources().getDisplayMetrics().density;
        offColor = dark ? 0xFF39393D : 0xFFE9E9EB;
        setOnClickListener(v -> {
            if (!isEnabled()) return;
            setChecked(!on, true);
            if (listener != null) listener.onChanged(this, on);
        });
    }

    void setListener(Listener l) {
        listener = l;
    }

    boolean isChecked() {
        return on;
    }

    void setChecked(boolean value, boolean animate) {
        if (value == on) {
            if (!animate) {
                pos = on ? 1f : 0f;
                invalidate();
            }
            return;
        }
        on = value;
        float target = on ? 1f : 0f;
        if (!animate) {
            pos = target;
            invalidate();
            return;
        }
        ValueAnimator a = ValueAnimator.ofFloat(pos, target);
        a.setDuration(180);
        a.addUpdateListener(an -> {
            pos = (Float) an.getAnimatedValue();
            invalidate();
        });
        a.start();
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        setMeasuredDimension(Math.round(51 * density), Math.round(31 * density));
    }

    @Override
    protected void onDraw(Canvas canvas) {
        float w = getWidth(), h = getHeight(), r = h / 2f;
        paint.setColor(blend(offColor, 0xFF34C759, pos));
        rect.set(0, 0, w, h);
        canvas.drawRoundRect(rect, r, r, paint);
        float knobR = r - 2 * density;
        float cx = r + pos * (w - 2 * r);
        paint.setColor(0x26000000);
        canvas.drawCircle(cx, r + density, knobR, paint);
        paint.setColor(0xFFFFFFFF);
        canvas.drawCircle(cx, r, knobR, paint);
    }

    private static int blend(int a, int b, float t) {
        int ar = (a >> 16) & 0xFF, ag = (a >> 8) & 0xFF, ab = a & 0xFF;
        int br = (b >> 16) & 0xFF, bg = (b >> 8) & 0xFF, bb = b & 0xFF;
        return 0xFF000000 | Math.round(ar + (br - ar) * t) << 16
                | Math.round(ag + (bg - ag) * t) << 8 | Math.round(ab + (bb - ab) * t);
    }
}
