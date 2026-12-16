package com.dimobox.hrmobile;

import android.app.Activity;
import android.content.Intent;
import android.content.SharedPreferences;
import android.app.AlertDialog;
import android.content.res.ColorStateList;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.drawable.RippleDrawable;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Bundle;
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
    private static final int LIGHT = 0xffeff8fa, CYAN = 0xff59e5d7, MUTED = 0xffa6bdc9, ORANGE = 0xffffb957;
    static final String STORE = "launch38", FOLDER = "tree";
    private final ExecutorService worker = Executors.newSingleThreadExecutor();
    private Button primary, other, local;
    private CheckBox movies;
    private TextView status, details;
    private View marker;
    private LinearLayout actions;
    private SharedPreferences prefs;
    private String selected, summary, playError;
    private boolean ready, scanning, outside;
    private int generation;

    private int dp(int px) { return Math.round(px * getResources().getDisplayMetrics().density); }
    private GradientDrawable surface(int color, int edge, int radius) {
        GradientDrawable bg = new GradientDrawable();
        bg.setColor(color);
        bg.setCornerRadius(dp(radius));
        if (edge != 0) bg.setStroke(dp(1), edge);
        return bg;
    }
    private TextView label(LinearLayout row, int size, int color, boolean bold) {
        TextView t = new TextView(this);
        t.setTextSize(size); t.setTextColor(color); t.setIncludeFontPadding(false);
        if (bold) t.setTypeface(Typeface.DEFAULT_BOLD);
        row.addView(t,new LinearLayout.LayoutParams(-1,-2));
        return t;
    }
    private Button button(LinearLayout row, boolean key) {
        Button b = new Button(this);
        b.setAllCaps(false); b.setTextSize(key ? 18 : 14);
        b.setTextColor(key ? 0xff211608 : LIGHT);
        b.setTypeface(Typeface.create("sans-serif-medium",key ? Typeface.BOLD : Typeface.NORMAL));
        b.setMinWidth(0); b.setMinimumWidth(0);
        b.setMinHeight(dp(key ? 55 : 48)); b.setMinimumHeight(dp(key ? 55 : 48));
        b.setPadding(dp(7),dp(8),dp(7),dp(8));
        b.setBackgroundTintList(null);
        GradientDrawable bg = surface(key ? ORANGE : 0xff172d39,key ? 0 : 0xff35505e,9);
        if (key) bg.setColors(new int[]{0xffffc65b,0xffff983c});
        b.setBackground(new RippleDrawable(ColorStateList.valueOf(key ? 0x44121212 : 0x4460ebd9),bg,null));
        row.addView(b,new LinearLayout.LayoutParams(-1,-2));
        return b;
    }

    // Декоративная шкала и надпись не требуют OpenGL или доступа к архивам.
    private final class Brand extends View {
        private final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Typeface face = Typeface.create("sans-serif-condensed",Typeface.BOLD_ITALIC);
        Brand() {
            super(LauncherActivity.this);
            setContentDescription("Hard Reset Redux, DIMObox BETA 39.1");
            setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_YES);
        }
        @Override protected void onDraw(Canvas c) {
            float s = Math.min(getWidth()/360f, getHeight()/208f);
            c.translate((getWidth()-360*s)/2f,(getHeight()-208*s)/2f);
            c.scale(s,s);
            p.setTypeface(Typeface.DEFAULT_BOLD); p.setColor(CYAN); p.setTextSize(15);
            p.setLetterSpacing(.10f);
            c.drawRect(5,16,29,19,p);
            c.drawText("DIMObox  BETA 39.1",40,23,p);
            p.setTypeface(face); p.setLetterSpacing(-.035f); p.setColor(LIGHT);
            p.setTextSize(70);
            p.setTextSize(70 * 341 / p.measureText("HARD RESET"));
            c.drawText("HARD RESET",1,111,p);
            p.setColor(CYAN); p.setLetterSpacing(.27f); p.setTextSize(40);
            c.drawText("REDUX",1,159,p);
            p.setStrokeWidth(1.5f); p.setColor(0xff375867);
            c.drawLine(4,187,344,187,p);
            for (int i=0; i<35; ++i) {
                float x=4+i*10;
                c.drawLine(x,187,x,187+(i%5==0 ? 9 : 4),p);
            }
            p.setStrokeWidth(7); p.setColor(ORANGE);
            for (int i=0; i<3; ++i) c.drawLine(306+i*14,158,316+i*14,136,p);
        }
    }

    private final class Deck extends LinearLayout {
        final Brand brand = new Brand();
        final LinearLayout panel = new LinearLayout(LauncherActivity.this);
        Deck() {
            super(LauncherActivity.this);
            setGravity(Gravity.CENTER);
            panel.setOrientation(VERTICAL);
            panel.setBackground(surface(0xf311202a,0xff304854,16));
            addView(brand); addView(panel);
        }
        @Override protected void onMeasure(int wSpec, int hSpec) {
            int w = MeasureSpec.getSize(wSpec);
            float font = Math.max(1f,getResources().getConfiguration().fontScale);
            int pad = Math.max(dp(14),(w-dp(1020))/2);
            int content = Math.max(1,w-2*pad);
            boolean wide = content >= dp(525)*Math.min(font,1.35f);
            setOrientation(wide ? HORIZONTAL : VERTICAL);
            setPadding(pad,dp(14),pad,dp(14));
            int gap = wide ? Math.min(dp(58),content/17) : dp(10);
            int card = wide ? Math.min(dp(484),Math.round(content*.56f)) : Math.min(content,dp(490));
            int inset = card < dp(370) ? dp(15) : dp(22);
            panel.setPadding(inset,inset,inset,dp(12));
            LayoutParams logo = (LayoutParams)brand.getLayoutParams();
            logo.width = wide ? content-card-gap : card;
            logo.height = wide ? Math.min(dp(256),Math.round(logo.width*.60f)) : dp(108);
            logo.setMargins(0,0,wide ? gap : 0,wide ? 0 : gap);
            LayoutParams box = (LayoutParams)panel.getLayoutParams();
            box.width = card; box.height = LayoutParams.WRAP_CONTENT;
            boolean stack = card-2*inset < dp(257)*font;
            actions.setOrientation(stack ? VERTICAL : HORIZONTAL);
            for (int i=0; i<2; ++i) {
                LayoutParams lp = (LayoutParams)actions.getChildAt(i).getLayoutParams();
                lp.width = stack ? LayoutParams.MATCH_PARENT : 0;
                lp.weight = stack ? 0 : (i == 0 ? 1f : 1.16f);
                lp.setMargins(i==1 && !stack ? dp(8) : 0,i==1 && stack ? dp(6) : 0,0,0);
            }
            super.onMeasure(wSpec,hSpec);
        }
    }

    @Override public void onCreate(Bundle b) {
        super.onCreate(b);
        prefs = getSharedPreferences(STORE,MODE_PRIVATE);
        getWindow().setNavigationBarColor(0xff081219);
        ScrollView scroll = new ScrollView(this);
        scroll.setFillViewport(true);
        scroll.setBackground(new GradientDrawable(GradientDrawable.Orientation.TL_BR,
                new int[]{0xff183846,0xff0c1a23,0xff070e15}));
        Deck deck = new Deck();
        scroll.addView(deck,new ScrollView.LayoutParams(-1,-2));
        LinearLayout panel = deck.panel;
        LinearLayout row = new LinearLayout(this);
        row.setGravity(Gravity.CENTER_VERTICAL);
        panel.addView(row,new LinearLayout.LayoutParams(-1,-2));
        marker = new View(this);
        row.addView(marker,new LinearLayout.LayoutParams(dp(9),dp(9)));
        status = label(row,19,LIGHT,true);
        status.setPadding(dp(10),0,0,0);
        status.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_POLITE);
        details = label(panel,14,MUTED,false);
        details.setPadding(0,dp(8),0,dp(15));
        details.setLineSpacing(dp(2),1);
        details.setTextIsSelectable(true);
        primary = button(panel,true);
        actions = new LinearLayout(this);
        actions.setPadding(0,dp(9),0,0);
        panel.addView(actions,new LinearLayout.LayoutParams(-1,-2));
        other = button(actions,false);
        local = button(actions,false); local.setText("Папка приложения");
        movies = new CheckBox(this);
        movies.setText("Вступительные ролики"); movies.setTextSize(14); movies.setTextColor(MUTED);
        movies.setButtonTintList(ColorStateList.valueOf(CYAN));
        movies.setMinHeight(dp(48)); movies.setChecked(prefs.getBoolean("movies",false));
        movies.setOnCheckedChangeListener((v,value) -> prefs.edit().putBoolean("movies",value).apply());
        panel.addView(movies,new LinearLayout.LayoutParams(-1,-2));
        setContentView(scroll);
        primary.setOnClickListener(v -> { if (ready) play(); else choose(); });
        other.setOnClickListener(v -> {
            if (ready) choose();
            else if (prefs.contains(FOLDER)) scan(prefs.getString(FOLDER,""),true);
            else help();
        });
        local.setOnClickListener(v -> scan("",true));
        scan(prefs.getString(FOLDER,""),prefs.contains(FOLDER));
    }

    private void help() {
        new AlertDialog.Builder(this).setTitle("Как выбрать папку")
                .setMessage("Скопируйте архивы pc_arch_*.bin из своей игры в папку HardReset на устройстве. В ней должны быть pc_arch_level2.bin и pc_arch_scripts.bin.\n\nНажмите «Выбрать папку», откройте HardReset и подтвердите «Использовать эту папку». Игра читает архивы без изменения исходных файлов.")
                .setPositiveButton("Выбрать папку",(d,n) -> choose()).setNegativeButton("Закрыть",null).show();
    }

    private void play() {
        if (!ready || outside || scanning) return;
        outside=true;
        updateButtons();
        try {
            startActivityForResult(new Intent(this, MainActivity.class)
                    .putExtra(FOLDER,selected).putExtra("movies",movies.isChecked()),PLAY);
        } catch (RuntimeException e) {
            Log.e("HRMobile","Start failed",e);
            outside=false;
            playError="Проверьте поддержку OpenGL ES 3.2 и повторите запуск.";
            showReady();
        }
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
        outside=true;
        updateButtons();
        try { startActivityForResult(i,PICK); }
        catch (RuntimeException e) {
            outside=false;
            error("Системный выбор папки недоступен. Используйте папку приложения.");
        }
    }

    private void updateButtons() {
        boolean enabled = !outside && !scanning;
        primary.setEnabled(enabled); other.setEnabled(enabled); local.setEnabled(enabled);
        primary.setAlpha(enabled ? 1f : .52f);
        actions.setAlpha(enabled ? 1f : .52f);
        primary.setText(scanning ? "Проверка…" : !ready ? "Выбрать папку"
                : playError == null ? "Запустить игру" : "Повторить запуск");
        other.setText(ready ? "Сменить папку" : prefs.contains(FOLDER) ? "Проверить заново" : "Инструкция");
        movies.setVisibility(ready ? View.VISIBLE : View.GONE);
    }

    private void message(String heading, String body, int color) {
        marker.setBackground(surface(color,0,6));
        status.setText(heading);
        details.setText(body);
        updateButtons();
    }
    private void showReady() {
        if (playError != null) message("Игра не запустилась",playError,ORANGE);
        else message("Готово к запуску",summary,CYAN);
    }
    private void error(String text) {
        ready=false;
        message("Проверьте папку",text,ORANGE);
    }
    private void release(String tree) {
        if (tree==null || tree.isEmpty()) return;
        try { getContentResolver().releasePersistableUriPermission(Uri.parse(tree),Intent.FLAG_GRANT_READ_URI_PERMISSION); }
        catch (RuntimeException ignored) {}
    }
    private void scan(final String tree, final boolean explicit) {
        int now=++generation;
        ready=false; scanning=true; playError=null;
        message("Проверяем архивы","Проверяем доступ к файлам игры.",CYAN);
        worker.execute(()->{
            try {
                GameFiles files=GameFiles.scan(this,tree);
                runOnUiThread(()->{
                    if (isDestroyed() || isFinishing() || now!=generation) return;
                    String old=prefs.getString(FOLDER,"");
                    prefs.edit().putString(FOLDER,tree).apply();
                    if (!tree.equals(old)) release(old);
                    selected=tree; ready=true; scanning=false;
                    String name=tree.isEmpty() ? "Папка приложения" : files.label;
                    summary=String.format(Locale.getDefault(),"%s\nАрхивов %d    ·    %.2f ГБ",name,files.count,files.bytes/1e9);
                    Log.i("HRMobile","launcher: ready archives="+files.count);
                    showReady();
                });
            } catch (Exception e) {
                runOnUiThread(()->{
                    if (isDestroyed() || isFinishing() || now!=generation) return;
                    if (!tree.equals(prefs.getString(FOLDER,""))) release(tree);
                    scanning=false;
                    if (explicit) {
                        error(e.getMessage()==null?"Нет доступа к архивам. Выберите папку заново.":e.getMessage());
                        if (tree.isEmpty() && getExternalFilesDir(null)!=null) details.append("\n"+getExternalFilesDir(null));
                    } else {
                        message("Где лежит игра?","Откройте папку с архивами pc_arch_*.bin и нажмите «Использовать эту папку».",CYAN);
                    }
                });
            }
        });
    }
    @Override protected void onActivityResult(int request,int result,Intent data) {
        super.onActivityResult(request,result,data);
        outside=false;
        if (request==PICK && result==RESULT_OK && data!=null && data.getData()!=null) {
            Uri tree=data.getData();
            try { getContentResolver().takePersistableUriPermission(tree,Intent.FLAG_GRANT_READ_URI_PERMISSION); }
            catch (RuntimeException e) { error("Android не сохранил доступ. Выберите доступную папку во внутренней памяти."); return; }
            scan(tree.toString(),true);
        } else if (request==PLAY) {
            playError=data==null ? null : data.getStringExtra("error");
            if (ready) showReady();
            else updateButtons();
        } else updateButtons();
    }
    @Override protected void onDestroy() { ++generation; worker.shutdownNow(); super.onDestroy(); }
}
