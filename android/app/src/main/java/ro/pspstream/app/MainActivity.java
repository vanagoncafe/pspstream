package ro.pspstream.app;

import android.Manifest;
import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.content.res.Configuration;
import android.graphics.Insets;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.media.projection.MediaProjectionManager;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.provider.Settings;
import android.text.InputFilter;
import android.text.InputType;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

import rikka.shizuku.Shizuku;

/** The app's only screen (phone or tablet), laid out like an iOS settings page. */
public class MainActivity extends Activity {

    private static final int REQ_CAPTURE = 1;
    private static final int REQ_SHIZUKU = 2;
    private static final int REQ_NOTIFY = 3;

    private static final int[] QUALITIES = {30, 45, 60, 75};
    private static final String[] QUALITY_NAMES = {"Foarte mică", "Mică", "Medie", "Mare"};

    private final Handler handler = new Handler(Looper.getMainLooper());
    private SharedPreferences prefs;

    // palette
    private boolean dark;
    private int cBg, cCard, cText, cText2, cSep, cBlue, cGreen, cRed, cOrange;

    // views updated by refresh()
    private TextView codeView, shizukuValue, overlayValue, streamValue, pspValue, speedValue, padValue,
            qualityValue, sizeValue, diagView, startButton, stepsView;
    private IosSwitch screenSwitch, onlySwitch;
    private boolean tablet;

    private volatile String screenInfo = "";
    private volatile boolean screenBusy;

    private final Runnable refresher = new Runnable() {
        @Override
        public void run() {
            refresh();
            handler.postDelayed(this, 1000);
        }
    };

    private final Shizuku.OnBinderReceivedListener binderListener = () -> handler.post(() -> {
        Shell.ensureBound(this);
        readScreenInfo();
        refresh();
    });

    private final Shizuku.OnRequestPermissionResultListener permissionListener =
            (requestCode, grantResult) -> handler.post(() -> {
                Shell.ensureBound(this);
                readScreenInfo();
                refresh();
            });

    // ------------------------------------------------------------ layout

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        prefs = getSharedPreferences(StreamService.PREFS, MODE_PRIVATE);
        if (getActionBar() != null) getActionBar().hide();
        setupPalette();
        tablet = StreamService.isTablet(this);

        LinearLayout page = new LinearLayout(this);
        page.setOrientation(LinearLayout.VERTICAL);
        page.setPadding(0, dp(8), 0, dp(32));

        TextView title = text("PSP Stream", 34, cText, Typeface.create("sans-serif", Typeface.BOLD));
        title.setPadding(dp(20), dp(12), dp(20), 0);
        page.addView(title);
        TextView subtitle = text(tablet ? "Butoanele PSP-ului în jocul de pe tabletă."
                : "Ecranul telefonului pe PSP, butoanele PSP-ului în joc.", 15, cText2, null);
        subtitle.setPadding(dp(20), dp(2), dp(20), dp(4));
        page.addView(subtitle);

        // pairing code
        sectionHeader(page, "COD PENTRU PSP");
        LinearLayout codeCard = card(page);
        codeView = text("", 40, cText, Typeface.create("sans-serif-medium", Typeface.NORMAL));
        codeView.setGravity(Gravity.CENTER);
        codeView.setLetterSpacing(0.12f);
        codeView.setPadding(0, dp(14), 0, dp(2));
        codeCard.addView(codeView);
        TextView codeHint = text("Îl introduci o singură dată pe PSP.", 13, cText2, null);
        codeHint.setGravity(Gravity.CENTER);
        codeHint.setPadding(dp(16), 0, dp(16), dp(12));
        codeCard.addView(codeHint);
        separator(codeCard);
        actionRow(codeCard, "Cod nou", cBlue, v -> {
            String c = Pairing.newCode(this);
            StreamService s = StreamService.current;
            if (s != null) s.setPairingCode(c);
            refresh();
            Toast.makeText(this, "Cod nou. Pe PSP apasă SELECT și introdu-l.", Toast.LENGTH_LONG).show();
        });
        separator(codeCard);
        actionRow(codeCard, "Folosește codul de pe alt dispozitiv", cBlue, v -> typeCode());

