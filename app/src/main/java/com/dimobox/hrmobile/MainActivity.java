// HR Redux Mobile — окно на весь экран (без панели навигации и с заходом под вырез камеры). Автор: dimobox
// При запуске ищет файлы игры: выбранная пользователем папка, Android/data/<пакет>/files, /sdcard/HardReset и др.
// Найденная папка записывается в files/gamedir.txt — её читает нативная часть.
// Если файлов нет — объясняет, куда их положить, и даёт указать свою папку
// (на Android 11+ для папки вне Android/data нужен «доступ ко всем файлам»).
package com.dimobox.hrmobile;

import android.Manifest;
import android.app.AlertDialog;
import android.app.NativeActivity;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.provider.Settings;
import android.text.InputType;
import android.view.View;
import android.view.WindowManager;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import java.io.File;
import java.io.FileOutputStream;
import java.util.ArrayList;
import java.util.List;

public class MainActivity extends NativeActivity {
    // нативная часть (та же библиотека, что грузит NativeActivity) — для JNI-методов мыши
    static { System.loadLibrary("hrmobile"); }
    // мышь в захвате (относительные смещения): dx, dy, кнопки (MotionEvent.BUTTON_*), колесо
    public static native void nativeMouse(float dx, float dy, int buttons, float wheel);
    // физическая плотность экрана (точек на дюйм) — Cardboard ставит картинки глаз под линзы по миллиметрам
    public static native void nativeDpi(float xdpi, float ydpi, float densityDpi);
    private volatile boolean wantCapture = false;
    // без этих архивов игра не запустится; остальные pc_arch_*.bin — дополнительные уровни
    private static final String[] REQUIRED = {"pc_arch_level2.bin", "pc_arch_scripts.bin"};
    private static final String PREFS = "hrmobile", KEY_DIR = "gameDir";
    private static final String DEFAULT_OWN = "/sdcard/HardReset";

