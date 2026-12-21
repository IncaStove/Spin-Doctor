// SPDX-License-Identifier: GPL-2.0-or-later
package org.spindoctor;

import android.app.Activity;
import android.content.Intent;
import android.content.SharedPreferences;
import android.app.AlertDialog;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.drawable.GradientDrawable;
import android.hardware.input.InputManager;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.text.InputType;
import android.util.AtomicFile;
import android.view.Gravity;
import android.view.HapticFeedbackConstants;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.widget.Button;
import android.widget.CheckBox;
import android.widget.FrameLayout;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.Toast;

import java.io.DataInputStream;
import java.io.DataOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.util.ArrayDeque;
import java.util.HashMap;
import java.util.Random;
import org.spindoctor.desktop.MenuTheme;

public final class ChallengeActivity extends Activity implements InputManager.InputDeviceListener {
    private static final int INK = 0xff000000;
    private static final int WARNING = 0xffff785d, GOLD = 0xffffd482;
    private static final String[] MODES = {"EMB", "Endless Random Grids", "Hard Levels", "Master Endless"};
    private static final String[] SPEEDS = {"Slow", "Normal", "Fast"};
    private static final int[] TEMPO_SCALE = {180, 100, 78};
    private final Handler handler = new Handler(Looper.getMainLooper());
    private final HashMap<Long, Integer> held = new HashMap<>();
    private final ArrayDeque<History> history = new ArrayDeque<>();
    private final Runnable ticker = this::tick;
    private final Runnable hideControls = this::hideControls;
    private ChallengeRun run;
    private SharedPreferences progress;
    private int customMask, customDifficulty = 1;
    private int selectedTempo = -1;
    private byte[] exportData;
    private SpinGrid grid;
    private BoardView board;
    private int bonusCell = -1;
    private long bonusAt, deathAt, nextBoardGain;
    private TextView hud;
    private Button power;
    private LinearLayout leftControls, rightControls;
    private AtomicFile save;
    private InputManager inputManager;
    private int mode, position, ticks, item, queued, controlAlpha;
    private long visited, nextTick, shieldUntil, slowUntil, pausedAt, lastContactAt;
    private boolean playing, foreground, haptics, pauseScreen, modeSubmenu, contactAvailable;
    private volatile int generation;
    private volatile boolean destroyed;

    private static final class History {
        final int state, ticks;
        final long visited, time;
        History(int state, int ticks, long visited, long time) {
            this.state = state;
            this.ticks = ticks;
            this.visited = visited;
            this.time = time;
        }
    }

    @Override public void onCreate(Bundle saved) {
        super.onCreate(saved);
        mode = Math.max(0, Math.min(3, getIntent().getIntExtra("mode", 0)));
        haptics = getIntent().getBooleanExtra("haptics", false);
        controlAlpha = getIntent().getIntExtra("opacity", 100);
        progress = getSharedPreferences("native-progress", MODE_PRIVATE);
        syncProgress();
        if (mode == ChallengeRun.MASTER && progress.getInt("bosses", 0) < RunProgress.MASTERY_BOSS)
            mode = ChallengeRun.EMB;
        save = new AtomicFile(new File(getFilesDir(), "challenge-" + mode + ".bin"));
        inputManager = getSystemService(InputManager.class);
        inputManager.registerInputDeviceListener(this, handler);
        selectedTempo = getPreferences(MODE_PRIVATE).getInt("speed-" + mode, -1);
        if (mode == ChallengeRun.MASTER && getIntent().hasExtra("master-stage")) configureMaster();
        else showStart();
    }

