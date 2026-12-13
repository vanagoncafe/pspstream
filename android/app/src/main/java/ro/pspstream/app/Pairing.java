package ro.pspstream.app;

import android.content.Context;
import android.content.SharedPreferences;

import java.security.SecureRandom;

/** The 6-digit pairing code the PSP must know. Created once, kept on the phone. */
final class Pairing {

    private static final String PREF_CODE = "pairing_code";

    private Pairing() {}

    static String code(Context c) {
        SharedPreferences p = c.getSharedPreferences(StreamService.PREFS, Context.MODE_PRIVATE);
        String code = p.getString(PREF_CODE, null);
        if (code == null || code.length() != 6) code = newCode(c);
        return code;
    }

    /** A code the user typed, e.g. the one of their other phone or tablet. */
    static boolean setCode(Context c, String code) {
        if (code == null || !code.matches("[0-9]{6}")) return false;
        c.getSharedPreferences(StreamService.PREFS, Context.MODE_PRIVATE)
                .edit().putString(PREF_CODE, code).apply();
        return true;
    }

    /** True for codes that are too easy to guess (111111, 123456, ...). */
    static boolean tooSimple(String code) {
        boolean same = true, up = true, down = true;
        for (int i = 1; i < code.length(); i++) {
            int d = code.charAt(i) - code.charAt(i - 1);
            same &= d == 0;
            up &= d == 1;
            down &= d == -1;
        }
        return same || up || down;
    }

    static String newCode(Context c) {
        SecureRandom r = new SecureRandom();
        String code = String.format(java.util.Locale.ROOT, "%06d", r.nextInt(1_000_000));
        c.getSharedPreferences(StreamService.PREFS, Context.MODE_PRIVATE)
                .edit().putString(PREF_CODE, code).apply();
        return code;
    }
}