    @Override protected void onCreate(Bundle b) {
        // папку определяем до запуска нативной части — она прочитает gamedir.txt при создании окна
        String found = findGameDir();
        writeGameDir(found);
        super.onCreate(b);
        try {
            android.util.DisplayMetrics dm = new android.util.DisplayMetrics();
            getWindowManager().getDefaultDisplay().getRealMetrics(dm);
            nativeDpi(dm.xdpi, dm.ydpi, dm.densityDpi);
        } catch (Throwable t) {}
        // окно не работает с клавиатурой ввода: не всплывает Gboard (кружок/панель) и картинка не сдвигается
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_ALT_FOCUSABLE_IM);
        getWindow().setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_STATE_ALWAYS_HIDDEN | WindowManager.LayoutParams.SOFT_INPUT_ADJUST_NOTHING);
        if (Build.VERSION.SDK_INT >= 26) {
            View dv = getWindow().getDecorView();
            dv.setOnCapturedPointerListener((v, e) -> {
                int act = e.getActionMasked();
                float wheel = act == android.view.MotionEvent.ACTION_SCROLL ? e.getAxisValue(android.view.MotionEvent.AXIS_VSCROLL) : 0;
                float dx = 0, dy = 0;
                for (int h = 0; h < e.getHistorySize(); h++) { dx += e.getHistoricalX(h); dy += e.getHistoricalY(h); }
                dx += e.getX(); dy += e.getY();
                nativeMouse(dx, dy, e.getButtonState(), wheel);
                return true;
            });
        }
        if (Build.VERSION.SDK_INT >= 28)
            getWindow().getAttributes().layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
        hideBars();
        if (found == null) {
            // файлы не найдены и нет доступа к памяти — сразу просим «Доступ ко всем файлам»
            // (на Android 11–16 без него не видно /sdcard/HardReset и других папок вне Android/data)
            if (!hasAllFilesAccess() && !askedAccess) { askedAccess = true; requestAllFilesAccess(); }
            else showMissingDialog();
        }
    }
    private static boolean askedAccess = false;

    // вибрация (вызывается из нативной части): ms — длительность, amp — сила 1..255
    @SuppressWarnings("deprecation")
    // ссылки на каналы автора из главного меню
    public void openUrl(final String url) {
        runOnUiThread(new Runnable() { public void run() {
            try {
                android.content.Intent i = new android.content.Intent(android.content.Intent.ACTION_VIEW, android.net.Uri.parse(url));
                i.addFlags(android.content.Intent.FLAG_ACTIVITY_NEW_TASK);
                startActivity(i);
            } catch (Exception e) { }
        } });
    }

    public void vibrate(int ms, int amp) {
        try {
            android.os.Vibrator v;
            if (Build.VERSION.SDK_INT >= 31) v = ((android.os.VibratorManager) getSystemService(VIBRATOR_MANAGER_SERVICE)).getDefaultVibrator();
            else v = (android.os.Vibrator) getSystemService(VIBRATOR_SERVICE);
            if (v == null || !v.hasVibrator()) return;
            if (Build.VERSION.SDK_INT >= 26) v.vibrate(android.os.VibrationEffect.createOneShot(ms, Math.max(1, Math.min(255, amp))));
            else v.vibrate(ms);
        } catch (Exception ignored) {}
    }

    private String appDir() {
        File dir = getExternalFilesDir(null);   // заодно создаёт папку
        return dir != null ? dir.getAbsolutePath() : "/sdcard/Android/data/" + getPackageName() + "/files";
    }

    private String userDir() { return getSharedPreferences(PREFS, MODE_PRIVATE).getString(KEY_DIR, ""); }

    private List<String> candidates() {
        List<String> c = new ArrayList<>();
        String u = userDir();
        if (!u.isEmpty()) c.add(u);
        c.add(appDir());
        String sd = Environment.getExternalStorageDirectory().getAbsolutePath();
        for (String n : new String[]{"HardReset", "Hard Reset Redux", "HRMobile", "Download/HardReset", "Download/Hard Reset Redux"}) c.add(sd + "/" + n);
        return c;
    }

    private static String missingIn(String path) {
        StringBuilder m = new StringBuilder();
        for (String f : REQUIRED) {
            File x = new File(path, f);
            if (!x.isFile() || x.length() == 0) m.append("  • ").append(f).append('\n');
        }
        return m.toString();
    }

    private String findGameDir() {
        for (String p : candidates()) if (missingIn(p).isEmpty()) return p;
        return null;
    }

    private void writeGameDir(String dir) {
        File f = new File(getFilesDir(), "gamedir.txt");
        if (dir == null) { f.delete(); return; }
        try (FileOutputStream o = new FileOutputStream(f)) { o.write(dir.getBytes("UTF-8")); } catch (Exception ignored) {}
    }

    private boolean hasAllFilesAccess() {
        if (Build.VERSION.SDK_INT >= 30) return Environment.isExternalStorageManager();
        return checkSelfPermission(Manifest.permission.READ_EXTERNAL_STORAGE) == PackageManager.PERMISSION_GRANTED;
    }

    private void requestAllFilesAccess() {
        if (Build.VERSION.SDK_INT >= 30) {
            try {
                startActivity(new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION, Uri.parse("package:" + getPackageName())));
            } catch (Exception e) {
                startActivity(new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION));
            }
        } else requestPermissions(new String[]{Manifest.permission.READ_EXTERNAL_STORAGE}, 1);
    }

    private int dp(int v) { return (int) (v * getResources().getDisplayMetrics().density); }

    private void showMissingDialog() {
        String app = appDir();
        String u = userDir();
        String shown = u.isEmpty() ? app : u;
        boolean access = hasAllFilesAccess();
        String msg = "Файлы игры не обнаружены.\n\n"
            + "Нужны файлы из папки Hard Reset Redux на компьютере (Steam\\steamapps\\common\\Hard Reset Redux):\n"
            + "  • pc_arch_level2.bin\n  • pc_arch_scripts.bin\n"
            + "Другие pc_arch_*.bin (например pc_arch_low4.bin) добавляют уровни — их можно положить туда же.\n\n"
            + "Куда положить — любой вариант:\n"
            + "1) Своя папка, например " + DEFAULT_OWN + " — удобно, если Android не пускает в Android/data "
            + "(Android 11–16). Укажите путь ниже, нажмите «Сохранить папку» и разрешите «Доступ ко всем файлам».\n"
            + "2) " + app + " — работает без разрешений, но копировать туда можно только с компьютера "
            + "(USB или adb push).\n\n"
            + "Проверялась папка: " + shown + "\n"
            + (missingIn(shown).isEmpty() ? "" : "Не хватает:\n" + missingIn(shown))
            + "\nДоступ ко всем файлам: " + (access ? "разрешён" : "НЕ разрешён") + "\n\n"
            + "Папка игры (полный путь):";
        TextView tv = new TextView(this);
        tv.setText(msg);
        tv.setTextIsSelectable(true);
        tv.setTextSize(15);
        EditText ed = new EditText(this);
        ed.setSingleLine(true);
        ed.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        ed.setText(u.isEmpty() ? DEFAULT_OWN : u);
        LinearLayout ll = new LinearLayout(this);
        ll.setOrientation(LinearLayout.VERTICAL);
        ll.setPadding(dp(20), dp(10), dp(20), 0);
        ll.addView(tv);
        ll.addView(ed);
        ScrollView sv = new ScrollView(this);
        sv.addView(ll);
        AlertDialog dlg = new AlertDialog.Builder(this)
            .setTitle("HR Redux Mobile")
            .setView(sv)
            .setCancelable(false)
            .setPositiveButton("Сохранить папку", null)
            .setNeutralButton(access ? "Проверить снова" : "Дать доступ", (d, w) -> {
                if (!hasAllFilesAccess()) { requestAllFilesAccess(); return; }
                String f = findGameDir(); writeGameDir(f);
                if (f != null) restartApp(); else recreate();
            })
            .setNegativeButton("Выход", (d, w) -> finish())
            .create();
        dlg.setOnShowListener(d -> dlg.getButton(AlertDialog.BUTTON_POSITIVE).setOnClickListener(v -> {
            String p = ed.getText().toString().trim();
            while (p.length() > 1 && p.endsWith("/")) p = p.substring(0, p.length() - 1);
            getSharedPreferences(PREFS, MODE_PRIVATE).edit().putString(KEY_DIR, p).apply();
            new File(p).mkdirs();   // создать папку, если есть доступ
            dlg.dismiss();
            if (!p.startsWith(app) && !hasAllFilesAccess()) requestAllFilesAccess();   // вернувшись, игра проверит снова
            else { String f = findGameDir(); writeGameDir(f); if (f != null) restartApp(); else recreate(); }
        }));
        dlg.show();
    }

    @Override protected void onRestart() {
        super.onRestart();
        // вернулись из настроек разрешений — проверить ещё раз
        if (!new File(getFilesDir(), "gamedir.txt").isFile()) {
            String f = findGameDir();
            writeGameDir(f);
            if (f != null) { restartApp(); return; }   // нативная часть уже запущена без файлов — перезапуск
            showMissingDialog();
        }
    }

    private void restartApp() {
        Intent i = getPackageManager().getLaunchIntentForPackage(getPackageName());
        if (i != null) { i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TASK); startActivity(i); }
        finish();
        Runtime.getRuntime().exit(0);
    }

    @Override public void onRequestPermissionsResult(int code, String[] perms, int[] res) {
        super.onRequestPermissionsResult(code, perms, res);
        recreate();
    }

    @Override public void onWindowFocusChanged(boolean f) { super.onWindowFocusChanged(f); if (f) { hideBars(); applyCapture(); } }

    // вызывается из нативной части: в игре мышь захватывается (обзор), в меню — обычный курсор
    public void setMouseCapture(boolean on) { wantCapture = on; runOnUiThread(this::applyCapture); }
    private boolean hasMouse() {
        for (int id : android.view.InputDevice.getDeviceIds()) {
            android.view.InputDevice d = android.view.InputDevice.getDevice(id);
            if (d != null && !d.isVirtual() && (d.getSources() & android.view.InputDevice.SOURCE_MOUSE) == android.view.InputDevice.SOURCE_MOUSE) return true;
        }
        return false;
    }
    private void applyCapture() {
        if (Build.VERSION.SDK_INT < 26) return;
        View dv = getWindow().getDecorView();
        try {
            if (wantCapture && hasMouse() && dv.hasWindowFocus()) { if (!dv.hasPointerCapture()) dv.requestPointerCapture(); }
            else if (dv.hasPointerCapture()) dv.releasePointerCapture();
        } catch (Exception ignored) {}
    }
    @SuppressWarnings("deprecation")
    private void hideBars() {
        getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_FULLSCREEN
            | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_STABLE
            | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN);
    }
}