    @Override public void onWindowFocusChanged(boolean focus) {
        super.onWindowFocusChanged(focus);
        if (!focus) {
            release();
            return;
        }
        if (android.os.Build.VERSION.SDK_INT >= 30) {
            WindowInsetsController c = getWindow().getInsetsController();
            if (c != null) {
                c.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
                c.hide(WindowInsets.Type.systemBars());
            }
        } else {
            getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_FULLSCREEN
                | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY);
        }
    }

    @Override protected void onResume() {
        super.onResume();
        foreground = true;
        if (playing) startClock();
    }

    @Override protected void onPause() {
        foreground = false;
        handler.removeCallbacks(ticker);
        handler.removeCallbacks(hideControls);
        freezeClock();
        release();
        super.onPause();
    }

    @Override protected void onDestroy() {
        destroyed = true;
        generation++;
        handler.removeCallbacksAndMessages(null);
        inputManager.unregisterInputDeviceListener(this);
        super.onDestroy();
    }

    @Override public void onInputDeviceAdded(int id) {}
    @Override public void onInputDeviceChanged(int id) { onInputDeviceRemoved(id); }
    @Override public void onInputDeviceRemoved(int id) {
        held.entrySet().removeIf(entry -> entry.getKey() >>> 32 == (1L + id));
        queued = 0;
    }

    private int dp(float n) { return Math.round(n * getResources().getDisplayMetrics().density); }

    private LinearLayout column() {
        LinearLayout panel = new LinearLayout(this);
        panel.setOrientation(LinearLayout.VERTICAL);
        return panel;
    }

    private TextView label(String text, int size, int color) {
        TextView view = new TextView(this);
        view.setText(text);
        view.setTextSize(size);
        view.setTextColor(color);
        return view;
    }

    private GradientDrawable shape(int color, int radius, int stroke) {
        GradientDrawable bg = new GradientDrawable();
        bg.setColor(color);
        bg.setCornerRadius(dp(radius));
        if (stroke != 0) bg.setStroke(dp(1), stroke);
        return bg;
    }

    private Button button(String text, Runnable click) {
        Button b = new Button(this);
        b.setAllCaps(false);
        b.setTextColor(Color.WHITE);
        b.setText(text);
        b.setTextSize(15);
        b.setPadding(dp(10), dp(2), dp(10), dp(2));
        b.setMinHeight(dp(45));
        b.setMinimumHeight(dp(45));
        b.setOnClickListener(v -> click.run());
        return b;
    }

    private Button add(LinearLayout parent, String text, Runnable click) {
        Button b = button(text, click);
        MenuTheme.button(b);
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(-1, -2);
        params.topMargin = dp(6);
        parent.addView(b, params);
        return b;
    }

    private LinearLayout screen(String title, String detail) {
        playing = false;
        pauseScreen = false;
        modeSubmenu = false;
        handler.removeCallbacks(ticker);
        handler.removeCallbacks(hideControls);
        release();
        LinearLayout panel = MenuTheme.screen(this, 520);
        TextView heading = label(title, 26, MenuTheme.GOLD);
        MenuTheme.heading(heading);
        panel.addView(heading);
        if (!detail.isEmpty()) panel.addView(label(detail, 15, MenuTheme.PARCHMENT));
        return panel;
    }

    private void showStart() {
        selectedTempo = getPreferences(MODE_PRIVATE).getInt("speed-" + mode, -1);
        generation++;
        run = null;
        LinearLayout panel = screen(MODES[mode], mode == ChallengeRun.EMB
            ? "Easy → Medium → Boss. Spend points on one power-up between boards."
            : mode == ChallengeRun.ENDLESS ? "Play seeded grids until your first loss."
            : mode == ChallengeRun.MASTER ? "Custom full grids. Configure up to three compatible twists and the speed. Separate save and score."
            : "Fixed boards. Unlock them through EMB bosses. Retry as often as you like.");
        add(panel, "Speed · " + SPEEDS[tempo()], () -> chooseSpeed(this::showStart));
        if (mode == ChallengeRun.HARD) {
            add(panel, "Custom Levels", () -> startActivity(new android.content.Intent(this, org.spindoctor.desktop.CustomActivity.class)));
            for (int i = 0; i < SpinGrid.CHALLENGES.length; i++) {
                final int stage = i;
                Button choice = add(panel, "Hard Level " + (i + 1), () -> newRun(SpinGrid.CHALLENGES[stage], stage));
                boolean unlocked = i < RunProgress.unlockedHardLevels(progress.getInt("bosses", 0));
                choice.setEnabled(unlocked);
                if (!unlocked) choice.setText("Hard Level " + (i + 1) + " · unlock at boss " + RunProgress.HARD_UNLOCKS[i]);
                else if ((progress.getInt("hard-clears", 0) & (1 << i)) != 0)
                    choice.setText("✓ Hard Level " + (i + 1));
                if (i == 0) choice.requestFocus();
            }
        } else {
            long best = getPreferences(MODE_PRIVATE).getLong("best-" + mode, 0);
            if (best > 0) panel.addView(label("Best score " + best, 15, GOLD));
            ChallengeRun saved = read();
            Button fresh = add(panel, mode == ChallengeRun.MASTER ? "Configure new custom run" : "New random seed",
                () -> { if (mode == ChallengeRun.MASTER) configureMaster(); else askNew(new Random().nextLong()); });
            Button resume = add(panel, "Continue", () -> {
                if (saved == null) {
                    pickRunFile();
                    return;
                }
                run = saved;
                if (run.state == ChallengeRun.SHOP) showShop(0);
                else startBoard();
            });
            if (saved == null) fresh.requestFocus();
            else resume.requestFocus();
            if (mode != ChallengeRun.MASTER) add(panel, "Enter seed", this::chooseSeed);
            if (saved != null) add(panel, "Run files", () -> showRunFiles(saved));
        }
        if (mode == ChallengeRun.EMB) {
            int bosses = progress.getInt("bosses", 0);
            panel.addView(label(bosses >= 21 ? "MASTER · All eight hard challenges unlocked"
                : "Best boss " + bosses + " / 21 · Hard challenges "
                    + RunProgress.unlockedHardLevels(bosses) + "/8", 15, GOLD));
            if (bosses >= 21) add(panel, "Master Endless · Custom rules", () -> openMaster(false));
        }
        add(panel, "How to play", this::showHelp);
        add(panel, "Back to main menu", this::finish);
    }

    private void showHelp() {
        LinearLayout panel = screen("Clockwork boards",
            "Hold Swing or Flip to catch the next peg. Bounce reverses at a peg. Reverse changes direction immediately.\n\n"
            + "Steel walls bounce your hand back. Amber gates open and close on the beat.\n\n"
            + "Landing on a lit red spike ends the run. Red sentries sweep neighbouring pegs; leave before their hand arrives.\n\n"
            + "Silver pegs with blue shimmers give bonus points. Collect the gold and violet keys to unlock the sparkling green exit.\n\n"
            + "EMB bosses change key order and sentry layouts each cycle.");
        add(panel, "Back", this::showStart).requestFocus();
    }

    private void chooseSeed() {
        LinearLayout panel = screen("Enter seed", "Use a whole number to replay a board sequence.");
        modeSubmenu = true;
        EditText entry = new EditText(this);
        entry.setSingleLine(true);
        entry.setInputType(InputType.TYPE_CLASS_NUMBER | InputType.TYPE_NUMBER_FLAG_SIGNED);
        entry.setImeOptions(android.view.inputmethod.EditorInfo.IME_ACTION_DONE);
        entry.setHint("Seed number");
        MenuTheme.seedField(entry);
        LinearLayout.LayoutParams spacing = new LinearLayout.LayoutParams(-1,-2);
        spacing.topMargin = dp(12);
        panel.addView(entry,spacing);
        TextView feedback = label("",15,MenuTheme.PARCHMENT);
        feedback.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_POLITE);
        feedback.setVisibility(View.GONE);
        panel.addView(feedback);
        Runnable submit = () -> {
            try {
                long seed = Long.parseLong(entry.getText().toString().trim());
                feedback.setVisibility(View.GONE);
                getSystemService(android.view.inputmethod.InputMethodManager.class)
                    .hideSoftInputFromWindow(entry.getWindowToken(),0);
                askNew(seed);
            } catch (NumberFormatException invalid) {
                feedback.setText("Enter a whole number from −9223372036854775808 to 9223372036854775807.");
                feedback.setVisibility(View.VISIBLE);
            }
        };
        entry.setOnEditorActionListener((view, action, event) -> {
            if (action != android.view.inputmethod.EditorInfo.IME_ACTION_DONE) return false;
            submit.run();
            return true;
        });
        add(panel, "Start run", submit).requestFocus();
        add(panel, "Back", this::showStart);
    }

    private void showRunFiles(ChallengeRun saved) {
        LinearLayout panel = screen("Run files", "");
        modeSubmenu = true;
        add(panel, "Import run", this::importRun).requestFocus();
        add(panel, "Export saved run", () -> exportRun(saved));
        add(panel, "Back", this::showStart);
    }

    private void askNew(long seed) {
        if (read() == null) newRun(seed, 0);
        else new AlertDialog.Builder(this).setTitle("Replace your saved run?")
            .setMessage("Starting this seed will replace the current run in this mode.")
            .setPositiveButton("Start", (d, b) -> newRun(seed, 0))
            .setNegativeButton("Cancel", null).show();
    }

    private void newRun(long seed, int stage) {
        run = new ChallengeRun(mode, seed, stage);
        if (mode == ChallengeRun.HARD && stage >= RunProgress.unlockedHardLevels(progress.getInt("bosses", 0))) return;
        if (mode == ChallengeRun.MASTER) {
            run.masterTwists = customMask;
            run.masterDifficulty = selectedTempo >= 0 ? selectedTempo : customDifficulty;
        }
        persist();
        startBoard();
    }

    private void startBoard() {
        final ChallengeRun requested = run;
        final int requestId = ++generation;
        screen("Preparing board", requested.title());
        new Thread(() -> {
            SpinGrid generated = requested.grid();
            handler.post(() -> {
                if (destroyed || requestId != generation || run != requested) return;
                grid = generated;
                position = SpinGrid.initial();
                ticks = 0;
                visited = 1L << SpinGrid.START;
                bonusCell = -1;
                deathAt = 0;
                item = run.item;
                shieldUntil = slowUntil = pausedAt = 0;
                history.clear();
                boolean challenge = mode == ChallengeRun.HARD || mode == ChallengeRun.MASTER;
                LinearLayout briefing = screen(run.title() + (challenge ? "" : " · " + grid.description()),
                    challenge ? "The wall openings alternate between the top and bottom.\n" + grid.rule() : grid.rule());
                if (nextBoardGain > 0) {
                    briefing.addView(label("+" + nextBoardGain + " points  ·  Score " + run.score, 18, GOLD));
                    nextBoardGain = 0;
                }
                add(briefing, "Start board", this::showBoard).requestFocus();
                add(briefing, "Back to main menu", this::finish);
            });
        }, "board-generator").start();
    }

    private void showBoard() {
        playing = true;
        pauseScreen = false;
        FrameLayout root = new FrameLayout(this);
        root.setBackgroundColor(INK);
        root.setPadding(dp(10), dp(4), dp(10), dp(4));
        root.setOnApplyWindowInsetsListener((view, insets) -> {
            android.view.DisplayCutout cutout = android.os.Build.VERSION.SDK_INT >= 28 ? insets.getDisplayCutout() : null;
            view.setPadding(dp(10) + (cutout == null ? 0 : cutout.getSafeInsetLeft()),
                dp(4) + (cutout == null ? 0 : cutout.getSafeInsetTop()),
                dp(10) + (cutout == null ? 0 : cutout.getSafeInsetRight()),
                dp(4) + (cutout == null ? 0 : cutout.getSafeInsetBottom()));
            return insets;
        });
        LinearLayout top = new LinearLayout(this);
        top.setGravity(Gravity.CENTER_VERTICAL);

        hud = label("", 12, Color.WHITE);
        hud.setMaxLines(3);
        hud.setEllipsize(android.text.TextUtils.TruncateAt.END);
        top.addView(hud, new LinearLayout.LayoutParams(0, -2, 1));
        top.addView(button("Menu", this::showPause));

        boolean mirror = getIntent().getBooleanExtra("mirror", false);
        LinearLayout left = leftControls = column(), right = rightControls = column();
        left.setGravity(Gravity.CENTER);
        right.setGravity(Gravity.CENTER);
        board = new BoardView();
        root.addView(board, new FrameLayout.LayoutParams(-1, -1));
        root.addView(top, new FrameLayout.LayoutParams(-1, -2, Gravity.TOP));
        root.addView(left, new FrameLayout.LayoutParams(-2, -2, Gravity.LEFT | Gravity.BOTTOM));
        root.addView(right, new FrameLayout.LayoutParams(-2, -2, Gravity.RIGHT | Gravity.BOTTOM));
        boolean words = getIntent().getBooleanExtra("words", false);
        control(mirror ? right : left, "Reverse", words ? "Reverse" : "↶", 4);
        control(mirror ? right : left, "Bounce", words ? "Bounce" : "↟", SpinGrid.BOUNCE);
        control(mirror ? left : right, "Swing", words ? "Swing" : "↗", SpinGrid.SWING);
        control(mirror ? left : right, "Flip", words ? "Flip" : "⇄", SpinGrid.FLIP);
        if (mode == ChallengeRun.EMB) {
            power = button("", this::activate);
            root.addView(power, new FrameLayout.LayoutParams(-2, -2, Gravity.BOTTOM | Gravity.CENTER_HORIZONTAL));
            power.setVisibility(View.GONE);
        } else {
            power = null;
        }
        setContentView(root);
        updateHud();
        revealControls();
        if (foreground) startClock();
    }

    private void control(LinearLayout parent, String name, String text, int action) {
        Button b = button(text, () -> press(action));
        b.setContentDescription(name);
        if ((action == 4 && grid.hasTwist(8)) || (action == SpinGrid.BOUNCE && grid.hasTwist(7))) {
            b.setEnabled(false);
        }
        b.setTextSize(text.equals(name) ? 11 : 25);
        b.setPadding(0, 0, 0, 0);
        b.setBackground(shape(0x22000000, 100, Color.WHITE));
        b.setAlpha(controlAlpha / 100f);
        b.setFocusable(false);
        int size = Math.max(48, Math.min(78, getIntent().getIntExtra("size", 64)));
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(dp(size), dp(size));
        params.setMargins(dp(3), dp(5), dp(3), dp(5));
        parent.addView(b, params);
        final long source = action;
        b.setOnTouchListener((v, e) -> {
            switch (e.getActionMasked()) {
                case MotionEvent.ACTION_DOWN:
                    held.put(source, action);
                    b.setPressed(true);
                    b.setAlpha(1f);
                    b.setBackground(shape(0x33ffffff, 100, Color.WHITE));
                    press(action);
                    revealControls();
                    if (haptics) b.performHapticFeedback(HapticFeedbackConstants.VIRTUAL_KEY);
                    return true;
                case MotionEvent.ACTION_UP:
                case MotionEvent.ACTION_CANCEL:
                    held.remove(source);
                    b.setPressed(false);
                    b.setAlpha(controlAlpha / 100f);
                    b.setBackground(shape(0x22000000, 100, Color.WHITE));
                    revealControls();
                    return true;
                default: return true;
            }
        });
    }

    private void showPause() {
        if (!playing) return;
        freezeClock();
        LinearLayout panel = screen("Paused", run.title() + " · " + grid.description() + "\n\n" + grid.rule());
        pauseScreen = true;
        add(panel, "Resume", this::showBoard).requestFocus();
        add(panel, "Speed · " + SPEEDS[tempo()], () -> chooseSpeed(this::showBoard));
        if (mode == ChallengeRun.HARD) add(panel, "Retry board", this::retryHard);
        if (mode == ChallengeRun.MASTER) add(panel, "Change custom rules · restart board", () -> {
            customMask = run.masterTwists;
            customDifficulty = run.masterDifficulty;
            configureMaster();
        });
        if (mode != ChallengeRun.HARD) add(panel, "Export run · restart this board", () -> exportRun(run));
        add(panel, "Back to main menu", this::finish);
    }

    private int tempo() {
        if (selectedTempo >= 0) return selectedTempo;
        return mode == ChallengeRun.MASTER && run != null ? run.masterDifficulty : 1;
    }

    private void chooseSpeed(Runnable done) {
        new AlertDialog.Builder(this).setTitle("Spin speed")
            .setSingleChoiceItems(SPEEDS, tempo(), (dialog, speed) -> {
                selectedTempo = speed;
                getPreferences(MODE_PRIVATE).edit().putInt("speed-" + mode, speed).apply();
                dialog.dismiss();
                done.run();
            }).setNegativeButton("Cancel", null).show();
    }

    private void retryHard() { newRun(run.seed, run.stage); }

    private void freezeClock() {
        if (playing && pausedAt == 0) pausedAt = SystemClock.uptimeMillis();
    }

    private void startClock() {
        handler.removeCallbacks(ticker);
        long now = SystemClock.uptimeMillis();
        if (pausedAt != 0) {
            if (shieldUntil > pausedAt) shieldUntil += now - pausedAt;
            if (slowUntil > pausedAt) slowUntil += now - pausedAt;
            history.clear();
            pausedAt = 0;
        }
        nextTick = now + interval(now);
        lastContactAt = now;
        contactAvailable = true;
        handler.postAtTime(ticker, nextTick);
        revealControls();
    }

    private void revealControls() {
        if (!playing) return;
        leftControls.setVisibility(View.VISIBLE);
        rightControls.setVisibility(View.VISIBLE);
        handler.removeCallbacks(hideControls);
        handler.postDelayed(hideControls, 30000);
    }

    private void hideControls() {
        if (!playing) return;
        if (held.keySet().stream().anyMatch(id -> id > 0 && id <= 4)) {
            revealControls();
            return;
        }
        leftControls.setVisibility(View.INVISIBLE);
        rightControls.setVisibility(View.INVISIBLE);
    }

    private void tick() {
        if (!playing || !foreground) return;
        long now = SystemClock.uptimeMillis();
        history.addLast(new History(position, ticks, visited, now));
        while (history.size() > 1 && now - history.peekFirst().time > 3000) history.removeFirst();
        int action = queued;
        queued = 0;
        if (action == 0) {
            if (held.containsValue(SpinGrid.FLIP)) action = SpinGrid.FLIP;
            else if (held.containsValue(SpinGrid.SWING)) action = SpinGrid.SWING;
            else if (held.containsValue(SpinGrid.BOUNCE)) action = SpinGrid.BOUNCE;
        }
        int next = grid.advance(position, action, now < shieldUntil);
        contactAvailable = action == SpinGrid.WAIT && next >= 0;
        lastContactAt = now;
        if (!applyMove(next, action, false, now)) return;
        nextTick = now + interval(now);
        board.invalidate();
        updateHud();
        handler.postAtTime(ticker, nextTick);
    }

    private boolean applyMove(int next, int action, boolean catchNow, long now) {
        if (next < 0 && item == ChallengeRun.SHIELD) {
            item = -1;
            next = catchNow ? grid.catchAtContact(position, action, true) : grid.advance(position, action, true);
        }
        if (next < 0 && item == ChallengeRun.REWIND) {
            activate();
            next = position;
        }
        if (next < 0) {
            playing = false;
            deathAt = now;
            BoardView dying = board;
            dying.invalidate();
            handler.postDelayed(() -> {
                if (!destroyed && board == dying && deathAt != 0) showResult(false, 0);
            }, 450);
            return false;
        }
        position = next;
        int cell = SpinGrid.cell(position);
        if (grid.bonus[cell] && (visited & (1L << cell)) == 0) {
            bonusCell = cell;
            bonusAt = now;
        }
        visited |= 1L << SpinGrid.cell(position);
        if (!catchNow) ticks++;
        if (grid.clears(position)) {
            int previousBosses = progress.getInt("bosses", 0);
            long gain = run.clear(ticks, grid.bonusCount(visited), item);
            if (mode != ChallengeRun.HARD) {
                String record = "best-" + mode;
                if (run.score > getPreferences(MODE_PRIVATE).getLong(record, 0))
                    getPreferences(MODE_PRIVATE).edit().putLong(record, run.score).apply();
            }
            if (mode == ChallengeRun.EMB) {
                persist();
                int bosses = RunProgress.completedBosses(run);
                awardBosses(bosses);
                if (previousBosses < 21 && bosses >= 21) showMasterReward(gain);
                else showShop(gain);
            } else if (mode == ChallengeRun.ENDLESS || mode == ChallengeRun.MASTER) {
                nextBoardGain = gain;
                run.next();
                persist();
                startBoard();
            } else showResult(true, gain);
            return false;
        }
        return true;
    }

    private int interval(long now) {
        int duration = grid.beatDuration(position);
        duration = duration * TEMPO_SCALE[tempo()] / 100;
        return duration * (now < slowUntil ? 2 : 1);
    }

    private void press(int action) {
        if (!playing) return;
        if (action == 4) {
            if (grid.hasTwist(8)) return;
            long now = SystemClock.uptimeMillis();
            int duration = interval(now);
            long elapsed = duration - Math.max(0, Math.min(duration, nextTick-now));
            if (elapsed > 0) {
                int dir = SpinGrid.direction(position);
                position = SpinGrid.encode(SpinGrid.cell(position), (SpinGrid.angle(position)+dir+4)%4,
                    -dir, SpinGrid.phase(position), SpinGrid.keys(position));
                nextTick = now+elapsed;
                contactAvailable = false;
                handler.removeCallbacks(ticker);
                handler.postAtTime(ticker,nextTick);
            } else position = grid.reverseInput(position);
            board.invalidate();
        } else {
            long now = SystemClock.uptimeMillis();
            if (contactAvailable && now - lastContactAt <= Math.min(70, interval(now) / 4)
                && grid.canCatchAtContact(position)
                && !(action == SpinGrid.BOUNCE && grid.hasTwist(7))) {
                contactAvailable = false;
                queued = 0;
                history.addLast(new History(position, ticks, visited, now));
                int next = grid.catchAtContact(position, action, now < shieldUntil);
                if (applyMove(next, action, true, now)) {
                    board.invalidate();
                    updateHud();
                }
                return;
            }
            queued = action;
        }
    }

    private void activate() {
        if (!playing) return;
        long now = SystemClock.uptimeMillis();
        if (item == ChallengeRun.INVINCIBILITY) shieldUntil = now + 4000;
        else if (item == ChallengeRun.SLOW) slowUntil = now + 6000;
        else if (item == ChallengeRun.REWIND && !history.isEmpty()) {
            History rewind = history.peekFirst();
            position = rewind.state;
            ticks = rewind.ticks;
            visited = rewind.visited;
            history.clear();
            board.invalidate();
        } else return;
        item = -1;
        updateHud();
    }

    private void updateHud() {
        String text = run.title() + "  ·  Score " + (run.score + 1000L * Math.min(4,grid.bonusCount(visited)));
        if (grid.requiredKeys != 0) {
            int keys = SpinGrid.keys(position);
            text += "  ·  Keys " + Integer.bitCount(keys) + "/2";
            if (keys == 0 && grid.firstKey != 0) text += (grid.firstKey == 1 ? " · gold first" : " · violet first");
        }
        if (item != -1) text += "  ·  " + ChallengeRun.NAMES[item];
        long now = SystemClock.uptimeMillis();
        if (now < shieldUntil) text += "  ·  Protected";
        if (now < slowUntil) text += "  ·  Slow motion";
        hud.setText(text);
        if (power != null) {
            boolean active = item == ChallengeRun.INVINCIBILITY || item == ChallengeRun.REWIND || item == ChallengeRun.SLOW;
            power.setVisibility(active ? View.VISIBLE : View.GONE);
            if (active) power.setText("Use " + ChallengeRun.NAMES[item] + " · R1");
        }
    }

    private void showShop(long gain) {
        LinearLayout panel = screen("Board cleared", "Score " + run.score + "   ·   Spendable points " + run.wallet
            + (gain > 0 ? "   ·   +" + gain + " this board" : ""));
        for (int offered : run.offers()) {
            Button choice = add(panel, ChallengeRun.NAMES[offered] + " · " + ChallengeRun.COST[offered]
                + "\n" + ChallengeRun.DESCRIPTIONS[offered], () -> {
                    if (run.buy(offered)) {
                        persist();
                        showShop(gain);
                    }
                });
            boolean bought = run.item == offered;
            choice.setEnabled(run.item == -1 && run.wallet >= ChallengeRun.COST[offered]);
            choice.setAlpha(choice.isEnabled() || bought ? 1f : .50f);
            if (bought) choice.setText("Purchased · " + ChallengeRun.NAMES[offered]);
        }
        add(panel, run.item == -1 ? "Save points and continue" : "Start next board", () -> {
            run.next();
            persist();
            startBoard();
        }).requestFocus();
        add(panel, "Export run file", () -> exportRun(run));
        if (progress.getInt("bosses", 0) >= 21) add(panel, "Continue in custom Master Endless", () -> openMaster(true));
        add(panel, "Back to main menu", this::finish);
    }

    private void showResult(boolean clear, long gain) {
        if (mode != ChallengeRun.HARD) save.delete();
        if (clear && mode == ChallengeRun.HARD)
            progress.edit().putInt("hard-clears", progress.getInt("hard-clears", 0) | (1 << run.stage)).apply();
        LinearLayout panel = screen(clear ? "Challenge cleared" : "Run ended",
            run.title() + "  ·  Score " + run.score + (gain > 0 ? "  ·  +" + gain : "")
                + "\nSeed " + run.seed);
        if (mode == ChallengeRun.HARD) {
            if (clear && run.stage + 1 < RunProgress.unlockedHardLevels(progress.getInt("bosses", 0)))
                add(panel, "Next hard level", () -> newRun(SpinGrid.CHALLENGES[run.stage + 1], run.stage + 1)).requestFocus();
            add(panel, "Retry board", this::retryHard).requestFocus();
        } else add(panel, "Retry seed", () -> {
            run = run.retrySeed();
            persist();
            startBoard();
        }).requestFocus();
        add(panel, "Mode menu", this::showStart);
        add(panel, "Back to main menu", this::finish);
    }

    private void awardBosses(int bosses) {
        if (bosses > progress.getInt("bosses", 0)) progress.edit().putInt("bosses", bosses).apply();
    }

    private void syncProgress() {
        try (DataInputStream in = new DataInputStream(new AtomicFile(new File(getFilesDir(), "challenge-0.bin")).openRead())) {
            awardBosses(RunProgress.completedBosses(ChallengeRun.read(in, ChallengeRun.EMB)));
        } catch (IOException ignored) {
            // There may be no existing EMB save on a fresh installation.
        }
    }

    private void showMasterReward(long gain) {
        LinearLayout panel = screen("You’ve reached Master level",
            "21 bosses cleared. All eight hard challenges are unlocked.\n\n"
            + "Master Endless is yours: set your speed and choose up to three compatible twists. "
            + "Your EMB run can keep going with three twists per boss.");
        add(panel, "Continue EMB · three twists", () -> showShop(gain)).requestFocus();
        add(panel, "Choose custom rules going forward", () -> openMaster(true));
        add(panel, "Export this milestone", () -> exportRun(run));
    }

    private void openMaster(boolean carry) {
        Intent intent = new Intent(this, ChallengeActivity.class).putExtra("mode", ChallengeRun.MASTER);
        for (String name : new String[] {"words", "haptics", "mirror"})
            intent.putExtra(name, getIntent().getBooleanExtra(name, false));
        intent.putExtra("opacity", controlAlpha).putExtra("size", getIntent().getIntExtra("size", 64));
        if (carry && run != null) intent.putExtra("master-seed", run.seed).putExtra("master-stage", run.stage + 1);
        startActivity(intent);
    }

    private void configureMaster() {
        LinearLayout panel = screen("Master Endless", "Choose a speed and up to three compatible twists.");
        add(panel, "Speed · " + SPEEDS[tempo()], () -> chooseSpeed(this::configureMaster));
        for (int i = 0; i < SpinGrid.BOSSES.length; i++) {
            final int id = i;
            CheckBox choice = new CheckBox(this);
            choice.setText(SpinGrid.BOSSES[i] + " · " + SpinGrid.RULES[i]);
            choice.setTextColor(MenuTheme.PARCHMENT);
            choice.setChecked((customMask & (1 << i)) != 0);
            panel.addView(choice);
            choice.setOnCheckedChangeListener((view, enabled) -> {
                int mask = enabled ? customMask | (1 << id) : customMask & ~(1 << id);
                if (!SpinGrid.validModifiers(mask)) {
                    view.setChecked(false);
                    Toast.makeText(this, "Choose up to three compatible twists.", Toast.LENGTH_SHORT).show();
                } else customMask = mask;
            });
        }
        add(panel, run == null ? "Start custom run" : "Apply rules and restart this board", () -> {
            if (run != null) {
                run.masterTwists = customMask;
                run.masterDifficulty = selectedTempo >= 0 ? selectedTempo : customDifficulty;
                persist();
                startBoard();
                return;
            }
            long seed = getIntent().hasExtra("master-seed") ? getIntent().getLongExtra("master-seed", 0) : new Random().nextLong();
            int stage = getIntent().getIntExtra("master-stage", 0);
            if (read() == null) newRun(seed, stage);
            else new AlertDialog.Builder(this).setTitle("Replace saved Master run?")
                .setPositiveButton("Start", (d, b) -> newRun(seed, stage)).setNegativeButton("Cancel", null).show();
        });
        add(panel, "Back", this::showStart);
    }

    private void exportRun(ChallengeRun snapshot) {
        try {
            java.io.ByteArrayOutputStream bytes = new java.io.ByteArrayOutputStream();
            snapshot.write(new DataOutputStream(bytes));
            exportData = bytes.toByteArray();
            Intent picker = new Intent(Intent.ACTION_CREATE_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE)
                .setType("application/octet-stream").putExtra(Intent.EXTRA_TITLE,
                    "SpinDoctor-" + MODES[mode].replace(" ", "") + "-seed-" + snapshot.seed + ".spinrun");
            startActivityForResult(picker, 30);
        } catch (IOException e) {
            Toast.makeText(this, "Couldn’t prepare the save file.", Toast.LENGTH_SHORT).show();
        }
    }

    private void importRun() {
        new AlertDialog.Builder(this).setTitle("Import a run?")
            .setMessage("A valid file for this mode will replace its automatic save. Boards restart from their beginning.")
            .setPositiveButton("Choose file", (d, b) -> pickRunFile())
            .setNegativeButton("Cancel", null).show();
    }

    private void pickRunFile() {
        startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT)
            .addCategory(Intent.CATEGORY_OPENABLE).setType("*/*"), 31);
    }

    @Override protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (result != RESULT_OK || data == null || data.getData() == null) return;
        try {
            if (request == 30) {
                if (exportData == null) throw new IOException("Export expired");
                try (java.io.OutputStream out = getContentResolver().openOutputStream(data.getData(), "wt")) {
                    if (out == null) throw new IOException("No destination");
                    out.write(exportData);
                }
                exportData = null;
                Toast.makeText(this, "Run exported.", Toast.LENGTH_SHORT).show();
            } else if (request == 31) {
                try (java.io.InputStream stream = getContentResolver().openInputStream(data.getData())) {
                    if (stream == null) throw new IOException("No save data");
                    DataInputStream in = new DataInputStream(stream);
                    ChallengeRun imported = ChallengeRun.read(in, mode);
                    if (in.read() != -1) throw new IOException("Unexpected save data");
                    run = imported;
                }
                persist();
                if (mode == ChallengeRun.EMB) awardBosses(RunProgress.completedBosses(run));
                if (run.state == ChallengeRun.SHOP) showShop(0);
                else startBoard();
            }
        } catch (IOException | SecurityException e) {
            Toast.makeText(this, "Couldn’t read or write that run file. Import a .spinrun file for this mode.", Toast.LENGTH_LONG).show();
        }
    }

    private ChallengeRun read() {
        try (DataInputStream in = new DataInputStream(save.openRead())) {
            return ChallengeRun.read(in, mode);
        } catch (IOException e) {
            return null;
        }
    }

    private void persist() {
        if (mode == ChallengeRun.HARD) return;
        FileOutputStream out = null;
        try {
            out = save.startWrite();
            DataOutputStream data = new DataOutputStream(out);
            run.write(data);
            data.flush();
            save.finishWrite(out);
        } catch (IOException e) {
            if (out != null) save.failWrite(out);
            Toast.makeText(this, "Couldn’t save this run.", Toast.LENGTH_SHORT).show();
        }
    }

    private void release() {
        held.clear();
        queued = 0;
    }

    @Override public boolean dispatchKeyEvent(KeyEvent e) {
        boolean down = e.getAction() == KeyEvent.ACTION_DOWN;
        boolean first = down && e.getRepeatCount() == 0;
        int code = e.getKeyCode();
        if (!playing) {
            if (code == KeyEvent.KEYCODE_BUTTON_A && getCurrentFocus() instanceof Button) {
                if (first) getCurrentFocus().performClick();
                return true;
            }
            if (code == KeyEvent.KEYCODE_BUTTON_B) {
                if (first) onBackPressed();
                return true;
            }
            return super.dispatchKeyEvent(e);
        }
        if (code == KeyEvent.KEYCODE_BUTTON_START || code == KeyEvent.KEYCODE_ESCAPE) {
            if (first) showPause();
            return true;
        }
        if (code == KeyEvent.KEYCODE_BUTTON_R1 || code == KeyEvent.KEYCODE_ENTER) {
            if (first) activate();
            return true;
        }
        int action;
        switch (code) {
            case KeyEvent.KEYCODE_BUTTON_A: case KeyEvent.KEYCODE_X: action = SpinGrid.SWING; break;
            case KeyEvent.KEYCODE_BUTTON_B: case KeyEvent.KEYCODE_C: action = SpinGrid.BOUNCE; break;
            case KeyEvent.KEYCODE_BUTTON_X: case KeyEvent.KEYCODE_SHIFT_LEFT: action = SpinGrid.FLIP; break;
            case KeyEvent.KEYCODE_BUTTON_Y: case KeyEvent.KEYCODE_SPACE: action = 4; break;
            default: return super.dispatchKeyEvent(e);
        }
        long source = ((1L + e.getDeviceId()) << 32) | code;
        if (first) {
            held.put(source, action);
            press(action);
            if (e.getDeviceId() >= 0) hideControls();
        } else if (!down) held.remove(source);
        return true;
    }

    @Override public void onBackPressed() {
        if (playing) showPause();
        else if (pauseScreen) showBoard();
        else if (modeSubmenu) showStart();
        else if (run != null) showStart();
        else finish();
    }

    private final class BoardView extends View {
        private final Paint pen = new Paint(Paint.ANTI_ALIAS_FLAG);
        BoardView() {
            super(ChallengeActivity.this);
            setContentDescription("Green circle: exit. Gold: collect. Red: danger. Hold a move until the arm reaches the next peg.");
        }

        @Override public boolean onTouchEvent(MotionEvent e) {
            if (e.getActionMasked() == MotionEvent.ACTION_DOWN) revealControls();
            return true;
        }

        @Override protected void onDraw(Canvas c) {
            super.onDraw(c);
            long now = SystemClock.uptimeMillis();
            float step = Math.min(getWidth() / (SpinGrid.WIDTH + 1f), (getHeight() - dp(55)) / (SpinGrid.HEIGHT + 1f));
            if (step < 1) return;
            float x0 = (getWidth() - step * (SpinGrid.WIDTH - 1)) / 2;
            float y0 = dp(30) + (getHeight() - step * (SpinGrid.HEIGHT - 1)) / 2;
            float p = Math.max(0, Math.min(1, 1f - (nextTick - now) / (float)interval(now)));
            BoardArt.paint(new BoardArt.Surface() {
                public void line(float x,float y,float ex,float ey,float width,int color) {
                    pen.setColor(color); pen.setStrokeWidth(width); pen.setStyle(Paint.Style.STROKE);
                    c.drawLine(x,y,ex,ey,pen);
                }
                public void disc(float x,float y,float radius,int color) {
                    pen.setColor(color); pen.setStyle(Paint.Style.FILL); c.drawCircle(x,y,radius,pen);
                }
                public void ring(float x,float y,float radius,float width,int color) {
                    pen.setColor(color); pen.setStrokeWidth(width); pen.setStyle(Paint.Style.STROKE);
                    c.drawCircle(x,y,radius,pen);
                }
            }, grid, position, visited, step, x0, y0, p, now / 1000f);
            pen.setStyle(Paint.Style.FILL);
            float a = (SpinGrid.angle(position) + SpinGrid.direction(position) * p) * (float)Math.PI / 2;
            float x = x0 + step * (SpinGrid.cell(position) % SpinGrid.WIDTH);
            float y = y0 + step * (SpinGrid.cell(position) / SpinGrid.WIDTH);
            float tipX = x + (float)Math.cos(a) * step, tipY = y + (float)Math.sin(a) * step;
            if (deathAt != 0) {
                float age = Math.min(1, (now - deathAt) / 450f);
                pen.setStyle(Paint.Style.STROKE);
                pen.setStrokeWidth(dp(3));
                pen.setColor(0x00ff8654 | ((int)(255 * (1 - age)) << 24));
                c.drawCircle(x, y, step * (.2f + age), pen);
                c.drawCircle(x, y, step * (.1f + .65f * age), pen);
                pen.setStyle(Paint.Style.FILL);
                if (age < 1) postInvalidateOnAnimation();
                return;
            }
            pen.setColor(now < shieldUntil ? GOLD : 0xffeafffb);
            pen.setStrokeCap(Paint.Cap.ROUND);
            pen.setStrokeWidth(dp(4));
            pen.setColor(0xff17473e);
            pen.setStrokeWidth(dp(9));
            c.drawLine(x, y, tipX, tipY, pen);
            pen.setColor(now < shieldUntil ? GOLD : 0xffeafffb);
            pen.setStrokeWidth(dp(4));
            c.drawLine(x, y, tipX, tipY, pen);
            if (progress.getInt("bosses", 0) >= 21) {
                pen.setStyle(Paint.Style.STROKE);
                pen.setStrokeWidth(dp(1));
                pen.setColor(GOLD);
                c.drawCircle(x, y, step * .23f, pen);
                pen.setStyle(Paint.Style.FILL);
                pen.setColor(now < shieldUntil ? GOLD : 0xffeafffb);
            }
            c.drawCircle(x, y, step * .13f, pen);
            if (bonusCell >= 0 && grid.bonusCount(visited) <= 4 && now - bonusAt < 850) {
                pen.setColor(GOLD);
                pen.setTextSize(dp(16));
                pen.setTextAlign(Paint.Align.CENTER);
                c.drawText("+1000", x0 + step * (bonusCell % SpinGrid.WIDTH),
                    y0 + step * (bonusCell / SpinGrid.WIDTH) - dp(12) - (now - bonusAt) * dp(1) / 30f, pen);
            }
            if (playing && foreground) postInvalidateOnAnimation();
        }
    }
}