        // main button
        startButton = text("", 17, 0xFFFFFFFF, Typeface.create("sans-serif-medium", Typeface.NORMAL));
        startButton.setGravity(Gravity.CENTER);
        LinearLayout.LayoutParams bp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, dp(52));
        bp.setMargins(dp(16), dp(24), dp(16), 0);
        startButton.setLayoutParams(bp);
        startButton.setOnClickListener(v -> toggleStream());
        page.addView(startButton);

        // status
        sectionHeader(page, "STARE");
        LinearLayout status = card(page);
        streamValue = valueRow(status, "Transmisie", null);
        separator(status);
        pspValue = valueRow(status, "PSP", null);
        separator(status);
        speedValue = valueRow(status, "Viteză", null);
        separator(status);
        padValue = valueRow(status, "Butoane", null);

        // settings
        sectionHeader(page, "SETĂRI");
        LinearLayout settings = card(page);
        onlySwitch = switchRow(settings, "Doar controller", (sw, on) -> {
            prefs.edit().putBoolean(StreamService.PREF_CONTROLLER_ONLY, on).apply();
            if (StreamService.current != null) {
                Toast.makeText(this, "Se aplică după ce oprești și pornești din nou.", Toast.LENGTH_LONG).show();
            }
            refresh();
        });
        separator(settings);
        screenSwitch = switchRow(settings, "Ecran 16:9", (sw, on) -> toggleScreen(on));
        separator(settings);
        qualityValue = valueRow(settings, "Calitate imagine", v -> cycleQuality());
        separator(settings);
        sizeValue = valueRow(settings, "Mărime imagine", v -> toggleSize());
        footnote(page, "Doar controller: PSP-ul trimite doar butoanele, iar jocul rămâne pe ecranul "
                + (tablet ? "tabletei" : "telefonului") + "; ecranul nu se mai înregistrează și nu se "
                + "transmite nimic spre PSP.\n\n"
                + "Ecran 16:9 face jocul să umple ecranul PSP-ului; pornește-l înainte să deschizi "
                + "Stardew. Calitatea se reglează singură ca să nu apară lag; setarea de aici e limita "
                + "maximă. O imagine redusă arată mai clar la aceeași viteză. Mărimea se "
                + "aplică la următoarea pornire a transmisiei.\n\nMod buzunar: din notificarea PSP Stream "
                + "apasă „Mod buzunar”. Ecranul devine negru și ignoră atingerile; "
                + "„Ecran normal” îl readuce.");

        // permissions
        sectionHeader(page, "PERMISIUNI");
        LinearLayout perms = card(page);
        shizukuValue = valueRow(perms, "Shizuku (pentru butoane)", v -> askShizuku());
        separator(perms);
        overlayValue = valueRow(perms, "Afișare peste aplicații", v -> askOverlay());

        // how to
        sectionHeader(page, "CUM SE FOLOSEȘTE");
        LinearLayout how = card(page);
        TextView steps = text(stepsText(), 15, cText, null);
        stepsView = steps;
        steps.setLineSpacing(dp(3), 1f);
        steps.setPadding(dp(16), dp(12), dp(16), dp(12));
        how.addView(steps);
        footnote(page, "Siguranță: doar PSP-ul care știe codul vede ecranul și poate trimite butoane; "
                + "conexiunile venite prin Wi-Fi-ul de acasă sau prin datele mobile sunt refuzate. "
                + "Pornește hotspotul doar cât te joci.");

        diagView = text("", 12, cText2, null);
        diagView.setPadding(dp(32), dp(16), dp(32), 0);
        page.addView(diagView);

        ScrollView scroll = new ScrollView(this);
        scroll.setBackgroundColor(cBg);
        // on a tablet the page stays a comfortable width, in the middle
        int width = getResources().getConfiguration().screenWidthDp > 680
                ? dp(640) : ViewGroup.LayoutParams.MATCH_PARENT;
        scroll.addView(page, new FrameLayout.LayoutParams(width, ViewGroup.LayoutParams.WRAP_CONTENT,
                Gravity.CENTER_HORIZONTAL));
        scroll.setOnApplyWindowInsetsListener((v, insets) -> {
            Insets bars = insets.getInsets(WindowInsets.Type.systemBars());
            v.setPadding(bars.left, bars.top, bars.right, bars.bottom);
            return insets;
        });
        setContentView(scroll);
        getWindow().getDecorView().setBackgroundColor(cBg);
        WindowInsetsController wic = getWindow().getInsetsController();
        if (wic != null) {
            int mask = WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS
                    | WindowInsetsController.APPEARANCE_LIGHT_NAVIGATION_BARS;
            wic.setSystemBarsAppearance(dark ? 0 : mask, mask);
        }

        Shizuku.addBinderReceivedListenerSticky(binderListener);
        Shizuku.addRequestPermissionResultListener(permissionListener);

        if (Build.VERSION.SDK_INT >= 33
                && checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED) {
            requestPermissions(new String[] {Manifest.permission.POST_NOTIFICATIONS}, REQ_NOTIFY);
        }
    }

    private boolean controllerOnly() {
        return prefs.getBoolean(StreamService.PREF_CONTROLLER_ONLY, tablet);
    }

    private static final String BUTTONS = "Butoane: X = A, O = B, pătrat = X, triunghi = Y, L/R = LB/RB, "
            + "START = Start, SELECT = Back, SELECT+L = LT, SELECT+R = RT.";

    private String stepsText() {
        String dev = tablet ? "tabletei" : "telefonului";
        if (controllerOnly()) {
            return "1. Pornește hotspotul (2,4 GHz, fără parolă).\n"
                    + "2. Pornește Shizuku (o dată după fiecare repornire a " + dev + ").\n"
                    + "3. Apasă „Pornește controllerul”.\n"
                    + "4. Pe PSP pornește PSP Stream (prima dată îți cere codul de mai sus). "
                    + "PSP-ul intră singur în modul controller.\n"
                    + "5. Deschide Stardew Valley și joacă-te cu butoanele PSP-ului.\n\n" + BUTTONS;
        }
        boolean pickApp = Build.VERSION.SDK_INT >= 34;   // older Android shares the whole screen
        return "1. Pornește hotspotul (2,4 GHz, fără parolă).\n"
                + "2. Pornește Shizuku (o dată după fiecare repornire a " + dev + ").\n"
                + "3. Opțional: Ecran 16:9.\n"
                + (pickApp
                    ? "4. Deschide Stardew Valley, apoi revino aici.\n"
                      + "5. Pornește transmisia → „Permite accesul la o aplicație” → Stardew Valley.\n"
                    : "4. Pornește transmisia → „Începe acum” (se transmite tot ecranul).\n"
                      + "5. Deschide Stardew Valley.\n")
                + "6. Pe PSP pornește PSP Stream (prima dată îți cere codul de mai sus).\n"
                + "7. " + (pickApp ? "Întoarce-te în Stardew. " : "")
                + (tablet ? "Când vrei să lași tableta deoparte" : "Când vrei să pui telefonul în buzunar")
                + ": notificare → „Mod buzunar”.\n"
                + "8. Mod controller: pe PSP apasă SELECT, apoi ține SELECT + START o secundă. Ecranul PSP-ului "
                + "devine negru și te joci " + StreamService.onDevice(this) + " cu butoanele PSP-ului. "
                + "Încă o dată și revii.\n\n" + BUTTONS;
    }

    private void setupPalette() {
        dark = (getResources().getConfiguration().uiMode & Configuration.UI_MODE_NIGHT_MASK)
                == Configuration.UI_MODE_NIGHT_YES;
        cBg = dark ? 0xFF000000 : 0xFFF2F2F7;
        cCard = dark ? 0xFF1C1C1E : 0xFFFFFFFF;
        cText = dark ? 0xFFFFFFFF : 0xFF000000;
        cText2 = dark ? 0xFF8D8D93 : 0xFF8A8A8E;
        cSep = dark ? 0xFF38383A : 0xFFC6C6C8;
        cBlue = dark ? 0xFF0A84FF : 0xFF007AFF;
        cGreen = dark ? 0xFF30D158 : 0xFF34C759;
        cRed = dark ? 0xFFFF453A : 0xFFFF3B30;
        cOrange = dark ? 0xFFFF9F0A : 0xFFFF9500;
    }

    private int dp(float v) {
        return Math.round(v * getResources().getDisplayMetrics().density);
    }

    private TextView text(String s, float sp, int color, Typeface tf) {
        TextView t = new TextView(this);
        t.setText(s);
        t.setTextSize(TypedValue.COMPLEX_UNIT_SP, sp);
        t.setTextColor(color);
        if (tf != null) t.setTypeface(tf);
        return t;
    }

    private void sectionHeader(LinearLayout page, String s) {
        TextView h = text(s, 13, cText2, null);
        h.setPadding(dp(32), dp(24), dp(32), dp(6));
        page.addView(h);
    }

    private void footnote(LinearLayout page, String s) {
        TextView f = text(s, 13, cText2, null);
        f.setPadding(dp(32), dp(6), dp(32), 0);
        f.setLineSpacing(dp(2), 1f);
        page.addView(f);
    }

    private LinearLayout card(LinearLayout page) {
        LinearLayout c = new LinearLayout(this);
        c.setOrientation(LinearLayout.VERTICAL);
        GradientDrawable bg = new GradientDrawable();
        bg.setColor(cCard);
        bg.setCornerRadius(dp(12));
        c.setBackground(bg);
        c.setClipToOutline(true);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT);
        lp.setMargins(dp(16), 0, dp(16), 0);
        c.setLayoutParams(lp);
        page.addView(c);
        return c;
    }

    private void separator(LinearLayout card) {
        View v = new View(this);
        v.setBackgroundColor(cSep);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
                Math.max(1, dp(0.5f)));
        lp.setMargins(dp(16), 0, 0, 0);
        v.setLayoutParams(lp);
        card.addView(v);
    }

    private LinearLayout row(LinearLayout card) {
        LinearLayout r = new LinearLayout(this);
        r.setOrientation(LinearLayout.HORIZONTAL);
        r.setGravity(Gravity.CENTER_VERTICAL);
        r.setMinimumHeight(dp(46));
        r.setPadding(dp(16), dp(6), dp(16), dp(6));
        card.addView(r);
        return r;
    }

    /** Label on the left, grey value on the right; clickable if l != null. */
    private TextView valueRow(LinearLayout card, String label, View.OnClickListener l) {
        LinearLayout r = row(card);
        TextView name = text(label, 17, cText, null);
        name.setLayoutParams(new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        r.addView(name);
        TextView value = text("", 17, cText2, null);
        value.setGravity(Gravity.END);
        value.setPadding(dp(8), 0, 0, 0);
        r.addView(value);
        if (l != null) r.setOnClickListener(l);
        return value;
    }

    private IosSwitch switchRow(LinearLayout card, String label, IosSwitch.Listener l) {
        LinearLayout r = row(card);
        TextView name = text(label, 17, cText, null);
        name.setLayoutParams(new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        r.addView(name);
        IosSwitch sw = new IosSwitch(this, dark);
        sw.setListener(l);
        r.addView(sw);
        return sw;
    }

    private void actionRow(LinearLayout card, String label, int color, View.OnClickListener l) {
        LinearLayout r = row(card);
        TextView t = text(label, 17, color, null);
        r.addView(t);
        r.setOnClickListener(l);
    }

    private void styleButton(TextView b, int color) {
        GradientDrawable bg = new GradientDrawable();
        bg.setColor(color);
        bg.setCornerRadius(dp(14));
        b.setBackground(bg);
    }

    // ------------------------------------------------------------ lifecycle

    @Override
    protected void onResume() {
        super.onResume();
        Shell.ensureBound(this);
        readScreenInfo();
        handler.post(refresher);
    }

    @Override
    protected void onPause() {
        super.onPause();
        handler.removeCallbacks(refresher);
    }

    @Override
    protected void onDestroy() {
        Shizuku.removeBinderReceivedListener(binderListener);
        Shizuku.removeRequestPermissionResultListener(permissionListener);
        super.onDestroy();
    }

    private void refresh() {
        String code = Pairing.code(this);
        codeView.setText(code.substring(0, 3) + " " + code.substring(3));

        boolean shizuku = Shell.shizukuRunning();
        boolean shizukuOk = Shell.hasPermission();
        setValue(shizukuValue, shizukuOk ? "Pornit" : shizuku ? "Permite ›" : "Nu rulează",
                shizukuOk ? cGreen : shizuku ? cBlue : cOrange);
        boolean only = controllerOnly();
        boolean overlay = Settings.canDrawOverlays(this);
        if (only) setValue(overlayValue, "Nu e nevoie", cText2);
        else setValue(overlayValue, overlay ? "Permis" : "Permite ›", overlay ? cGreen : cBlue);

        StreamService s = StreamService.current;
        if (s == null) {
            setValue(streamValue, "Oprită", cText2);
            setValue(pspValue, "—", cText2);
            setValue(speedValue, "—", cText2);
            setValue(padValue, "—", cText2);
            diagView.setText(StreamService.lastError != null ? "⚠ " + StreamService.lastError : "");
        } else {
            setValue(streamValue, s.controllerOnly ? "Pornită (doar butoane)" : "Pornită", cGreen);
            setValue(pspValue, s.pspAddress == null ? "Aștept…" : s.controllerMode ? "Mod controller" : "Conectat",
                    s.pspAddress != null ? cGreen : cText2);
            setValue(speedValue, s.pspAddress != null && !s.controllerMode && !s.controllerOnly
                    ? s.fps() + " img/s · " + s.kbps() + " KB/s · calitate " + s.currentQuality() : "—", cText2);
            // "Merg" only when the virtual gamepad really exists; otherwise say what is wrong
            boolean padOk = s.padReady() && s.inputRate() > 0;
            setValue(padValue, padOk ? "Merg" : (s.pspAddress != null ? s.padStatus : "—"),
                    padOk ? cGreen : (s.pspAddress != null && s.inputRate() > 0 ? cOrange : cText2));
            diagView.setText(s.networkDiagnostics());
        }

        startButton.setText(s == null ? (only ? "Pornește controllerul" : "Pornește transmisia")
                : (s.controllerOnly ? "Oprește controllerul" : "Oprește transmisia"));
        styleButton(startButton, s == null ? cBlue : cRed);

        if (!screenBusy) screenSwitch.setChecked(isScreen169(), false);
        screenSwitch.setEnabled(shizukuOk && !screenBusy);
        screenSwitch.setAlpha(shizukuOk ? 1f : 0.4f);
        onlySwitch.setChecked(only, false);
        for (TextView v : new TextView[] {qualityValue, sizeValue}) {   // only for pictures
            View r = (View) v.getParent();
            r.setEnabled(!only);
            r.setAlpha(only ? 0.4f : 1f);
        }
        String steps = stepsText();
        if (!steps.contentEquals(stepsView.getText())) stepsView.setText(steps);
        setValue(qualityValue, QUALITY_NAMES[qualityIndex()] + " ›", cText2);
        setValue(sizeValue, (prefs.getBoolean(StreamService.PREF_REDUCED, false) ? "Redusă" : "Normală") + " ›",
                cText2);
    }

    private static void setValue(TextView v, String s, int color) {
        v.setText(s);
        v.setTextColor(color);
    }

    // ------------------------------------------------------------ actions

    private void askShizuku() {
        if (Shell.hasPermission()) return;
        if (!Shell.shizukuRunning()) {
            Toast.makeText(this, "Deschide aplicația Shizuku și pornește-o întâi.", Toast.LENGTH_LONG).show();
            return;
        }
        try {
            if (Shizuku.isPreV11()) {
                Toast.makeText(this, "Versiunea de Shizuku e prea veche. Actualizeaz-o.", Toast.LENGTH_LONG).show();
            } else {
                Shizuku.requestPermission(REQ_SHIZUKU);
            }
        } catch (RuntimeException e) {
            Toast.makeText(this, "Shizuku: " + e.getMessage(), Toast.LENGTH_LONG).show();
        }
    }

    private void askOverlay() {
        if (controllerOnly() || Settings.canDrawOverlays(this)) return;
        startActivity(new Intent(Settings.ACTION_MANAGE_OVERLAY_PERMISSION,
                Uri.parse("package:" + getPackageName())));
    }

    private boolean isScreen169() {
        return screenInfo.contains("Override size");
    }

    private void readScreenInfo() {
        if (!Shell.hasPermission()) return;
        new Thread(() -> {
            for (int i = 0; i < 20 && !Shell.isBound(); i++) {
                Shell.ensureBound(this);
                sleep(250);
            }
            screenInfo = Shell.call(ShellService.TX_SCREEN_INFO);
            handler.post(this::refresh);
        }).start();
    }

    private void toggleScreen(boolean on) {
        screenBusy = true;
        refresh();
        new Thread(() -> {
            Shell.ensureBound(this);
            for (int i = 0; i < 20 && !Shell.isBound(); i++) sleep(250);
            final String r = Shell.call(on ? ShellService.TX_SCREEN_16_9 : ShellService.TX_SCREEN_RESET);
            screenInfo = Shell.call(ShellService.TX_SCREEN_INFO);
            screenBusy = false;
            handler.post(() -> {
                if (!r.isEmpty() && !r.startsWith("ok")) Toast.makeText(this, r, Toast.LENGTH_LONG).show();
                refresh();
            });
        }).start();
    }

    private void toggleStream() {
        if (StreamService.current != null) {
            StreamService.stop(this);
            handler.postDelayed(this::refresh, 300);
            return;
        }
        if (controllerOnly()) {                    // no screen recording at all
            startForegroundService(new Intent(this, StreamService.class)
                    .setAction(StreamService.ACTION_START)
                    .putExtra(StreamService.EXTRA_CONTROLLER_ONLY, true));
            if (!Shell.hasPermission()) {
                Toast.makeText(this, "Pornește Shizuku, altfel butoanele nu ajung în joc.", Toast.LENGTH_LONG).show();
            }
            handler.postDelayed(this::refresh, 500);
            return;
        }
        MediaProjectionManager mpm = getSystemService(MediaProjectionManager.class);
        startActivityForResult(mpm.createScreenCaptureIntent(), REQ_CAPTURE);
    }

    /** Lets the user type the code of their other phone or tablet, so the PSP knows both. */
    private void typeCode() {
        EditText e = new EditText(this);
        e.setInputType(InputType.TYPE_CLASS_NUMBER);
        e.setFilters(new InputFilter[] {new InputFilter.LengthFilter(6)});
        e.setHint("6 cifre");
        e.setGravity(Gravity.CENTER);
        e.setTextSize(TypedValue.COMPLEX_UNIT_SP, 28);
        FrameLayout box = new FrameLayout(this);
        box.setPadding(dp(24), dp(8), dp(24), 0);
        box.addView(e);
        new AlertDialog.Builder(this)
                .setTitle("Codul de pe celălalt dispozitiv")
                .setMessage("Scrie codul afișat în PSP Stream pe celălalt telefon sau tabletă. Cu același "
                        + "cod pe amândouă, PSP-ul nu ți-l mai cere când schimbi între ele.")
                .setView(box)
                .setNegativeButton("Anulează", null)
                .setPositiveButton("Folosește", (d, which) -> {
                    String c = e.getText().toString().trim();
                    if (!c.matches("[0-9]{6}")) {
                        Toast.makeText(this, "Codul are 6 cifre.", Toast.LENGTH_LONG).show();
                        return;
                    }
                    if (Pairing.tooSimple(c)) {
                        Toast.makeText(this, "Codul e prea ușor de ghicit. Apasă „Cod nou” pe celălalt "
                                + "dispozitiv și scrie-l pe acela.", Toast.LENGTH_LONG).show();
                        return;
                    }
                    Pairing.setCode(this, c);
                    StreamService s = StreamService.current;
                    if (s != null) s.setPairingCode(c);
                    refresh();
                    Toast.makeText(this, "Gata, același cod pe amândouă.", Toast.LENGTH_LONG).show();
                })
                .show();
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode != REQ_CAPTURE) return;
        if (resultCode != RESULT_OK || data == null) {
            Toast.makeText(this, "Transmisia nu a pornit (permisiune refuzată).", Toast.LENGTH_SHORT).show();
            return;
        }
        Intent svc = new Intent(this, StreamService.class)
                .setAction(StreamService.ACTION_START)
                .putExtra(StreamService.EXTRA_CODE, resultCode)
                .putExtra(StreamService.EXTRA_DATA, data);
        startForegroundService(svc);
        handler.postDelayed(this::refresh, 500);
    }

    private int qualityIndex() {
        int q = prefs.getInt(StreamService.PREF_QUALITY, StreamService.DEFAULT_QUALITY);
        int best = 0;
        for (int i = 0; i < QUALITIES.length; i++) {
            if (Math.abs(QUALITIES[i] - q) < Math.abs(QUALITIES[best] - q)) best = i;
        }
        return best;
    }

    private void cycleQuality() {
        int next = (qualityIndex() + 1) % QUALITIES.length;
        prefs.edit().putInt(StreamService.PREF_QUALITY, QUALITIES[next]).apply();
        StreamService s = StreamService.current;
        if (s != null) s.setQuality(QUALITIES[next]);
        refresh();
    }

    private void toggleSize() {
        boolean reduced = !prefs.getBoolean(StreamService.PREF_REDUCED, false);
        prefs.edit().putBoolean(StreamService.PREF_REDUCED, reduced).apply();
        if (StreamService.current != null) {
            Toast.makeText(this, "Se aplică la următoarea pornire a transmisiei.", Toast.LENGTH_SHORT).show();
        }
        refresh();
    }

    private static void sleep(long ms) {
        try {
            Thread.sleep(ms);
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
        }
    }
}
