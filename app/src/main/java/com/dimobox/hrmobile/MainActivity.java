package com.dimobox.hrmobile;

import android.app.NativeActivity;
import android.content.Intent;
import android.os.Build;
import android.os.Bundle;
import android.util.Log;
import android.view.Gravity;
import android.view.View;
import android.view.WindowManager;
import android.widget.FrameLayout;
import android.widget.TextView;

// Launched only from the file picker after successful archive validation.
public class MainActivity extends NativeActivity {
    // нативная часть (та же библиотека, что грузит NativeActivity) — для JNI-методов мыши
    static { System.loadLibrary("hrmobile"); }
    // мышь в захвате (относительные смещения): dx, dy, кнопки (MotionEvent.BUTTON_*), колесо
    public static native void nativeMouse(float dx, float dy, int buttons, float wheel);
    // физическая плотность экрана (точек на дюйм) — Cardboard ставит картинки глаз под линзы по миллиметрам
    public static native void nativeDpi(float xdpi, float ydpi, float densityDpi);
    private volatile boolean wantCapture = false;

    private volatile String archiveError;
    private TextView loading;
    private volatile String tree;
    private volatile boolean showIntro;

    @Override protected void onCreate(Bundle b) {
        tree=getIntent().getStringExtra(LauncherActivity.FOLDER);
        showIntro=getIntent().getBooleanExtra("movies",false);
        super.onCreate(b);
        loading=new TextView(this);
        loading.setBackgroundColor(0xff08151d);
        loading.setTextColor(0xff63ebdf);
        loading.setTextSize(20);
        loading.setGravity(Gravity.CENTER);
        loading.setText("DIMObox    /    BETA 39.1\n\nЗагрузка ресурсов и шейдеров…");
        addContentView(loading,new FrameLayout.LayoutParams(-1,-1));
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
    }

    // Invoked on the native rendering thread, not the Android UI thread.
    public int[] takeArchives() {
        try {
            return GameFiles.scan(this,tree).detach(this);
        } catch (Exception e) {
            archiveError=e.getMessage();
            Log.e("HRMobile","Opening selected archives",e);
            return null;
        }
    }

    public boolean showMovies() { return showIntro; }

    public void startupResult(int code) {
        runOnUiThread(() -> {
            if (isFinishing() || isDestroyed()) return;
            if (code==0) {
                if (loading!=null) loading.setVisibility(View.GONE);
                return;
            }
            String text;
            switch (code) {
                case 1: text="Устройство не смогло создать контекст OpenGL ES 3.2."; break;
                case 2: text=archiveError!=null ? archiveError : "Не удалось открыть каталоги архивов. Проверьте целостность pc_arch_*.bin и доступ к папке."; break;
                case 3: text="В архивах не найдено карт. Проверьте pc_arch_level2.bin."; break;
                default: text="Ошибка загрузки меню. Проверьте архивы игры и совместимость видеодрайвера.";
            }
            setResult(RESULT_CANCELED,new Intent().putExtra("error",text));
            finish();
        });
    }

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
