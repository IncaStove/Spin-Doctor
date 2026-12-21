// SPDX-License-Identifier: GPL-2.0-or-later
package org.spindoctor.desktop;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.SharedPreferences;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Rect;
import android.graphics.Typeface;
import android.os.Bundle;
import android.os.SystemClock;
import android.util.SparseIntArray;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;

public final class CustomActivity extends Activity {
    static { System.loadLibrary("spin_custom"); }
    private static native long create(int stage);
    private static native void destroy(long handle);
    private static native int levelCount();
    private static native String name(int stage);
    private static native String note(int stage);
    private static native void resumeBoard(long board, long now, long paused);
    private static native void press(long board, int action, long now);
    private static native int tick(long board, int held, long now);
    private static native int keys(long board);
    private static native int requiredKeys(long board);
    private static native void setTempo(long board, int tempo);
    private static native int score(long board);
    private static native int[] scene(long board, long now, boolean playing);

    private static final int INK = 0xff000000, IVORY = 0xffffffff;
    private static final long CONTROL_IDLE_MS = 30_000;
    private static final String[] ICONS = {"", "↗", "⇄", "↟", "↶"};
    private static final String[] ACTIONS = {"", "Swing", "Flip", "Bounce", "Reverse"};
    private static final float[] CONTROL_X = {0, 950, 908, 92, 50};
    private static final float[] CONTROL_Y = {0, 507, 565, 565, 507};
    private final SparseIntArray pointers = new SparseIntArray();
    private final SparseIntArray keys = new SparseIntArray();
    private long nativeBoard;
    private long pausedAt;
    private long lastControlActivity;
    private int stage;
    private int result;
    private int keyTarget;
    private int tempo;
    private long resultAt;
    private boolean playing;
    private AlertDialog dialog;
    private BoardView boardView;
    private SharedPreferences progress;

    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        progress = getSharedPreferences("custom-levels", MODE_PRIVATE);
        tempo = progress.getInt("tempo", 0);
        immersive();
        list();
    }
    @Override public void onWindowFocusChanged(boolean focused) {
        super.onWindowFocusChanged(focused);
        if (focused) immersive();
    }
    private void immersive() {
        getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
            | View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
            | View.SYSTEM_UI_FLAG_LAYOUT_STABLE | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
            | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION);
    }
    private int dp(int value) {
        return Math.round(value * getResources().getDisplayMetrics().density);
    }
    private void list() {
        releaseBoard();
        boardView = null;
        LinearLayout content = MenuTheme.screen(this, 680);
        content.setGravity(Gravity.CENTER_HORIZONTAL);
        TextView heading = new TextView(this);
        heading.setGravity(Gravity.CENTER);
        heading.setText("Custom Levels");
        heading.setTextSize(32);
        MenuTheme.heading(heading);
        content.addView(heading);
        Button first = null;
        final int count = levelCount();
        for (int start = 0; start < count; start += 2) {
            LinearLayout columns = new LinearLayout(this);
            content.addView(columns, new LinearLayout.LayoutParams(-1, -2));
            for (int col = 0; col < 2 && start + col < count; ++col) {
                final int index = start + col;
                final Button entry = new Button(this);
                MenuTheme.button(entry);
                entry.setText(name(index) + (progress.getBoolean("clear-" + index, false) ? "  ✓" : ""));
                entry.setOnClickListener(view -> start(index, true));
                LinearLayout.LayoutParams margin = new LinearLayout.LayoutParams(0, -2, 1);
                margin.setMargins(dp(4),dp(6),dp(4),0);
                columns.addView(entry, margin);
                if (first == null) first = entry;
            }
        }
        Button speed = new Button(this);
        MenuTheme.button(speed);
        speed.setText("Speed · " + new String[]{"Slow", "Normal", "Fast"}[tempo]);
        speed.setOnClickListener(view -> selectSpeed(false));
        content.addView(speed);
        if (first != null) first.requestFocus();
    }
    private void start(int index, boolean briefing) {
        releaseBoard();
        stage = index;
        try {
            nativeBoard = create(index);
        } catch (IllegalStateException failure) {
            dialog = new AlertDialog.Builder(this).setMessage(failure.getMessage()).setPositiveButton("OK", null).show();
            return;
        }
        result = 0;
        resultAt = 0;
        setTempo(nativeBoard, tempo);
        keyTarget = requiredKeys(nativeBoard);
        boardView = new BoardView();
        setContentView(boardView);
        if (briefing) {
            pausedAt = SystemClock.uptimeMillis();
            dialog = new AlertDialog.Builder(this).setTitle(name(stage)).setMessage(note(stage))
                .setPositiveButton("Play", (d, b) -> begin()).setNegativeButton("Levels", (d, b) -> list())
                .setOnCancelListener(d -> list()).show();
        } else begin();
    }
    private void begin() {
        if (nativeBoard == 0) return;
        final long now = SystemClock.uptimeMillis();
        resumeBoard(nativeBoard, now, pausedAt == 0 ? now : pausedAt);
        lastControlActivity = now;
        playing = true;
        if (boardView != null) boardView.postInvalidateOnAnimation();
    }
    private void freeze() {
        playing = false;
        pausedAt = SystemClock.uptimeMillis();
        pointers.clear();
        keys.clear();
    }
    private void pause() {
        if (!playing) return;
        freeze();
        dialog = new AlertDialog.Builder(this).setTitle("Paused")
            .setPositiveButton("Resume", (d, b) -> begin())
            .setNeutralButton("Speed / Restart", (d, b) -> selectSpeed(true))
            .setNegativeButton("Levels", (d, b) -> list()).setOnCancelListener(d -> begin()).show();
    }

    private void selectSpeed(boolean paused) {
        AlertDialog.Builder choices = new AlertDialog.Builder(this).setTitle("Spin speed")
            .setSingleChoiceItems(new String[]{"Slow", "Normal", "Fast"}, tempo, (d, speed) -> {
                tempo = speed;
                progress.edit().putInt("tempo", tempo).apply();
                d.dismiss();
                if (paused) { setTempo(nativeBoard, tempo); begin(); }
                else list();
            });
        if (paused) choices.setPositiveButton("Restart board", (d,b) -> start(stage, false))
            .setNegativeButton("Resume", (d,b) -> begin()).setOnCancelListener(d -> begin());
        else choices.setNegativeButton("Cancel", null);
        dialog = choices.show();
    }
    private void finishBoard() {
        freeze();
        if (result == 1) progress.edit().putBoolean("clear-" + stage, true).apply();
        AlertDialog.Builder finish = new AlertDialog.Builder(this)
            .setTitle(result == 1 ? "Level cleared" : "Try again")
            .setMessage("Score " + (score(nativeBoard) + (result == 1 ? 1000 : 0)))
            .setPositiveButton("Retry", (d, b) -> start(stage, false))
            .setNegativeButton("Levels", (d, b) -> list()).setOnCancelListener(d -> list());
        if (result == 1 && stage + 1 < levelCount()) finish.setNeutralButton("Next level", (d, b) -> start(stage + 1, true));
        dialog = finish.show();
    }
    private void releaseBoard() {
        freeze();
        if (nativeBoard != 0) {
            destroy(nativeBoard);
            nativeBoard = 0;
        }
    }
    @Override protected void onPause() {
        if (playing) pause();
        super.onPause();
    }
    @Override protected void onDestroy() {
        if (dialog != null) dialog.dismiss();
        releaseBoard();
        super.onDestroy();
    }
    @Override public void onBackPressed() {
        if (playing) pause();
        else if (nativeBoard != 0) list();
        else super.onBackPressed();
    }
    private int held() {
        int mask = 0;
        for (int i = 0; i < pointers.size(); ++i) mask |= 1 << pointers.valueAt(i);
        for (int i = 0; i < keys.size(); ++i) mask |= 1 << keys.valueAt(i);
        return mask;
    }
    private void down(SparseIntArray source, int token, int action) {
        lastControlActivity = SystemClock.uptimeMillis();
        final boolean already = (held() & (1 << action)) != 0;
        source.put(token, action);
        if (!already) press(nativeBoard, action, SystemClock.uptimeMillis());
    }
    @Override public boolean dispatchKeyEvent(KeyEvent event) {
        if (!playing) return super.dispatchKeyEvent(event);
        int action;
        switch (event.getKeyCode()) {
        case KeyEvent.KEYCODE_BUTTON_A: case KeyEvent.KEYCODE_Z: action = 1; break;
        case KeyEvent.KEYCODE_BUTTON_X: case KeyEvent.KEYCODE_X: action = 2; break;
        case KeyEvent.KEYCODE_BUTTON_B: case KeyEvent.KEYCODE_C: action = 3; break;
        case KeyEvent.KEYCODE_BUTTON_Y: case KeyEvent.KEYCODE_SPACE: action = 4; break;
        case KeyEvent.KEYCODE_BUTTON_START: case KeyEvent.KEYCODE_ESCAPE:
            if (event.getAction() == KeyEvent.ACTION_DOWN && event.getRepeatCount() == 0) pause();
            return true;
        default: return super.dispatchKeyEvent(event);
        }
        final int token = event.getDeviceId() * 256 + event.getKeyCode();
        if (event.getAction() == KeyEvent.ACTION_DOWN && event.getRepeatCount() == 0) down(keys, token, action);
        else if (event.getAction() == KeyEvent.ACTION_UP) keys.delete(token);
        lastControlActivity = SystemClock.uptimeMillis();
        return true;
    }

    private final class BoardView extends View {
        private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Rect cutoutBounds = new Rect();
        private float scale = 1, left, top;
        private int displayedScore;
        private long scoreAt;
        BoardView() {
            super(CustomActivity.this);
            setFocusable(true);
            setContentDescription("Custom level. Reverse and Bounce on the left. Swing and Flip on the right.");
            setOnApplyWindowInsetsListener((view,insets) -> {
                if (android.os.Build.VERSION.SDK_INT >= 28 && insets.getDisplayCutout() != null) {
                    android.view.DisplayCutout cutout = insets.getDisplayCutout();
                    cutoutBounds.set(cutout.getSafeInsetLeft(), cutout.getSafeInsetTop(),
                        cutout.getSafeInsetRight(), cutout.getSafeInsetBottom());
                }
                invalidate();
                return insets;
            });
        }
        @Override protected void onDraw(Canvas canvas) {
            if (nativeBoard == 0) return;
            final long now = SystemClock.uptimeMillis();
            if (playing && result == 0) {
                result = tick(nativeBoard, held(), now);
                if (result != 0) resultAt = now;
            }
            if (playing && result != 0 && now - resultAt >= (result < 0 ? 450 : 0)) {
                playing = false;
                post(() -> { if (boardView == this) finishBoard(); });
            }
            canvas.drawColor(INK);
            final int width = getWidth()-cutoutBounds.left-cutoutBounds.right;
            final int height = getHeight()-cutoutBounds.top-cutoutBounds.bottom;
            scale = Math.min(width / 1000f, height / 600f);
            if (scale <= 0) return;
            left = cutoutBounds.left + (width - 1000*scale)/2;
            top = cutoutBounds.top + (height - 600*scale)/2;
            canvas.save();
            canvas.translate(left,top);
            canvas.scale(scale,scale);
            final int[] commands = scene(nativeBoard,now,playing);
            paint.setStrokeCap(Paint.Cap.ROUND);
            if (commands != null) for (int i = 0; i < commands.length; i += 7) {
                float x=Float.intBitsToFloat(commands[i+1]), y=Float.intBitsToFloat(commands[i+2]);
                float a=Float.intBitsToFloat(commands[i+3]), b=Float.intBitsToFloat(commands[i+4]);
                paint.setColor(commands[i+6]);
                paint.setStrokeWidth(Float.intBitsToFloat(commands[i+5]));
                paint.setStyle(commands[i]==1 ? Paint.Style.FILL : Paint.Style.STROKE);
                if (commands[i]==0) canvas.drawLine(x,y,a,b,paint);
                else canvas.drawCircle(x,y,a,paint);
            }
            text(canvas,name(stage),38,80,51,Paint.Align.LEFT,Typeface.DEFAULT_BOLD);
            int total = score(nativeBoard);
            if (total > displayedScore) scoreAt = now;
            displayedScore = total;
            text(canvas,"Score " + total,20,650,53,Paint.Align.RIGHT,Typeface.SANS_SERIF);
            if (scoreAt > 0 && now - scoreAt < 850)
                text(canvas,"+1000",23,675,71-(now-scoreAt)/32f,Paint.Align.LEFT,Typeface.DEFAULT_BOLD);
            if(keyTarget>0)text(canvas,"Keys "+keys(nativeBoard)+"/"+keyTarget,18,805,53,Paint.Align.RIGHT,Typeface.SANS_SERIF);
            text(canvas,"Menu",20,940,53,Paint.Align.RIGHT,Typeface.SANS_SERIF);
            int held = held();
            if (held != 0) lastControlActivity = now;
            final boolean controlsVisible = now - lastControlActivity < CONTROL_IDLE_MS;
            for (int i = 1; i <= 4; ++i) {
                if (!controlsVisible) break;
                final float x = CONTROL_X[i], y = CONTROL_Y[i];
                final boolean down = (held & (1 << i)) != 0;
                paint.setStyle(Paint.Style.FILL);
                paint.setColor(down ? 0xdd537269 : 0xcf141b1d);
                canvas.drawCircle(x,y,25,paint);
                paint.setStyle(Paint.Style.STROKE);
                paint.setStrokeWidth(1.6f);
                paint.setColor(down ? 0xffe0fff6 : 0xffa0aaa6);
                canvas.drawCircle(x,y,24,paint);
                text(canvas,ICONS[i],27,x,y+9,Paint.Align.CENTER,Typeface.SANS_SERIF);
            }
            canvas.restore();
            if (playing) postInvalidateOnAnimation();
        }
        private void fill(Canvas canvas,float l,float t,float r,float b,int color) {
            paint.setStyle(Paint.Style.FILL);
            paint.setColor(color);
            canvas.drawRect(l,t,r,b,paint);
        }
        private void text(Canvas canvas,String value,float size,float x,float y,Paint.Align alignment,Typeface typeface) {
            paint.setTextSize(size);
            paint.setTypeface(typeface);
            paint.setStyle(Paint.Style.FILL);
            paint.setColor(IVORY);
            paint.setTextAlign(alignment);
            canvas.drawText(value,x,y,paint);
        }
        @Override public boolean onTouchEvent(MotionEvent event) {
            if (!playing) return true;
            final int action = event.getActionMasked(), index = event.getActionIndex();
            final int token = event.getPointerId(index);
            if (action == MotionEvent.ACTION_DOWN || action == MotionEvent.ACTION_POINTER_DOWN) {
                final long now = SystemClock.uptimeMillis();
                final boolean hidden = now - lastControlActivity >= CONTROL_IDLE_MS;
                lastControlActivity = now;
                final float x=(event.getX(index)-left)/scale, y=(event.getY(index)-top)/scale;
                if (x>=860 && y<82) { pause(); return true; }
                if (hidden) return true;
                for (int i=1;i<=4;++i) {
                    final float dx=x-CONTROL_X[i], dy=y-CONTROL_Y[i];
                    if (dx*dx+dy*dy<=33*33) { down(pointers,token,i); break; }
                }
            } else if (action==MotionEvent.ACTION_UP || action==MotionEvent.ACTION_POINTER_UP) {
                pointers.delete(token);
                lastControlActivity = SystemClock.uptimeMillis();
            } else if (action==MotionEvent.ACTION_CANCEL) pointers.clear();
            return true;
        }
    }
}
