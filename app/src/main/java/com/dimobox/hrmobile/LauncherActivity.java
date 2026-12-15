package com.dimobox.hrmobile;

import android.app.Activity;
import android.content.Intent;
import android.content.SharedPreferences;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Bundle;
import android.os.Environment;
import android.provider.DocumentsContract;
import android.util.Log;
import android.view.Gravity;
import android.view.View;
import android.widget.Button;
import android.widget.CheckBox;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import java.util.Locale;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/** A separate Android screen, usable even if EGL or the game data cannot be opened. */
public final class LauncherActivity extends Activity {
    private static final int PICK = 38, PLAY = 39;
    private static final int BRIGHT = 0xffe6f4f8, CYAN = 0xff63ebdf, MUTED = 0xff9dbac9, WARN = 0xffffb579;
    static final String STORE = "launch38", FOLDER = "tree";
    private final ExecutorService worker = Executors.newSingleThreadExecutor();
    private Button pick, local, start;
    private CheckBox movies;
    private TextView status, details;
    private SharedPreferences prefs;
    private String selected;
    private boolean ready;
    private int generation;

    private int dp(int px) { return Math.round(px*getResources().getDisplayMetrics().density); }
    private TextView line(LinearLayout root, String text, float size, int color, boolean bold) {
        TextView t = new TextView(this);
        t.setText(text); t.setTextSize(size); t.setTextColor(color);
        if (bold) t.setTypeface(Typeface.DEFAULT_BOLD);
        t.setPadding(0,dp(3),0,dp(3)); root.addView(t);
        return t;
    }
    private Button button(LinearLayout row, String text, boolean primary) {
        Button b = new Button(this);
        b.setText(text); b.setAllCaps(false); b.setTextSize(15);
        b.setTextColor(primary ? 0xff061d23 : BRIGHT);
        b.setMinWidth(0); b.setMinimumHeight(dp(50));
        b.setBackgroundTintList(android.content.res.ColorStateList.valueOf(primary ? CYAN : 0xff203948));
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(0,-2,1); lp.setMarginEnd(dp(4));
        row.addView(b,lp);
        return b;
    }
    @Override public void onCreate(Bundle b) {
        super.onCreate(b);
        prefs = getSharedPreferences(STORE,MODE_PRIVATE);
        ScrollView scroll = new ScrollView(this);
        scroll.setFillViewport(true);
        scroll.setBackground(new GradientDrawable(GradientDrawable.Orientation.TL_BR,
                new int[]{0xff102733,0xff081118,0xff09171d}));
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL); root.setGravity(Gravity.CENTER_VERTICAL);
        int pad = Math.max(dp(22),(getResources().getDisplayMetrics().widthPixels-dp(780))/2);
        root.setPadding(pad,dp(18),pad,dp(18));
        scroll.addView(root,new ScrollView.LayoutParams(-1,-2));
        line(root,"DIMObox    /    ANDROID    ·    BETA 38",13,CYAN,true).setLetterSpacing(.12f);
        line(root,"Hard Reset Redux",32,BRIGHT,true);
        line(root,"Выберите папку HardReset, в которой лежат pc_arch_level2.bin и pc_arch_scripts.bin. Архивы открываются только для чтения, без копирования.",16,MUTED,false);
        status = line(root,"",19,CYAN,true); status.setPadding(0,dp(12),0,dp(2));
        details = line(root,"",14,BRIGHT,false);
        details.setTextIsSelectable(true);
        LinearLayout row = new LinearLayout(this);
        row.setPadding(0,dp(8),0,0); root.addView(row,new LinearLayout.LayoutParams(-1,-2));
        pick = button(row,"Выбрать папку",false); local = button(row,"Папка приложения",false);
        start = button(row,"Запустить игру",true);
        movies = new CheckBox(this);
        movies.setText("Показывать вступительные ролики"); movies.setTextColor(MUTED);
        movies.setChecked(prefs.getBoolean("movies",false));
        root.addView(movies);
        setContentView(scroll);
        pick.setOnClickListener(v -> choose());
        local.setOnClickListener(v -> scan("",true));
        start.setOnClickListener(v -> {
            if (!ready) return;
            start.setEnabled(false);
            prefs.edit().putBoolean("movies",movies.isChecked()).apply();
            try {
                startActivityForResult(new Intent(this, MainActivity.class)
                        .putExtra(FOLDER,selected).putExtra("movies",movies.isChecked()),PLAY);
            } catch (RuntimeException e) {
                Log.e("HRMobile","Start failed",e);
                error("Не удалось запустить 3D. Проверьте совместимость устройства с OpenGL ES 3.2.");
            }
        });
        String previous=prefs.getString(FOLDER,"");
        scan(previous,prefs.contains(FOLDER));
    }

    private void choose() {
        Intent i=new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE)
                .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
        Uri initial=DocumentsContract.buildDocumentUri("com.android.externalstorage.documents","primary:HardReset");
        if (selected!=null && !selected.isEmpty()) {
            Uri tree=Uri.parse(selected);
            initial=DocumentsContract.buildDocumentUriUsingTree(tree,DocumentsContract.getTreeDocumentId(tree));
        }
        i.putExtra(DocumentsContract.EXTRA_INITIAL_URI,initial);
        try { startActivityForResult(i,PICK); }
        catch (RuntimeException e) { error("Системный выбор папки недоступен. Используйте папку приложения."); }
    }

    private void error(String text) {
        ready=false; status.setTextColor(WARN); status.setText("Проверьте папку или параметры запуска");
        details.setText(text); available(true);
    }
    private void available(boolean on) {
        pick.setEnabled(on); local.setEnabled(on); start.setEnabled(on && ready);
        start.setAlpha(start.isEnabled()?1f:.38f);
    }
    private void release(String tree) {
        if (tree==null || tree.isEmpty()) return;
        try { getContentResolver().releasePersistableUriPermission(Uri.parse(tree),Intent.FLAG_GRANT_READ_URI_PERMISSION); }
        catch (RuntimeException ignored) {}
    }
    private void scan(final String tree, final boolean explicit) {
        int now=++generation;
        ready=false; available(false);
        status.setTextColor(CYAN); status.setText("Проверка архивов…"); details.setText("");
        worker.execute(()->{
            try {
                GameFiles files=GameFiles.scan(this,tree);
                runOnUiThread(()->{
                    if (isDestroyed() || isFinishing() || now!=generation) return;
                    String old=prefs.getString(FOLDER,"");
                    prefs.edit().putString(FOLDER,tree).apply();
                    if (!tree.equals(old)) release(old);
                    selected=tree; ready=true;
                    status.setTextColor(CYAN); status.setText(files.label);
                    details.setText(String.format(Locale.getDefault(),"Архивов найдено %d    ·    %.2f ГБ    ·    Готово к запуску",files.count,files.bytes/1e9));
                    Log.i("HRMobile","launcher: ready archives="+files.count);
                    available(true);
                });
            } catch (Exception e) {
                runOnUiThread(()->{
                    if (isDestroyed() || isFinishing() || now!=generation) return;
                    if (!tree.equals(prefs.getString(FOLDER,""))) release(tree);
                    if (explicit) {
                        error(e.getMessage()==null?"Нет доступа к архивам. Выберите папку заново.":e.getMessage());
                        if (tree.isEmpty()) details.append("\n"+getExternalFilesDir(null));
                    } else {
                        status.setTextColor(CYAN); status.setText("Выберите папку с игрой");
                        details.setText("В системном окне нажмите «Использовать эту папку». Выбор сохранится для следующих запусков.");
                        available(true);
                    }
                });
            }
        });
    }
    @Override protected void onActivityResult(int request,int result,Intent data) {
        super.onActivityResult(request,result,data);
        if (request==PICK && result==RESULT_OK && data!=null && data.getData()!=null) {
            Uri tree=data.getData();
            try { getContentResolver().takePersistableUriPermission(tree,Intent.FLAG_GRANT_READ_URI_PERMISSION); }
            catch (RuntimeException e) { error("Android не сохранил доступ. Выберите доступную папку во внутренней памяти."); return; }
            scan(tree.toString(),true);
        } else if (request==PLAY) {
            available(true);
            if (data!=null && data.hasExtra("error")) {
                status.setTextColor(WARN); status.setText("Игра не запустилась");
                details.setText(data.getStringExtra("error"));
            }
        }
    }
    @Override protected void onDestroy() { ++generation; worker.shutdownNow(); super.onDestroy(); }
}
