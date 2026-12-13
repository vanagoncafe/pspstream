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

    static String newCode(Context c) {
        SecureRandom r = new SecureRandom();
        String code = String.format(java.util.Locale.ROOT, "%06d", r.nextInt(1_000_000));
        c.getSharedPreferences(StreamService.PREFS, Context.MODE_PRIVATE)
                .edit().putString(PREF_CODE, code).apply();
        return code;
    }
}
