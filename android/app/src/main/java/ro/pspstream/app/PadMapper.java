package ro.pspstream.app;

/**
 * Turns the PSP's buttons into a standard gamepad report (5 bytes):
 * 16 buttons, a hat switch for the D-pad, and the analog stick.
 *
 * Layout matches an Xbox-style controller:
 *   X -> A, O -> B, square -> X, triangle -> Y, L -> LB, R -> RB,
 *   START -> Start, SELECT (tap) -> Back/Select,
 *   SELECT + L -> LT, SELECT + R -> RT.
 */
final class PadMapper {

    /** Set by the PSP while SELECT is part of one of its own combos (not for the game). */
    static final int PSP_COMBO = 0x80000000;

    // PSP button bits (pspctrl.h)
    static final int SELECT = 0x1, START = 0x8, UP = 0x10, RIGHT = 0x20, DOWN = 0x40, LEFT = 0x80,
            LTRIGGER = 0x100, RTRIGGER = 0x200, TRIANGLE = 0x1000, CIRCLE = 0x2000,
            CROSS = 0x4000, SQUARE = 0x8000;

    // Report bits: HID button n+1 becomes Linux BTN_GAMEPAD+n, which Android
    // maps to BUTTON_A, B, C, X, Y, Z, L1, R1, L2, R2, SELECT, START.
    static final int HID_A = 1, HID_B = 1 << 1, HID_X = 1 << 3, HID_Y = 1 << 4,
            HID_L1 = 1 << 6, HID_R1 = 1 << 7, HID_L2 = 1 << 8, HID_R2 = 1 << 9,
            HID_SELECT = 1 << 10, HID_START = 1 << 11;

    static final int HAT_CENTER = 8;
    static final int DEADZONE = 32;
    static final long SELECT_TAP_MS = 120;

    private boolean selectDown;
    private boolean selectUsed;
    private long selectTapUntil;

    static byte[] neutral() {
        return new byte[] {0, 0, HAT_CENTER, (byte) 128, (byte) 128};
    }

    byte[] map(int psp, int lx, int ly, long nowMs) {
        int hid = 0;
        if ((psp & CROSS) != 0) hid |= HID_A;
        if ((psp & CIRCLE) != 0) hid |= HID_B;
        if ((psp & SQUARE) != 0) hid |= HID_X;
        if ((psp & TRIANGLE) != 0) hid |= HID_Y;
        if ((psp & START) != 0) hid |= HID_START;

        boolean sel = (psp & SELECT) != 0;
        boolean l = (psp & LTRIGGER) != 0;
        boolean r = (psp & RTRIGGER) != 0;
        if (sel) {
            if (!selectDown) {
                selectDown = true;
                selectUsed = false;
            }
            if ((psp & PSP_COMBO) != 0) selectUsed = true;
            if (l) { hid |= HID_L2; selectUsed = true; }
            if (r) { hid |= HID_R2; selectUsed = true; }
        } else {
            if (selectDown) {
                selectDown = false;
                if (!selectUsed) selectTapUntil = nowMs + SELECT_TAP_MS;
            }
            if (l) hid |= HID_L1;
            if (r) hid |= HID_R1;
        }
        if (nowMs < selectTapUntil) hid |= HID_SELECT;

        return new byte[] {
                (byte) hid, (byte) (hid >> 8), (byte) hat(psp), (byte) axis(lx), (byte) axis(ly)
        };
    }

    static int hat(int psp) {
        boolean u = (psp & UP) != 0, d = (psp & DOWN) != 0;
        boolean lf = (psp & LEFT) != 0, rt = (psp & RIGHT) != 0;
        if (u && d) u = d = false;
        if (lf && rt) lf = rt = false;
        if (u) return rt ? 1 : (lf ? 7 : 0);
        if (d) return rt ? 3 : (lf ? 5 : 4);
        if (rt) return 2;
        if (lf) return 6;
        return HAT_CENTER;
    }

    /** PSP nub 0..255 (center ~128) -> 0..255 with a dead zone and full reach. */
    static int axis(int v) {
        int c = v - 128;
        int a = Math.abs(c);
        if (a < DEADZONE) return 128;
        int m = (a - DEADZONE) * 128 / (128 - DEADZONE - 16);
        int out = 128 + (c > 0 ? m : -m);
        return Math.max(0, Math.min(255, out));
    }
}
