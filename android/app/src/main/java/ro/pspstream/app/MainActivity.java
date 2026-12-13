package ro.pspstream.app;

import android.Manifest;
import android.app.Activity;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.graphics.Insets;
import android.graphics.Typeface;
import android.media.projection.MediaProjectionManager;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.provider.Settings;
import android.view.View;
import android.view.WindowInsets;
import android.widget.Button;
import android.widget.CheckBox;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

import java.net.Inet4Address;
import java.net.InetAddress;
import java.net.NetworkInterface;
import java.util.Collections;

import rikka.shizuku.Shizuku;

public class MainActivity extends Activity {

    private static final int REQ_CAPTURE = 1;
    private static final int REQ_SHIZUKU = 2;
    private static final int REQ_NOTIFY = 3;

    private static final int[] QUALITIES = {45, 60, 75};
    private static final String[] QUALITY_NAMES = {"mică (mai fluid)", "medie", "mare (mai clar)"};

    private final Handler handler = new Handler(Looper.getMainLooper());
    private SharedPreferences prefs;

    private TextView status;
    private TextView codeView;
    private Button shizukuButton, overlayButton, screenButton, startButton, qualityButton;
    private CheckBox touchBox;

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
        refresh();
    });

    private final Shizuku.OnRequestPermissionResultListener permissionListener =
            (requestCode, grantResult) -> handler.post(() -> {
                Shell.ensureBound(this);
                refresh();
            });

    // ------------------------------------------------------------ UI

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        prefs = getSharedPreferences(StreamService.PREFS, MODE_PRIVATE);

        final int pad = dp(16);
        LinearLayout box = new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setPadding(pad, pad, pad, pad);

        TextView title = new TextView(this);
        title.setText("PSP Stream");
        title.setTextSize(26);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        box.addView(title);

        TextView subtitle = new TextView(this);
        subtitle.setText("Ecranul telefonului pe PSP, butoanele PSP-ului în joc.");
        subtitle.setPadding(0, 0, 0, dp(12));
        box.addView(subtitle);

        codeView = new TextView(this);
        codeView.setTextSize(22);
        codeView.setTypeface(Typeface.DEFAULT_BOLD);
        codeView.setPadding(0, 0, 0, dp(4));
        box.addView(codeView);
        addButton(box, "Cod nou (PSP-ul trebuie să-l introducă din nou)", v -> {
            String c = Pairing.newCode(this);
            StreamService s = StreamService.current;
            if (s != null) s.setPairingCode(c);
            refresh();
        });

        status = new TextView(this);
        status.setTextSize(15);
        status.setPadding(0, dp(12), 0, dp(12));
        box.addView(status);

        shizukuButton = addButton(box, "1. Permite accesul Shizuku (pentru butoane)", v -> askShizuku());
        overlayButton = addButton(box, "2. Permite afișarea peste alte aplicații", v -> askOverlay());
        screenButton = addButton(box, "3. Ecran 16:9", v -> toggleScreen());
        startButton = addButton(box, "4. Pornește transmisia", v -> toggleStream());

        touchBox = new CheckBox(this);
        touchBox.setText("Blochează atingerile cât timp transmite (mod buzunar)");
        touchBox.setChecked(prefs.getBoolean(StreamService.PREF_BLOCK_TOUCH, false));
        touchBox.setOnCheckedChangeListener((b, on) -> {
            prefs.edit().putBoolean(StreamService.PREF_BLOCK_TOUCH, on).apply();
            StreamService s = StreamService.current;
            if (s != null) s.setTouchBlock(on);
        });
        box.addView(touchBox);

        qualityButton = addButton(box, "", v -> cycleQuality());

        TextView help = new TextView(this);
        help.setPadding(0, dp(16), 0, 0);
        help.setText("Cum se folosește:\n"
                + "1. Pornește hotspotul (2,4 GHz, fără parolă).\n"
                + "2. Pornește Shizuku (prin Depanare wireless). Pașii 1 și 2 din aplicație îi faci o singură dată.\n"
                + "3. Opțional, recomandat: „Ecran 16:9”, ca jocul să umple ecranul PSP-ului. "
                + "Pornește-l înainte să deschizi Stardew. Apasă din nou ca să revii la normal.\n"
                + "4. Deschide Stardew Valley, apoi revino aici.\n"
                + "5. „Pornește transmisia” → „Permite accesul la o aplicație” → Stardew Valley. "
                + "Așa la PSP ajunge doar jocul, fără notificări sau alte aplicații.\n"
                + "6. Pe PSP pornește PSP Stream (Game > Memory Stick). Prima dată îți cere codul "
                + "de mai sus; îl introduci cu săgețile și X.\n"
                + "7. Întoarce-te în Stardew și joacă-te pe PSP.\n\n"
                + "Butoane: X = A, O = B, pătrat = X, triunghi = Y, L/R = LB/RB, "
                + "START = Start, SELECT = Back, SELECT+L = LT, SELECT+R = RT.\n"
                + "Oprești din notificare.\n\n"
                + "Siguranță: doar PSP-ul care știe codul vede ecranul și poate trimite butoane; "
                + "conexiunile venite prin Wi-Fi-ul de acasă sau prin datele mobile sunt refuzate. "
                + "Pornește hotspotul doar cât te joci.");
        box.addView(help);

        ScrollView scroll = new ScrollView(this);
        scroll.addView(box);
        scroll.setOnApplyWindowInsetsListener((v, insets) -> {
            Insets bars = insets.getInsets(WindowInsets.Type.systemBars());
            v.setPadding(bars.left, bars.top, bars.right, bars.bottom);
            return insets;
        });
        setContentView(scroll);

        Shizuku.addBinderReceivedListenerSticky(binderListener);
        Shizuku.addRequestPermissionResultListener(permissionListener);

        if (Build.VERSION.SDK_INT >= 33
                && checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED) {
            requestPermissions(new String[] {Manifest.permission.POST_NOTIFICATIONS}, REQ_NOTIFY);
        }
    }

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

    private Button addButton(LinearLayout box, String text, View.OnClickListener l) {
        Button b = new Button(this);
        b.setText(text);
        b.setAllCaps(false);
        b.setOnClickListener(l);
        box.addView(b);
        return b;
    }

    private int dp(int v) {
        return Math.round(v * getResources().getDisplayMetrics().density);
    }

    private void refresh() {
        String code = Pairing.code(this);
        codeView.setText("Cod pentru PSP: " + code.substring(0, 3) + " " + code.substring(3));
        StringBuilder sb = new StringBuilder();

        boolean shizuku = Shell.shizukuRunning();
        boolean shizukuOk = Shell.hasPermission();
        sb.append("Shizuku: ").append(shizukuOk ? "✓ gata" : shizuku ? "⚠ lipsește permisiunea" : "✗ nu rulează")
                .append('\n');
        boolean overlay = Settings.canDrawOverlays(this);
        sb.append("Afișare peste aplicații: ").append(overlay ? "✓ permis" : "✗ nepermis").append('\n');
        sb.append("Ecran: ").append(isScreen169() ? "16:9 activ" : "normal").append('\n');
        sb.append("Adresa telefonului: ").append(localAddresses()).append("\n\n");

        StreamService s = StreamService.current;
        if (s == null) {
            sb.append("Transmisie: oprită");
            if (StreamService.lastError != null) sb.append("\n⚠ ").append(StreamService.lastError);
        } else {
            sb.append("Transmisie: pornită\n");
            sb.append("PSP: ").append(s.pspAddress != null
                    ? "conectat (" + s.pspAddress + "), " + s.fps() + " imagini/s, " + s.kbps() + " KB/s"
                    : "aștept conectarea").append('\n');
            sb.append("Butoane: ").append(s.inputRate() > 0 ? "primite" : "nu vin încă")
                    .append(" — ").append(s.padStatus).append('\n');
            sb.append("Atingeri: ").append(s.touchBlocked() ? "blocate" : "permise").append('\n');
            sb.append(s.networkDiagnostics());
        }
        status.setText(sb.toString());

        shizukuButton.setEnabled(!shizukuOk);
        overlayButton.setEnabled(!overlay);
        screenButton.setEnabled(shizukuOk && !screenBusy);
        screenButton.setText(isScreen169() ? "3. Ecran 16:9 — apasă ca să revii la normal"
                : "3. Ecran 16:9 (opțional, recomandat)");
        startButton.setText(s == null ? "4. Pornește transmisia" : "Oprește transmisia");
        qualityButton.setText("Calitate imagine: " + QUALITY_NAMES[qualityIndex()]);
    }

    // ------------------------------------------------------------ actions

    private void askShizuku() {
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

    private void toggleScreen() {
        final boolean reset = isScreen169();
        screenBusy = true;
        refresh();
        new Thread(() -> {
            Shell.ensureBound(this);
            for (int i = 0; i < 20 && !Shell.isBound(); i++) sleep(250);
            final String r = Shell.call(reset ? ShellService.TX_SCREEN_RESET : ShellService.TX_SCREEN_16_9);
            screenInfo = Shell.call(ShellService.TX_SCREEN_INFO);
            screenBusy = false;
            handler.post(() -> {
                if (!r.isEmpty() && !r.startsWith("ok")) {
                    Toast.makeText(this, r, Toast.LENGTH_LONG).show();
                }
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
        MediaProjectionManager mpm = getSystemService(MediaProjectionManager.class);
        startActivityForResult(mpm.createScreenCaptureIntent(), REQ_CAPTURE);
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
        int q = prefs.getInt(StreamService.PREF_QUALITY, 60);
        for (int i = 0; i < QUALITIES.length; i++) if (QUALITIES[i] == q) return i;
        return 1;
    }

    private void cycleQuality() {
        int next = (qualityIndex() + 1) % QUALITIES.length;
        prefs.edit().putInt(StreamService.PREF_QUALITY, QUALITIES[next]).apply();
        StreamService s = StreamService.current;
        if (s != null) s.setQuality(QUALITIES[next]);
        refresh();
    }

    // ------------------------------------------------------------ helpers

    private static String localAddresses() {
        StringBuilder sb = new StringBuilder();
        try {
            for (NetworkInterface ni : Collections.list(NetworkInterface.getNetworkInterfaces())) {
                if (!ni.isUp() || ni.isLoopback()) continue;
                for (InetAddress a : Collections.list(ni.getInetAddresses())) {
                    if (!(a instanceof Inet4Address)) continue;
                    if (sb.length() > 0) sb.append(", ");
                    sb.append(a.getHostAddress()).append(" (").append(ni.getName()).append(')');
                }
            }
        } catch (Exception ignored) {
        }
        return sb.length() == 0 ? "—" : sb.toString();
    }

    private static void sleep(long ms) {
        try {
            Thread.sleep(ms);
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
        }
    }
}
