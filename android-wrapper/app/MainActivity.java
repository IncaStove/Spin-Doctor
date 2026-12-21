// SPDX-License-Identifier: GPL-2.0-or-later
package org.spindoctor;

import android.app.Activity;
import android.content.Intent;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.LinearGradient;
import android.graphics.Shader;
import android.graphics.Path;
import android.graphics.Rect;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.hardware.input.InputManager;
import android.content.res.ColorStateList;
import android.content.SharedPreferences;
import android.media.AudioAttributes;
import android.media.AudioFormat;
import android.media.AudioTrack;
import android.net.Uri;
import android.os.Bundle;
import android.os.SystemClock;
import android.provider.DocumentsContract;
import android.view.Gravity;
import android.view.InputDevice;
import android.view.HapticFeedbackConstants;
import android.view.KeyEvent;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.MotionEvent;
import android.view.View;
import android.widget.Button;
import android.widget.ImageView;
import android.widget.SeekBar;
import android.widget.FrameLayout;
import android.widget.ScrollView;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.Toast;
import android.util.AtomicFile;

import java.io.*;
import java.util.*;
import java.util.concurrent.ConcurrentLinkedQueue;
import java.util.concurrent.atomic.AtomicInteger;
import java.util.concurrent.atomic.AtomicBoolean;
import java.util.concurrent.atomic.AtomicReference;
import org.spindoctor.desktop.MenuTheme;

public class MainActivity extends Activity implements InputManager.InputDeviceListener {
    private static final int IMPORT = 1, IMPORT_CLOCK = 2, IMPORT_USD = 3;
    private static final int SAMPLE_RATE = 48000;
    private static final String RUNTIME_URL =
        "https://archive.org/download/emularity_win31/win31_nonshell.zip";
    private static final int SWING = 120, BOUNCE = 99, FLIP = 304, REVERSE = 32;
    private static final int HIDE_DELAY_MS = 30000;
    private static final int MAX_STATE_SIZE = 64 * 1024 * 1024;
    private enum Action { SAVE, LOAD, MAIN_MENU, HOME }
    private enum StartMode { PLAY, CONTINUE }
    private static final Object CORE_LOCK = new Object();
    private static final String[] ACTION_LABELS = {"Reverse", "Bounce", "Swing", "Flip"};
    private static final int[] ACTION_CODES = {REVERSE, BOUNCE, SWING, FLIP};

    static { System.loadLibrary("spinrunner"); }
    private static native boolean openCore(String directory);
    private static native long runFrame(int dx, int dy, boolean click);
    private static native void copyVideo(Bitmap bitmap);
    private static native int copyAudio(short[] samples);
    private static native void key(int code, boolean down);
    private static native void closeCore();
    private static native byte[] saveCore();
    private static native boolean loadCore(byte[] state);
    private static native void resetCore();
    private static native boolean onTitleScreen();
    private static native boolean onOptionsScreen();
    private static native int menuPointer(int lastX, int lastY);
    private static native int pointerStep(int delta);

    private final ConcurrentLinkedQueue<Integer> keys = new ConcurrentLinkedQueue<>();
    private final AtomicInteger deltaX = new AtomicInteger();
    private final AtomicInteger deltaY = new AtomicInteger();
    private final AtomicInteger taps = new AtomicInteger();
    private final ConcurrentLinkedQueue<Action> actions = new ConcurrentLinkedQueue<>();
    private final Map<Long, Integer> heldKeys = new HashMap<>();
    private volatile boolean paused;
    private volatile boolean menuOpen;
    private volatile boolean gameAttached;
    private volatile boolean loadingGame;
    private volatile long lastCoreProgress;
    private volatile String coreStage = "Idle";
    private InputManager inputManager;
    private boolean setupVisible;
    private boolean editionsVisible;
    private boolean settingsOpen;
    private boolean editorOpen;
    private final AtomicReference<StartMode> startRequest = new AtomicReference<>();
    private final AtomicBoolean suspendRequested = new AtomicBoolean();
    private final SuspendSession session = new SuspendSession();
    private volatile float stickX, stickY;
    private volatile int padX, padY;
    private volatile boolean titleVisible;
    private volatile boolean optionsVisible;
    private final AtomicReference<ScreenTap> directTap = new AtomicReference<>();
    private volatile int pointerReset;
    private static final class ScreenTap {
        final int x, y;
        ScreenTap(int x, int y) { this.x = x; this.y = y; }
    }
    private int openOptionsFrames;
    private boolean releaseEnter;
    private boolean mouseMode;
    private boolean actionPending;
    private boolean fillScreen;
    private boolean wordControls;
    private final List<ActionButton> actionButtons = new ArrayList<>();
    private int menuStickDirection;
    private AtomicFile quickSave;
    private AtomicFile suspendSave;
    private final TouchLayout touchLayout = new TouchLayout();
    private FrameLayout gameRoot;
    private FrameLayout menu;
    private ControlOverlay controls;
    private Button mouseButton, resumeButton, loadButton, displayModeButton, wordModeButton;
    private TextView menuStatus;
    private final Runnable hideControls = () -> showTouchControls(false);
    private volatile boolean stopped;
    private File content;
    private Thread emulation;
    private Display display;

    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        immerse();
        fillScreen = getPreferences(MODE_PRIVATE).getBoolean("fillScreen", false);
        wordControls = getPreferences(MODE_PRIVATE).getBoolean("wordControls", false);
        loadTouchLayout();
        quickSave = new AtomicFile(new File(getFilesDir(), "quick-save.bin"));
        suspendSave = new AtomicFile(new File(getFilesDir(), "suspend-save.bin"));
        content = new File(getFilesDir(), "SpinDoctor.dosz");
        inputManager = getSystemService(InputManager.class);
        inputManager.registerInputDeviceListener(this, null);
        showHome();
    }

    @Override public void onWindowFocusChanged(boolean focused) {
        super.onWindowFocusChanged(focused);
        if (focused) immerse();
    }

    private void immerse() {
        if (android.os.Build.VERSION.SDK_INT >= 30) {
            getWindow().setDecorFitsSystemWindows(false);
            WindowInsetsController controller = getWindow().getDecorView().getWindowInsetsController();
            if (controller != null) {
                controller.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
                controller.hide(WindowInsets.Type.systemBars());
            }
        } else {
            getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_FULLSCREEN
                | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY);
        }
    }

    @Override protected void onResume() { super.onResume(); paused = false; }
    @Override protected void onPause() {
        paused = true;
        releaseControls();
        super.onPause();
    }
    @Override protected void onStop() {
        if (gameAttached) suspendRequested.set(true);
        super.onStop();
    }

    @Override protected void onDestroy() {
        stopped = true;
        inputManager.unregisterInputDeviceListener(this);
        if (gameRoot != null) gameRoot.removeCallbacks(hideControls);
        super.onDestroy();
    }

    @Override public void onBackPressed() {
        if (editorOpen) showSettings();
        else if (settingsOpen) closeSettings();
        else if (gameAttached) toggleMenu();
        else if (setupVisible || editionsVisible) showHome();
        else super.onBackPressed();
    }

    private int dp(float size) {
        return Math.round(size * getResources().getDisplayMetrics().density);
    }

    private Button button(String label) {
        Button button = new Button(this);
        button.setText(label);
        MenuTheme.button(button);
        return button;
    }

    protected boolean clockEdition() { return false; }

    private InputStream editionGameStream() throws IOException {
        if (!clockEdition()) return new FileInputStream(new File(getFilesDir(),"game.zip"));
        File imported = new File(getFilesDir(), "game.zip");
        return imported.isFile() ? new FileInputStream(imported) : getAssets().open("clockwerx.zip");
    }

    private void pickUltimate() {
        if (emulation != null) {
            Toast.makeText(this, "Close and reopen before changing game files.", Toast.LENGTH_LONG).show();
            return;
        }
        new android.app.AlertDialog.Builder(this).setTitle("Import Ultimate Spin Doctor")
            .setMessage(content.isFile() ? "Choose your original Ultimate Spin Doctor ISO. The installed Windows runtime will be reused."
                : "Choose your original Ultimate Spin Doctor ISO. First-time setup also needs a Windows 3.1 runtime ZIP.")
            .setNegativeButton("Cancel", null)
            .setPositiveButton("Choose ISO", (d,w) -> pickFromDownloads(IMPORT_USD)).show();
    }

    private void pickFromDownloads(int request) {
        Intent picker = new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*");
        picker.putExtra(DocumentsContract.EXTRA_INITIAL_URI,
            DocumentsContract.buildDocumentUri("com.android.externalstorage.documents", "primary:Download"));
        startActivityForResult(picker, request);
    }

    private void importUltimate(Uri uri) {
        editionPanel("Ultimate Spin Doctor", "Checking game files…");
        new Thread(() -> {
            File temp = null;
            File combined = null;
            try {
                temp = File.createTempFile("ultimate-", ".zip", getFilesDir());
                try (InputStream in = getContentResolver().openInputStream(uri);
                     OutputStream out = new FileOutputStream(temp)) {
                    if (in == null) throw new IOException("Cannot open game file");
                    GameArchive.prepareUltimateMedia(in, getCacheDir(), out);
                }
                final boolean reuseRuntime = content.isFile();
                if (reuseRuntime) {
                    combined = File.createTempFile("ultimate-", ".dosz", getFilesDir());
                    try (InputStream windows = new FileInputStream(content);
                         InputStream game = new FileInputStream(temp);
                         OutputStream out = new FileOutputStream(combined)) {
                        GameArchive.assemble(windows, game, out, true, false);
                    }
                    if (!combined.renameTo(content)) throw new IOException("Cannot install the game");
                } else if (!temp.renameTo(new File(getFilesDir(),"game.zip"))) {
                    throw new IOException("Cannot store game files");
                }
                runOnUiThread(() -> { if (!stopped) {
                    if (reuseRuntime) showEditions("Ultimate ISO imported. The installed Windows runtime was reused.");
                    else showSetup("Game files ready. Choose your Windows 3.1 runtime ZIP.");
                }});
            } catch (IOException | SecurityException e) {
                runOnUiThread(() -> { if (!stopped) {
                    showEditions("Ultimate import failed. " + e.getMessage());
                }});
            } finally {
                if (temp != null) temp.delete();
                if (combined != null) combined.delete();
            }
        }, "ultimate-import").start();
    }

    private void showSetup(String status) {
        if (!clockEdition() && !content.isFile() && !new File(getFilesDir(),"game.zip").isFile()) { pickUltimate(); return; }
        setupVisible = true;
        editionsVisible = false;
        LinearLayout setup = new LinearLayout(this);
        setup.setOrientation(LinearLayout.VERTICAL);
        setup.setGravity(Gravity.CENTER);
        setup.setPadding(dp(20), dp(10), dp(20), dp(10));
        setup.setBackground(MenuTheme.backdrop(this));
        TextView title = heading(getApplicationInfo().loadLabel(getPackageManager()).toString());
        setup.addView(title);
        TextView info = new TextView(this);
        info.setText(status == null ? "Import the Windows 3.1 runtime once to play offline." : status);
        info.setTextColor(MenuTheme.PARCHMENT);
        info.setGravity(Gravity.CENTER);
        info.setPadding(0, dp(8), 0, dp(12));
        setup.addView(info);
        if (!"Preparing the game…".equals(status)) {
            Button download = button("Download Windows 3.1 ZIP");
            download.setOnClickListener(v -> startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(RUNTIME_URL))));
            setup.addView(download, new LinearLayout.LayoutParams(dp(245), dp(50)));
            Button select = button("Import Windows ZIP");
            select.setOnClickListener(v -> {
                pickFromDownloads(IMPORT);
            });
            setup.addView(select, new LinearLayout.LayoutParams(dp(245), dp(50)));
            Button back = button("Back to main menu");
            back.setOnClickListener(v -> showHome());
            setup.addView(back, new LinearLayout.LayoutParams(dp(245), dp(50)));
        }
        setContentView(setup);
    }

    @Override protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (request == IMPORT_USD) {
            if (result == RESULT_OK && data != null && data.getData() != null) importUltimate(data.getData());
            return;
        }
        if (request == IMPORT_CLOCK) {
            if (result == RESULT_OK && data != null && data.getData() != null) importClock(data.getData());
            return;
        }
        if (request != IMPORT || result != RESULT_OK || data == null || data.getData() == null) return;
        Uri uri = data.getData();
        showSetup("Preparing the game…");
        new Thread(() -> {
            try {
                importRuntime(uri);
                runOnUiThread(() -> { if (!stopped) showHome(); });
            } catch (IOException | SecurityException e) {
                runOnUiThread(() -> {
                    if (!stopped) showSetup("Couldn’t import that ZIP. Select the downloaded win31_nonshell.zip.");
                });
            }
        }, "runtime-import").start();
    }

    private void importRuntime(Uri uri) throws IOException {
        File temp = File.createTempFile("runtime-", ".dosz", getFilesDir());
        try {
            boolean installedUltimate = !clockEdition() && content.isFile();
            try (InputStream windows = getContentResolver().openInputStream(uri);
                 InputStream game = installedUltimate ? new FileInputStream(content) : editionGameStream();
                 OutputStream output = new FileOutputStream(temp)) {
                if (windows == null) throw new IOException("Could not open runtime");
                if (clockEdition()) {
                    ByteArrayOutputStream combined = new ByteArrayOutputStream();
                    GameArchive.assemble(windows, game, combined);
                    try (InputStream installed = new ByteArrayInputStream(combined.toByteArray());
                         InputStream clockGame = editionGameStream()) {
                        EditionArchive.combineInstalled(installed,clockGame,output);
                    }
                } else GameArchive.assemble(windows, game, output, false, installedUltimate);
            }
            if (!temp.renameTo(content)) throw new IOException("Could not install runtime");
        } finally {
            temp.delete();
        }
    }

    private void showHome() {
        setupVisible = false;
        editionsVisible = false;
        gameAttached = false;
        menuOpen = false;
        settingsOpen = false;
        editorOpen = false;
        if (clockEdition()) {
            showClockHome(null);
            return;
        }
        FrameLayout home = new FrameLayout(this);
        home.setBackgroundColor(0xff0b0704);
        applySafeInsets(home);
        ClockHome clock=new ClockHome(this,content.isFile() && suspendSave.getBaseFile().isFile(),
            v -> launch(StartMode.PLAY), v -> launch(StartMode.CONTINUE),
            v -> openChallenge(ChallengeRun.EMB), v -> openChallenge(ChallengeRun.ENDLESS),
            v -> openChallenge(ChallengeRun.HARD), v -> openChallenge(ChallengeRun.MASTER),
            v -> showEditions(), v -> showSettings());
        home.addView(clock, new FrameLayout.LayoutParams(-1,-1));
        setContentView(home);
        clock.getChildAt(0).requestFocus();
    }

    private LinearLayout editionPanel(String title, String info) {
        LinearLayout panel = MenuTheme.screen(this, 520);
        panel.addView(heading(title));
        TextView description = new TextView(this);
        description.setText(info);
        description.setTextColor(MenuTheme.PARCHMENT);
        description.setTextSize(15);
        panel.addView(description);
        return panel;
    }

    private void showEditions() {
        showEditions("Manage games here any time. Each Windows edition has its own quick save and Continue slot.");
    }

    private void showEditions(String message) {
        editionsVisible = true;
        LinearLayout panel = editionPanel("Game editions", message);
        menuItem(panel, "Ultimate Spin Doctor · Play", v -> launch(StartMode.PLAY)).requestFocus();
        menuItem(panel, "Import Ultimate ISO", v -> pickUltimate());
        menuItem(panel, "ClockWerx · Play / import", v -> startActivity(new Intent(this, ClockWerxActivity.class)));
        menuItem(panel, "Import / replace Windows runtime for Ultimate", v -> {
            if (emulation != null) {
                Toast.makeText(this, "Close and reopen the app before replacing its runtime.", Toast.LENGTH_LONG).show();
            } else showSetup(null);
        });
        menuItem(panel, "Back", v -> showHome());
    }

    private void showClockHome(String message) {
        LinearLayout panel = editionPanel("ClockWerx",
            message == null ? "Windows edition. Use Mouse to select the original menus. "
                + "Import the ClockWerx USA CD ZIP or a ZIP of extracted game files. This release may ask a question from the original manual; use Keyboard to enter it." : message);
        menuItem(panel, content.isFile() ? "Play ClockWerx" : "Set up ClockWerx", v -> {
            if (content.isFile()) launch(StartMode.PLAY);
            else prepareClockFromInstalled();
        }).requestFocus();
        if (content.isFile() && suspendSave.getBaseFile().isFile())
            menuItem(panel, "Continue ClockWerx", v -> launch(StartMode.CONTINUE));
        menuItem(panel, "Import / replace ClockWerx ZIP", v -> {
            if (emulation != null) {
                Toast.makeText(this, "Return to the main menu and reopen ClockWerx before replacing its files.", Toast.LENGTH_LONG).show();
                return;
            }
            startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT)
                .addCategory(Intent.CATEGORY_OPENABLE).setType("*/*"), IMPORT_CLOCK);
        });
        menuItem(panel, "Settings", v -> showSettings());
        menuItem(panel, "Back to main menu", v -> finish());
    }

    private void importClock(Uri uri) {
        editionPanel("ClockWerx", "Importing ClockWerx… The CD version needs about 800 MB of temporary space.");
        new Thread(() -> {
            File temporary = null;
            try {
                temporary = File.createTempFile("clock-game-", ".zip", getFilesDir());
                try (InputStream source = getContentResolver().openInputStream(uri);
                     OutputStream out = new FileOutputStream(temporary)) {
                    if (source == null) throw new IOException("Could not open game ZIP");
                    EditionArchive.prepare(source,getCacheDir(),out);
                }
                if (!temporary.renameTo(new File(getFilesDir(),"game.zip"))) throw new IOException("Could not install game files");
                quickSave.delete();
                suspendSave.delete();
                if (content.exists() && !content.delete()) throw new IOException("Could not replace installed game");
                runOnUiThread(() -> { if (!stopped) prepareClockFromInstalled(); });
            } catch (IOException | SecurityException error) {
                runOnUiThread(() -> { if (!stopped) showClockHome("Couldn’t import ClockWerx. "
                    + "Use the Windows USA CD ZIP or extracted Windows game ZIP. Check free space and try again."); });
            } finally {
                if (temporary != null) temporary.delete();
            }
        }, "clock-import").start();
    }

    private void prepareClockFromInstalled() {
        try (InputStream probe = editionGameStream()) {
            // Check the game payload before asking for a runtime.
        } catch (IOException error) {
            showClockHome("Import the Windows ClockWerx ZIP first, then select Set up.");
            return;
        }
        File installed = new File(super.getFilesDir(),"SpinDoctor.dosz");
        if (!installed.isFile()) {
            showSetup(null);
            return;
        }
        editionPanel("ClockWerx", "Preparing ClockWerx with the installed Windows runtime…");
        new Thread(() -> {
            File temporary = null;
            try {
                temporary = File.createTempFile("clock-runtime-", ".dosz", getFilesDir());
                try (InputStream windows = new FileInputStream(installed);
                     InputStream game = editionGameStream();
                     OutputStream out = new FileOutputStream(temporary)) {
                    EditionArchive.combineInstalled(windows,game,out);
                }
                if (!temporary.renameTo(content)) throw new IOException("Could not install ClockWerx");
                runOnUiThread(() -> { if (!stopped) showHome(); });
            } catch (IOException error) {
                runOnUiThread(() -> { if (!stopped) showSetup("Import the Windows runtime to complete ClockWerx setup."); });
            } finally {
                if (temporary != null) temporary.delete();
            }
        }, "clock-setup").start();
    }

    private void openChallenge(int mode) {
        startActivity(new Intent(this, ChallengeActivity.class).putExtra("mode", mode)
            .putExtra("words", wordControls).putExtra("haptics", touchLayout.haptics)
            .putExtra("mirror", touchLayout.leftHanded).putExtra("opacity", touchLayout.opacity)
            .putExtra("size", touchLayout.size));
    }

    private TextView heading(String text) {
        TextView title = new TextView(this);
        title.setText(text);
        title.setTextSize(26);
        MenuTheme.heading(title);
        return title;
    }

    private void launch(StartMode mode) {
        if (gameAttached) return;
        if (!content.isFile()) {
            showSetup(null);
            return;
        }
        if (gameRoot == null) buildGame();
        loadingGame = true;
        actionPending = false;
        lastCoreProgress = SystemClock.elapsedRealtime();
        coreStage = "Starting";
        releaseControls();
        setMouse(clockEdition(), false);
        menu.setVisibility(View.GONE);
        menuOpen = false;
        showTouchControls(false);
        display.clear();
        startRequest.set(mode);
        gameAttached = true;
        setContentView(gameRoot);
        gameRoot.requestApplyInsets();
        display.requestFocus();
        if (emulation == null) {
            emulation = new Thread(() -> {
                synchronized (CORE_LOCK) {
                    if (!stopped) play();
                }
            }, "spin-doctor");
            emulation.start();
        }
    }

    private void buildGame() {
        gameRoot = new FrameLayout(this);
        gameRoot.setBackgroundColor(Color.BLACK);
        display = new Display();
        gameRoot.addView(display, new FrameLayout.LayoutParams(-1, -1));

        controls = new ControlOverlay(false);
        gameRoot.addView(controls, new FrameLayout.LayoutParams(-1, -1));

        mouseButton = overlayButton("Mouse", 0xc8203439);
        mouseButton.setOnClickListener(v -> toggleMouse());
        gameRoot.addView(mouseButton, corner(Gravity.TOP | Gravity.LEFT, 84, 44));

        Button menuButton = overlayButton("Menu", 0xc8203439);
        menuButton.setOnClickListener(v -> toggleMenu());
        gameRoot.addView(menuButton, corner(Gravity.TOP | Gravity.RIGHT, 84, 44));

        if (clockEdition()) {
            Button keyboardButton = overlayButton("Keyboard", 0xc8203439);
            keyboardButton.setOnClickListener(v -> enterEditionText());
            gameRoot.addView(keyboardButton, corner(Gravity.TOP | Gravity.CENTER_HORIZONTAL, 108, 44));
        }
        applySafeInsets(gameRoot);
        buildMenu();
    }

    private void enterEditionText() {
        android.widget.EditText input = new android.widget.EditText(this);
        input.setSingleLine(true);
        input.setHint("Enter text for the original game");
        input.setInputType(android.text.InputType.TYPE_CLASS_TEXT | android.text.InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        new android.app.AlertDialog.Builder(this).setTitle("ClockWerx keyboard")
            .setMessage("Enter a name or the answer requested by your original game manual. "
                + "Click the game's text field first. Sending replaces up to 80 existing characters.")
            .setView(input).setNegativeButton("Cancel", null)
            .setPositiveButton("Send", (dialog, which) -> {
                String text = input.getText().toString();
                if (!text.matches("[A-Za-z0-9 .'-]{0,80}")) {
                    Toast.makeText(this, "Use up to 80 letters, numbers, spaces, apostrophes, hyphens or periods.", Toast.LENGTH_LONG).show();
                    return;
                }
                for (int n = 0; n < 80; n++) pulse(8);
                for (char letter : text.toLowerCase(java.util.Locale.ROOT).toCharArray()) pulse(letter);
                pulse(13);
            }).show();
    }

    private void applySafeInsets(View root) {
        root.setOnApplyWindowInsetsListener((view, insets) -> {
            if (android.os.Build.VERSION.SDK_INT >= 28 && insets.getDisplayCutout() != null) {
                android.view.DisplayCutout cutout = insets.getDisplayCutout();
                view.setPadding(cutout.getSafeInsetLeft(), cutout.getSafeInsetTop(),
                    cutout.getSafeInsetRight(), cutout.getSafeInsetBottom());
            } else {
                view.setPadding(0, 0, 0, 0);
            }
            return insets;
        });
    }

    private Button overlayButton(String label, int color) {
        Button result = new Button(this);
        result.setAllCaps(false);
        result.setText(label);
        result.setTextColor(Color.WHITE);
        result.setTextSize(14);
        result.setTypeface(Typeface.DEFAULT, Typeface.BOLD);
        result.setPadding(dp(8), 0, dp(8), 0);
        result.setMinWidth(0);
        result.setMinimumWidth(0);
        result.setMinHeight(0);
        result.setMinimumHeight(0);
        styleOverlay(result, color);
        return result;
    }

    private void styleOverlay(Button button, int color) {
        GradientDrawable box = new GradientDrawable();
        box.setColor(color);
        box.setCornerRadius(dp(16));
        box.setStroke(dp(1), 0x6399c6b9);
        button.setBackground(new RippleDrawable(ColorStateList.valueOf(0x50b9e5d7), box, null));
    }

    private FrameLayout.LayoutParams corner(int gravity, int width, int height) {
        FrameLayout.LayoutParams params = new FrameLayout.LayoutParams(
            width < 0 ? width : dp(width), height < 0 ? height : dp(height), gravity);
        params.setMargins(dp(14), dp(12), dp(14), dp(14));
        return params;
    }

    private final class ControlOverlay extends FrameLayout {
        ControlOverlay(boolean editing) {
            super(MainActivity.this);
            setClipChildren(false);
            for (int i = 0; i < TouchLayout.COUNT; i++) {
                ActionButton control = new ActionButton(ACTION_LABELS[i], ACTION_CODES[i]);
                control.setFocusable(false);
                addView(control, new FrameLayout.LayoutParams(0, 0));
                if (editing) installDrag(control, i);
                else {
                    actionButtons.add(control);
                    installAction(control, ACTION_CODES[i]);
                }
            }
        }

        @Override protected void onMeasure(int widthSpec, int heightSpec) {
            int width = MeasureSpec.getSize(widthSpec), height = MeasureSpec.getSize(heightSpec);
            int size = Math.min(dp(touchLayout.size), Math.min(width, height));
            int exact = MeasureSpec.makeMeasureSpec(size, MeasureSpec.EXACTLY);
            for (int i = 0; i < getChildCount(); i++) getChildAt(i).measure(exact, exact);
            setMeasuredDimension(width, height);
        }

        @Override protected void onLayout(boolean changed, int left, int top, int right, int bottom) {
            int width = right - left, height = bottom - top;
            for (int i = 0; i < getChildCount(); i++) {
                View control = getChildAt(i);
                int size = control.getMeasuredWidth();
                int x = touchLayout.centerX(i, width, height, size, dp(14), fillScreen) - size / 2;
                int y = touchLayout.centerY(i, height, size, dp(14), dp(7), dp(62)) - size / 2;
                // Preserve the requested size for odd pixel diameters near a safe edge.
                x = Math.max(0, Math.min(width - size, x));
                y = Math.max(0, Math.min(height - size, y));
                control.layout(x, y, x + size, y + size);
                control.setAlpha(touchLayout.opacity / 100f);
            }
        }

        private void installDrag(ActionButton control, int index) {
            control.setOnTouchListener(new View.OnTouchListener() {
                private float downX, downY, startX, startY;

                @Override public boolean onTouch(View view, MotionEvent event) {
                    switch (event.getActionMasked()) {
                        case MotionEvent.ACTION_DOWN:
                            downX = event.getRawX();
                            downY = event.getRawY();
                            startX = view.getLeft() + view.getWidth() / 2f;
                            startY = view.getTop() + view.getHeight() / 2f;
                            view.setPressed(true);
                            return true;
                        case MotionEvent.ACTION_MOVE:
                            touchLayout.move(index, startX + event.getRawX() - downX,
                                startY + event.getRawY() - downY, getWidth(), getHeight());
                            requestLayout();
                            return true;
                        case MotionEvent.ACTION_UP:
                        case MotionEvent.ACTION_CANCEL:
                            view.setPressed(false);
                            saveTouchLayout();
                            return true;
                        default: return true;
                    }
                }
            });
        }
    }

    private void installAction(ActionButton control, int code) {
        control.setOnTouchListener((view, event) -> {
            switch (event.getActionMasked()) {
                case MotionEvent.ACTION_DOWN:
                    setHeld(code, code, true);
                    view.setPressed(true);
                    if (touchLayout.haptics) view.performHapticFeedback(HapticFeedbackConstants.VIRTUAL_KEY);
                    revealControls();
                    break;
                case MotionEvent.ACTION_UP:
                case MotionEvent.ACTION_CANCEL:
                    setHeld(code, code, false);
                    view.setPressed(false);
                    revealControls();
                    break;
                default: break;
            }
            return true;
        });
        control.setOnClickListener(v -> pulse(code));
    }

    private final class ActionButton extends Button {
        private final Paint icon = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Paint word = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Path path = new Path();
        private final String label;

        ActionButton(String label, int code) {
            super(MainActivity.this);
            this.label = label;
            setAllCaps(false);
            setGravity(Gravity.CENTER);
            setPadding(0, 0, 0, 0);
            setContentDescription(label);
            word.setColor(Color.WHITE);
            word.setTextAlign(Paint.Align.CENTER);
            word.setTypeface(Typeface.DEFAULT_BOLD);
            word.setShadowLayer(dp(2), 0, dp(1), 0xff182320);

            GradientDrawable circle = new GradientDrawable();
            circle.setShape(GradientDrawable.OVAL);
            circle.setColor(0x22000000);
            circle.setStroke(dp(2), 0xf5ffffff);
            setBackground(new RippleDrawable(ColorStateList.valueOf(0x55ffffff), circle, null));
            setElevation(dp(2));

            icon.setStyle(Paint.Style.STROKE);
            icon.setStrokeWidth(2f);
            icon.setStrokeCap(Paint.Cap.ROUND);
            icon.setStrokeJoin(Paint.Join.ROUND);
            icon.setColor(Color.WHITE);
            icon.setShadowLayer(1.15f, 0f, .45f, 0xff15211e);
            setLayerType(View.LAYER_TYPE_SOFTWARE, null);

            switch (code) {
                case SWING:
                    path.moveTo(5, 18);
                    path.lineTo(17, 6);
                    path.moveTo(11, 6);
                    path.lineTo(17, 6);
                    path.lineTo(17, 12);
                    path.addCircle(5, 18, 1.8f, Path.Direction.CW);
                    break;
                case BOUNCE:
                    path.moveTo(3, 6);
                    path.lineTo(12, 16);
                    path.lineTo(21, 6);
                    path.moveTo(16, 6);
                    path.lineTo(21, 6);
                    path.lineTo(21, 11);
                    path.moveTo(8, 20);
                    path.lineTo(16, 20);
                    break;
                case FLIP:
                    path.moveTo(4, 17);
                    path.lineTo(19, 17);
                    path.moveTo(15, 13);
                    path.lineTo(19, 17);
                    path.lineTo(15, 21);
                    path.moveTo(20, 7);
                    path.lineTo(5, 7);
                    path.moveTo(9, 3);
                    path.lineTo(5, 7);
                    path.lineTo(9, 11);
                    break;
                case REVERSE:
                    path.addArc(4, 4, 20, 20, -140, -285);
                    path.moveTo(3, 4);
                    path.lineTo(5.9f, 8.2f);
                    path.lineTo(10.5f, 6);
                    break;
                default: break;
            }
        }

        @Override protected void onDraw(Canvas canvas) {
            super.onDraw(canvas);
            if (wordControls) {
                drawLabel(canvas);
                return;
            }
            float size = dp(29);
            canvas.save();
            canvas.translate((getWidth() - size) / 2f, (getHeight() - size) / 2f);
            canvas.scale(size / 24f, size / 24f);
            canvas.drawPath(path, icon);
            canvas.restore();
        }

        private void drawLabel(Canvas canvas) {
            float maxWidth = getWidth() * .82f;
            word.setTextSize(dp(13));
            float labelWidth = word.measureText(label);
            if (labelWidth > maxWidth) word.setTextSize(word.getTextSize() * maxWidth / labelWidth);
            float baseline = (getHeight() - word.ascent() - word.descent()) / 2f;
            canvas.drawText(label, getWidth() / 2f, baseline, word);
        }
    }

    private void setHeld(long source, int code, boolean down) {
        if (down) {
            if (heldKeys.containsKey(source)) return;
            if (!heldKeys.containsValue(code)) keys.add(code);
            heldKeys.put(source, code);
        } else {
            Integer released = heldKeys.remove(source);
            if (released != null && !heldKeys.containsValue(released)) keys.add(-released);
        }
    }

    @Override public void onInputDeviceAdded(int deviceId) {}

    @Override public void onInputDeviceChanged(int deviceId) { onInputDeviceRemoved(deviceId); }

    @Override public void onInputDeviceRemoved(int deviceId) {
        long deviceMask = (1L << 62) | ((long)deviceId << 16);
        for (long source : new ArrayList<>(heldKeys.keySet())) {
            if ((source & ~65535L) == deviceMask) setHeld(source, 0, false);
        }
        padX = padY = menuStickDirection = 0;
        stickX = stickY = 0;
    }

    private void pulse(int code) {
        if (heldKeys.containsValue(code)) return;
        keys.add(code);
        keys.add(-code);
    }

    private void releaseControls() {
        for (int code : new HashSet<>(heldKeys.values())) keys.add(-code);
        heldKeys.clear();
        padX = padY = menuStickDirection = 0;
        stickX = stickY = 0;
        taps.set(0);
        directTap.set(null);
        pointerReset++;
        deltaX.set(0);
        deltaY.set(0);
    }

    private void revealControls() {
        if (!gameAttached || loadingGame || mouseMode || menuOpen || optionsVisible) return;
        showTouchControls(true);
        gameRoot.removeCallbacks(hideControls);
        gameRoot.postDelayed(hideControls, HIDE_DELAY_MS);
    }

    private boolean touchKeyHeld() {
        for (long id : heldKeys.keySet()) if (id > 0 && id <= FLIP) return true;
        return false;
    }

    private void showTouchControls(boolean show) {
        if (!show && !mouseMode && !menuOpen && touchKeyHeld()) {
            gameRoot.postDelayed(hideControls, HIDE_DELAY_MS);
            return;
        }
        if (controls == null) return;
        controls.animate().cancel();
        if (show) {
            controls.setVisibility(View.VISIBLE);
            controls.animate().alpha(1f).setDuration(130).start();
        } else {
            controls.animate().alpha(0f).setDuration(185)
                .withEndAction(() -> controls.setVisibility(View.INVISIBLE)).start();
        }
    }

    private void toggleMouse() {
        setMouse(!mouseMode, true);
    }

    private void setMouse(boolean enabled, boolean hint) {
        if (enabled == mouseMode) return;
        releaseControls();
        mouseMode = enabled;
        mouseButton.setText(mouseMode ? "Mouse on" : "Mouse");
        styleOverlay(mouseButton, mouseMode ? 0xff286358 : 0xc8203439);
        if (mouseMode) {
            showTouchControls(false);
            if (hint) Toast.makeText(this, "Tap to select or drag to move the pointer.", Toast.LENGTH_SHORT).show();
        } else {
            revealControls();
        }
    }

    private void loadTouchLayout() {
        SharedPreferences prefs = getPreferences(MODE_PRIVATE);
        touchLayout.size = (int) TouchLayout.clamp(prefs.getInt("controlSize", TouchLayout.DEFAULT_SIZE_DP),
            TouchLayout.MIN_SIZE_DP, TouchLayout.MAX_SIZE_DP);
        touchLayout.opacity = (int) TouchLayout.clamp(prefs.getInt("controlOpacity", 100), TouchLayout.MIN_OPACITY, 100);
        touchLayout.leftHanded = prefs.getBoolean("leftHanded", false);
        touchLayout.haptics = prefs.getBoolean("touchHaptics", false);
        for (int i = 0; i < TouchLayout.COUNT; i++)
            touchLayout.setPosition(i, prefs.getFloat("buttonX" + i, -1), prefs.getFloat("buttonY" + i, -1));
    }

    private void saveTouchLayout() {
        SharedPreferences.Editor edit = getPreferences(MODE_PRIVATE).edit()
            .putInt("controlSize", touchLayout.size)
            .putInt("controlOpacity", touchLayout.opacity)
            .putBoolean("leftHanded", touchLayout.leftHanded)
            .putBoolean("touchHaptics", touchLayout.haptics);
        for (int i = 0; i < TouchLayout.COUNT; i++)
            edit.putFloat("buttonX" + i, touchLayout.storedX(i)).putFloat("buttonY" + i, touchLayout.storedY(i));
        edit.apply();
        if (controls != null) controls.requestLayout();
    }

    private String displayLabel() { return fillScreen ? "Display · Fill" : "Display · Original (4:3)"; }
    private String wordLabel() { return wordControls ? "Touch buttons · Words" : "Touch buttons · Icons"; }

    private void toggleDisplay(Button button) {
        fillScreen = !fillScreen;
        getPreferences(MODE_PRIVATE).edit().putBoolean("fillScreen", fillScreen).apply();
        button.setText(displayLabel());
        if (displayModeButton != null) displayModeButton.setText(displayLabel());
        if (display != null) display.invalidate();
        if (controls != null) controls.requestLayout();
    }

    private void toggleWords(Button button) {
        wordControls = !wordControls;
        getPreferences(MODE_PRIVATE).edit().putBoolean("wordControls", wordControls).apply();
        button.setText(wordLabel());
        if (wordModeButton != null) wordModeButton.setText(wordLabel());
        if (mouseMode) setMouse(false, false);
        for (ActionButton control : actionButtons) control.invalidate();
    }

    private void showSettings() {
        if (actionPending) return;
        settingsOpen = true;
        editorOpen = false;
        LinearLayout panel = MenuTheme.screen(this, 440);
        panel.addView(heading("Settings"));
        Button back = menuItem(panel, "Back", v -> closeSettings());
        menuItem(panel, "Edit button positions", v -> showControlEditor());
        addSlider(panel, "Button size", TouchLayout.MIN_SIZE_DP, TouchLayout.MAX_SIZE_DP, touchLayout.size, " dp", true);
        addSlider(panel, "Button opacity", TouchLayout.MIN_OPACITY, 100, touchLayout.opacity, "%", false);
        menuItem(panel, handednessLabel(), v -> {
            touchLayout.leftHanded = !touchLayout.leftHanded;
            saveTouchLayout();
            ((Button)v).setText(handednessLabel());
        });
        menuItem(panel, touchLayout.haptics ? "Haptics · On" : "Haptics · Off", v -> {
            touchLayout.haptics = !touchLayout.haptics;
            saveTouchLayout();
            ((Button)v).setText(touchLayout.haptics ? "Haptics · On" : "Haptics · Off");
            if (touchLayout.haptics) v.performHapticFeedback(HapticFeedbackConstants.VIRTUAL_KEY);
        });
        menuItem(panel, wordLabel(), v -> toggleWords((Button)v));
        menuItem(panel, displayLabel(), v -> toggleDisplay((Button)v));
        back.requestFocus();
    }

    private String handednessLabel() {
        return touchLayout.leftHanded ? "Layout · Left-handed" : "Layout · Right-handed";
    }

    private void addSlider(LinearLayout panel, String name, int min, int max, int value, String unit, boolean size) {
        TextView caption = new TextView(this);
        caption.setTextColor(MenuTheme.PARCHMENT);
        caption.setText(name + "  " + value + unit);
        caption.setPadding(0, dp(8), 0, 0);
        panel.addView(caption);
        SeekBar slider = new SeekBar(this);
        slider.setMax(max - min);
        slider.setProgress(value - min);
        slider.setContentDescription(name);
        panel.addView(slider);
        slider.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            @Override public void onProgressChanged(SeekBar bar, int progress, boolean fromUser) {
                int next = min + progress;
                caption.setText(name + "  " + next + unit);
                if (size) touchLayout.size = next;
                else touchLayout.opacity = next;
                saveTouchLayout();
            }
            @Override public void onStartTrackingTouch(SeekBar bar) {}
            @Override public void onStopTrackingTouch(SeekBar bar) {}
        });
    }

    private void showControlEditor() {
        editorOpen = true;
        FrameLayout editor = new FrameLayout(this);
        editor.setBackground(MenuTheme.backdrop(this));
        applySafeInsets(editor);
        editor.addView(new View(this) {
            private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
            @Override protected void onDraw(Canvas canvas) {
                TouchLayout.Frame frame = TouchLayout.Frame.fit(getWidth(), getHeight(), fillScreen);
                paint.setColor(0xff24160d);
                canvas.drawRect(frame.left, frame.top, frame.left + frame.width, frame.top + frame.height, paint);
            }
        }, new FrameLayout.LayoutParams(-1, -1));
        ControlOverlay preview = new ControlOverlay(true);
        editor.addView(preview, new FrameLayout.LayoutParams(-1, -1));

        TextView hint = new TextView(this);
        hint.setText("Drag the buttons to move them");
        hint.setGravity(Gravity.CENTER);
        hint.setTextColor(MenuTheme.PARCHMENT);
        hint.setTextSize(14);
        editor.addView(hint, corner(Gravity.TOP | Gravity.CENTER_HORIZONTAL, -2, 44));

        Button reset = button("Reset positions");
        reset.setOnClickListener(v -> {
            touchLayout.resetPositions();
            saveTouchLayout();
            preview.requestLayout();
        });
        editor.addView(reset, corner(Gravity.TOP | Gravity.LEFT, 125, 44));

        Button done = button("Done");
        done.setOnClickListener(v -> showSettings());
        editor.addView(done, corner(Gravity.TOP | Gravity.RIGHT, 80, 44));
        setContentView(editor);
        done.requestFocus();
    }

    private void closeSettings() {
        editorOpen = false;
        settingsOpen = false;
        if (gameAttached) {
            setContentView(gameRoot);
            gameRoot.requestApplyInsets();
            controls.requestLayout();
            resumeButton.requestFocus();
        } else {
            showHome();
        }
    }

    private void buildMenu() {
        menu = new FrameLayout(this);
        menu.setBackground(MenuTheme.backdrop(this));
        menu.setClickable(true);
        menu.setVisibility(View.GONE);
        ScrollView scroll = new ScrollView(this);
        scroll.setFillViewport(true);
        LinearLayout panel = new LinearLayout(this);
        panel.setOrientation(LinearLayout.VERTICAL);
        panel.setGravity(Gravity.CENTER_VERTICAL);
        panel.setPadding(dp(20), dp(10), dp(20), dp(10));
        scroll.addView(panel, new ScrollView.LayoutParams(-1, -2));
        menu.addView(scroll, new FrameLayout.LayoutParams(dp(338), -1, Gravity.CENTER));

        panel.addView(heading("Paused"));

        menuStatus = new TextView(this);
        menuStatus.setTextColor(MenuTheme.PARCHMENT);
        menuStatus.setTextSize(13);
        menuStatus.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_POLITE);
        panel.addView(menuStatus);

        resumeButton = menuItem(panel, "Resume", v -> toggleMenu());
        menuItem(panel, "Recovery", v -> showRecovery());
        menuItem(panel, "Quick save", v -> queueAction(Action.SAVE));
        loadButton = menuItem(panel, "Load quick save", v -> queueAction(Action.LOAD));
        menuItem(panel, "Return to game menu", v -> queueAction(Action.MAIN_MENU));
        menuItem(panel, "Home", v -> queueAction(Action.HOME));
        menuItem(panel, "Settings", v -> showSettings());
        displayModeButton = menuItem(panel, displayLabel(), v -> toggleDisplay((Button)v));
        wordModeButton = menuItem(panel, wordLabel(), v -> toggleWords((Button)v));
        gameRoot.addView(menu, new FrameLayout.LayoutParams(-1, -1));
    }

    private Button menuItem(LinearLayout panel, String name, View.OnClickListener listener) {
        Button item = button(name);
        item.setOnClickListener(listener);
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(-1, -2);
        params.topMargin = dp(5);
        panel.addView(item, params);
        return item;
    }

    private void showRecovery() {
        if (!gameAttached) return;
        long idle = Math.max(0, SystemClock.elapsedRealtime() - lastCoreProgress);
        String report = "Spin Doctor Android 2.4.12\n"
            + (clockEdition() ? "ClockWerx" : "Ultimate Spin Doctor")
            + "\nEmulator: " + coreStage + "\nTime since progress: " + idle + " ms"
            + "\nOptions detected: " + optionsVisible + "\nMouse enabled: " + mouseMode
            + "\nAndroid API: " + android.os.Build.VERSION.SDK_INT;
        String[] options = {"Send Enter to game", "Send Esc to game", "Copy diagnostics", "Close frozen session"};
        new android.app.AlertDialog.Builder(this).setTitle("Recovery").setItems(options, (dialog, choice) -> {
            if (choice == 0 || choice == 1) {
                if (menuOpen) toggleMenu();
                pulse(choice == 0 ? 13 : 27);
            } else if (choice == 2) {
                getSystemService(android.content.ClipboardManager.class).setPrimaryClip(
                    android.content.ClipData.newPlainText("Spin Doctor diagnostics", report));
                Toast.makeText(this, "Diagnostics copied.", Toast.LENGTH_SHORT).show();
            } else {
                new android.app.AlertDialog.Builder(this).setTitle("Close this session?")
                    .setMessage("Reopen Spin Doctor and choose Play to start fresh. Existing saves and imports are kept. Progress since the last save can be lost.")
                    .setNegativeButton("Cancel", null).setPositiveButton("Close session", (d, w) -> {
                        suspendRequested.set(false);
                        if (clockEdition()) finish();
                        else finishAndRemoveTask();
                        android.os.Process.killProcess(android.os.Process.myPid());
                    }).show();
            }
        }).setNegativeButton("Back", null).show();
    }

    private void toggleMenu() {
        if (!menuOpen && (actionPending || loadingGame)) {
            showRecovery();
            return;
        }
        releaseControls();
        menuOpen = !menuOpen;
        if (menuOpen) {
            menuStatus.setText("Start: menu   Select: mouse\nA: Swing   B: Bounce   X: Flip   Y: Reverse");
            loadButton.setEnabled(quickSave.getBaseFile().isFile());
            menu.setVisibility(View.VISIBLE);
            resumeButton.requestFocus();
            showTouchControls(false);
        } else {
            menu.setVisibility(View.GONE);
            display.requestFocus();
            revealControls();
            immerse();
        }
    }

    private void queueAction(Action action) {
        if (actionPending || loadingGame) return;
        actionPending = true;
        menuStatus.setText(action == Action.SAVE ? "Saving…" : "Working…");
        actions.add(action);
    }

    private void doAction(Action action) {
        String feedback;
        switch (action) {
            case SAVE:
                feedback = writeSnapshot(quickSave) ? "Quick save written." : "Couldn’t write the quick save.";
                break;
            case LOAD:
                boolean loaded = readSnapshot(quickSave);
                if (loaded) session.restored(SystemClock.elapsedRealtime());
                feedback = loaded ? null : "Couldn’t load the quick save.";
                break;
            case MAIN_MENU:
                resetCore();
                session.reset();
                openOptionsFrames = 900;
                feedback = null;
                break;
            case HOME:
                feedback = !session.active() || writeSnapshot(suspendSave)
                    ? null : "Couldn’t save Continue. You can resume or try again.";
                break;
            default: return;
        }
        runOnUiThread(() -> {
            actionPending = false;
            if (stopped || !menuOpen) return;
            if (action == Action.HOME && feedback == null) {
                showHome();
            } else if (feedback == null) {
                setMouse(false, false);
                toggleMenu();
            } else {
                menuStatus.setText(feedback);
                loadButton.setEnabled(quickSave.getBaseFile().isFile());
            }
        });
    }

    private void clearGuestButtons() {
        for (int code : ACTION_CODES) key(code, false);
        if (releaseEnter) {
            key(13, false);
            releaseEnter = false;
        }
    }

    private boolean writeSnapshot(AtomicFile slot) {
        if (slot == suspendSave && !clockEdition() && onOptionsScreen()) return false;
        byte[] state = saveCore();
        if (state == null) return false;
        FileOutputStream stream = null;
        try {
            stream = slot.startWrite();
            stream.write(state);
            slot.finishWrite(stream);
            return true;
        } catch (IOException e) {
            if (stream != null) slot.failWrite(stream);
            return false;
        }
    }

    private boolean readSnapshot(AtomicFile slot) {
        try (FileInputStream stream = slot.openRead()) {
            long size = stream.getChannel().size();
            if (size <= 0 || size > MAX_STATE_SIZE) return false;
            byte[] state = new byte[(int) size];
            new DataInputStream(stream).readFully(state);
            if (!loadCore(state)) return false;
            clearGuestButtons();
            return true;
        } catch (IOException e) {
            return false;
        }
    }

    private static boolean fromController(KeyEvent event) {
        return event.isFromSource(InputDevice.SOURCE_GAMEPAD)
            || event.isFromSource(InputDevice.SOURCE_JOYSTICK)
            || event.isFromSource(InputDevice.SOURCE_DPAD);
    }

    @Override public boolean dispatchKeyEvent(KeyEvent event) {
        int guestCode = 0;
        if (gameAttached && !menuOpen && !settingsOpen) {
            if (event.getKeyCode() == KeyEvent.KEYCODE_ENTER || event.getKeyCode() == KeyEvent.KEYCODE_NUMPAD_ENTER)
                guestCode = 13;
            else if (event.getKeyCode() == KeyEvent.KEYCODE_ESCAPE) guestCode = 27;
        }
        if (guestCode != 0) {
            if (event.getAction() == KeyEvent.ACTION_DOWN && event.getRepeatCount() == 0) pulse(guestCode);
            return true;
        }
        if (!fromController(event)) return super.dispatchKeyEvent(event);
        boolean down = event.getAction() == KeyEvent.ACTION_DOWN;
        int code = event.getKeyCode();
        if (!gameAttached || settingsOpen) {
            if (code == KeyEvent.KEYCODE_BUTTON_A && getCurrentFocus() instanceof Button) {
                if (down && event.getRepeatCount() == 0) getCurrentFocus().performClick();
                return true;
            }
            if (down && event.getRepeatCount() == 0 && settingsOpen && code == KeyEvent.KEYCODE_BUTTON_B) {
                onBackPressed();
                return true;
            }
            return super.dispatchKeyEvent(event);
        }
        if (loadingGame) return true;
        if (code == KeyEvent.KEYCODE_BUTTON_START || (menuOpen && code == KeyEvent.KEYCODE_BUTTON_B)) {
            if (down && event.getRepeatCount() == 0) toggleMenu();
            return true;
        }
        if (menuOpen) {
            if (code == KeyEvent.KEYCODE_BUTTON_A) {
                if (down && event.getRepeatCount() == 0 && getCurrentFocus() instanceof Button) {
                    getCurrentFocus().performClick();
                }
                return true;
            }
            return super.dispatchKeyEvent(event);
        }
        if (code == KeyEvent.KEYCODE_BUTTON_SELECT) {
            if (down && event.getRepeatCount() == 0) toggleMouse();
            return true;
        }
        if (mouseMode) {
            switch (code) {
                case KeyEvent.KEYCODE_BUTTON_A:
                    if (down && event.getRepeatCount() == 0) taps.incrementAndGet();
                    return true;
                case KeyEvent.KEYCODE_DPAD_LEFT: if (down || padX == -1) padX = down ? -1 : 0; break;
                case KeyEvent.KEYCODE_DPAD_RIGHT: if (down || padX == 1) padX = down ? 1 : 0; break;
                case KeyEvent.KEYCODE_DPAD_UP: if (down || padY == -1) padY = down ? -1 : 0; break;
                case KeyEvent.KEYCODE_DPAD_DOWN: if (down || padY == 1) padY = down ? 1 : 0; break;
                default: return super.dispatchKeyEvent(event);
            }
            return true;
        }
        int mapped;
        switch (code) {
            case KeyEvent.KEYCODE_BUTTON_A:
                if (!optionsVisible) { mapped = SWING; break; }
                if (down && event.getRepeatCount() == 0) pulse(13);
                return true;
            case KeyEvent.KEYCODE_BUTTON_B: mapped = BOUNCE; break;
            case KeyEvent.KEYCODE_BUTTON_X: mapped = FLIP; break;
            case KeyEvent.KEYCODE_BUTTON_Y: mapped = REVERSE; break;
            default: return super.dispatchKeyEvent(event);
        }
        long source = (1L << 62) | ((long)event.getDeviceId() << 16) | code;
        setHeld(source, mapped, down);
        if (down) {
            gameRoot.removeCallbacks(hideControls);
            showTouchControls(false);
        }
        return true;
    }

    @Override public boolean onGenericMotionEvent(MotionEvent event) {
        if (!event.isFromSource(InputDevice.SOURCE_JOYSTICK) || event.getActionMasked() != MotionEvent.ACTION_MOVE)
            return super.onGenericMotionEvent(event);
        if (gameAttached && !loadingGame && !settingsOpen) {
            int hatY = Math.round(event.getAxisValue(MotionEvent.AXIS_HAT_Y));
            float vertical = hatY != 0 ? hatY : axis(event, MotionEvent.AXIS_Y);
            if (menuOpen) {
                int direction = Math.abs(vertical) > .6f ? (vertical < 0 ? -1 : 1) : 0;
                if (direction != 0 && direction != menuStickDirection && getCurrentFocus() != null) {
                    View next = getCurrentFocus().focusSearch(direction < 0 ? View.FOCUS_UP : View.FOCUS_DOWN);
                    if (next != null && next.getParent() == resumeButton.getParent()) next.requestFocus();
                }
                menuStickDirection = direction;
                return true;
            }
            if (mouseMode) {
                int hatX = Math.round(event.getAxisValue(MotionEvent.AXIS_HAT_X));
                stickX = hatX != 0 ? hatX : axis(event, MotionEvent.AXIS_X);
                stickY = vertical;
                return true;
            }
        }
        return super.onGenericMotionEvent(event);
    }

    private float axis(MotionEvent event, int axis) {
        float value = event.getAxisValue(axis);
        InputDevice device = event.getDevice();
        InputDevice.MotionRange range = device == null ? null : device.getMotionRange(axis, event.getSource());
        return Math.abs(value) < Math.max(.18f, range == null ? 0f : range.getFlat()) ? 0f : value;
    }

    private void play() {
        if (!openCore(getFilesDir().getAbsolutePath())) {
            runOnUiThread(() -> {
                if (stopped) return;
                emulation = null;
                gameAttached = false;
                loadingGame = false;
                showSetup("Emulator startup failed. Import the Windows ZIP again to retry.");
            });
            return;
        }
        AudioTrack sound = null;
        try {
            int min = AudioTrack.getMinBufferSize(SAMPLE_RATE, AudioFormat.CHANNEL_OUT_STEREO, AudioFormat.ENCODING_PCM_16BIT);
            if (min > 0) {
                sound = new AudioTrack.Builder()
                    .setAudioAttributes(new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_GAME).build())
                    .setAudioFormat(new AudioFormat.Builder().setSampleRate(SAMPLE_RATE)
                        .setEncoding(AudioFormat.ENCODING_PCM_16BIT).setChannelMask(AudioFormat.CHANNEL_OUT_STEREO).build())
                    .setBufferSizeInBytes(Math.max(min * 2, 8192)).build();
                sound.play();
            }
        } catch (RuntimeException e) {
            if (sound != null) sound.release();
            sound = null;
        }
        short[] audio = new short[8192];
        AudioBuffer pendingAudio = new AudioBuffer(SAMPLE_RATE / 5 * 2);
        long deadline = System.nanoTime();
        boolean pressed = false;
        ScreenTap target = null;
        int attempts = 0, lastX = 320, lastY = 240;
        int seenReset = pointerReset;
        Set<Integer> frameKeys = new HashSet<>();
        StartMode pendingBoot = null;
        int bootFramesLeft = 0;
        boolean started = false;
        boolean sentBootEnter = false;
        try {
            while (!stopped || suspendRequested.get()) {
                lastCoreProgress = SystemClock.elapsedRealtime();
                if (suspendRequested.getAndSet(false) && session.active()) {
                    keys.clear();
                    clearGuestButtons();
                    runFrame(0, 0, false);
                    pressed = false;
                    if (!clockEdition() && onOptionsScreen()) session.reset();
                    else {
                        coreStage = "Saving Continue";
                        boolean saved = writeSnapshot(suspendSave);
                        session.checkpointAttempted(SystemClock.elapsedRealtime(), saved);
                    }
                }
                if (stopped) break;

                StartMode requestedStart = startRequest.getAndSet(null);
                if (requestedStart != null) {
                    coreStage = "Booting";
                    if (started) resetCore();
                    started = true;
                    pendingBoot = requestedStart;
                    bootFramesLeft = 900;
                    sentBootEnter = false;
                    openOptionsFrames = 0;
                    releaseEnter = false;
                    titleVisible = optionsVisible = false;
                    session.reset();
                    pressed = false;
                    target = null;
                }
                if (paused || !gameAttached) {
                    pendingAudio.clear();
                    SystemClock.sleep(25);
                    deadline = System.nanoTime();
                    continue;
                }
                if (menuOpen) {
                    pendingAudio.clear();
                    if (!keys.isEmpty()) {
                        for (Integer event; (event = keys.poll()) != null; ) key(Math.abs(event), event > 0);
                        runFrame(0, 0, false);
                        pressed = false;
                    }
                    Action action = actions.poll();
                    if (action != null) {
                        coreStage = action.name();
                        doAction(action);
                    }
                    else SystemClock.sleep(22);
                    deadline = System.nanoTime();
                    continue;
                }
                frameKeys.clear();
                for (Integer event; (event = keys.peek()) != null && frameKeys.add(Math.abs(event)); ) {
                    keys.remove();
                    key(Math.abs(event), event > 0);
                }
                pressed = !pressed && taps.getAndUpdate(n -> Math.max(0, n - 1)) > 0;
                int dx = deltaX.getAndSet(0) + Math.round((padX != 0 ? padX : stickX) * 7);
                int dy = deltaY.getAndSet(0) + Math.round((padY != 0 ? padY : stickY) * 7);
                if (seenReset != pointerReset) {
                    seenReset = pointerReset;
                    target = null;
                }
                ScreenTap requested = directTap.getAndSet(null);
                if (requested != null) {
                    attempts = 80;
                    target = requested;
                }
                if (target != null) {
                    int cursor = menuPointer(lastX, lastY);
                    if (cursor >= 0) {
                        lastX = cursor >>> 16;
                        lastY = cursor & 0xffff;
                        int diffX = target.x - lastX, diffY = target.y - lastY;
                        if (Math.abs(diffX) <= 1 && Math.abs(diffY) <= 1) {
                            if (!pressed) {
                                pressed = true;
                                target = null;
                            } else {
                                taps.incrementAndGet();
                                target = null;
                            }
                        } else {
                            dx = pointerStep(diffX);
                            dy = pointerStep(diffY);
                        }
                    }
                    if (--attempts == 0 && target != null) {
                        target = null;
                        runOnUiThread(() -> {
                            if (!stopped && gameAttached && !menuOpen)
                                Toast.makeText(this, "Tap again or use Mouse to move the pointer.", Toast.LENGTH_SHORT).show();
                        });
                    }
                }
                coreStage = loadingGame ? "Booting" : "Running";
                long frame = runFrame(dx, dy, pressed);
                lastCoreProgress = SystemClock.elapsedRealtime();
                if (releaseEnter) {
                    key(13, false);
                    releaseEnter = false;
                }
                titleVisible = !clockEdition() && onTitleScreen();
                boolean isOptions = !clockEdition() && onOptionsScreen();
                int width = (int)(frame >> 16) & 65535;
                int height = (int) frame & 65535;
                long now = SystemClock.elapsedRealtime();
                if (clockEdition() && pendingBoot != null && width > 0 && height > 0) {
                    if (pendingBoot == StartMode.CONTINUE && !readSnapshot(suspendSave)) {
                        resetCore();
                        runOnUiThread(() -> Toast.makeText(this, "Couldn’t restore ClockWerx. Booting normally.", Toast.LENGTH_LONG).show());
                    }
                    pendingBoot = null;
                    loadingGame = false;
                    session.restored(now);
                }
                if (pendingBoot != null) {
                    if (pendingBoot == StartMode.CONTINUE && (titleVisible || isOptions || --bootFramesLeft == 0)) {
                        boolean restored = (titleVisible || isOptions) && readSnapshot(suspendSave);
                        pendingBoot = null;
                        loadingGame = false;
                        if (restored) {
                            session.restored(now);
                            continue;
                        }
                        resetCore();
                        openOptionsFrames = 900;
                        runOnUiThread(() -> {
                            if (!stopped) Toast.makeText(this, "Couldn’t resume the last session.", Toast.LENGTH_LONG).show();
                        });
                        continue;
                    }
                    if (pendingBoot == StartMode.PLAY) {
                        if (titleVisible && !sentBootEnter) {
                            key(13, true);
                            releaseEnter = true;
                            sentBootEnter = true;
                        }
                        if (isOptions || --bootFramesLeft == 0) {
                            pendingBoot = null;
                            loadingGame = false;
                            session.observe(titleVisible, isOptions, width == 640 && height == 480, now);
                        }
                    }
                } else {
                    session.observe(titleVisible, isOptions, width == 640 && height == 480, now);
                    if (!pressed && keys.isEmpty() && session.checkpointDue(now)) {
                        coreStage = "Saving Continue";
                        boolean saved = writeSnapshot(suspendSave);
                        session.checkpointAttempted(now, saved);
                    }
                }
                if (isOptions != optionsVisible) {
                    optionsVisible = isOptions;
                    runOnUiThread(() -> {
                        if (stopped) return;
                        if (optionsVisible) showTouchControls(false);
                        else revealControls();
                    });
                }
                if (openOptionsFrames > 0) {
                    openOptionsFrames--;
                    if (titleVisible) {
                        key(13, true);
                        releaseEnter = true;
                        openOptionsFrames = 0;
                    }
                }
                if (width > 0 && height > 0) display.present(width, height);
                if (sound != null) {
                    int count = copyAudio(audio);
                    pendingAudio.append(audio, count);
                    AudioTrack track = sound;
                    if (pendingAudio.drain((buffer, offset, length) ->
                        track.write(buffer, offset, length, AudioTrack.WRITE_NON_BLOCKING)) < 0) {
                        sound.release();
                        sound = null;
                    }
                }
                deadline += 1_000_000_000_000L / (frame >>> 32);
                long remaining = deadline - System.nanoTime();
                if (remaining > 0) SystemClock.sleep(remaining / 1_000_000L);
                else if (remaining < -50_000_000L) deadline = System.nanoTime();
            }
        } finally {
            if (sound != null) sound.release();
            closeCore();
        }
    }

    private class Display extends View {
        private final Rect destination = new Rect();
        private final Paint paint = new Paint();
        private final Paint gutter = new Paint();
        private Bitmap bitmap;
        private int touch = -1;
        private float lastX, lastY, moved, carryX, carryY;
        private long started;

        Display() {
            super(MainActivity.this);
            paint.setColor(Color.WHITE);
            paint.setTextSize(dp(15));
            paint.setFilterBitmap(false);
            setFocusable(true);
            setFocusableInTouchMode(true);
            setContentDescription("Game screen. Tap an option to select it. Tap during play to show controls.");
        }

        synchronized void clear() {
            bitmap = null;
            destination.setEmpty();
            invalidate();
        }

        synchronized void present(int width, int height) {
            if (bitmap == null || bitmap.getWidth() != width || bitmap.getHeight() != height)
                bitmap = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888);
            copyVideo(bitmap);
            postInvalidateOnAnimation();
        }

        @Override protected void onSizeChanged(int width, int height, int oldWidth, int oldHeight) {
            super.onSizeChanged(width, height, oldWidth, oldHeight);
            if (width > 0) gutter.setShader(new LinearGradient(0, 0, width, 0,
                new int[]{0xff112127, 0xff23393e, 0xff23393e, 0xff112127},
                new float[]{0f, .24f, .76f, 1f}, Shader.TileMode.CLAMP));
        }

        @Override protected synchronized void onDraw(Canvas canvas) {
            canvas.drawRect(0, 0, getWidth(), getHeight(), gutter);
            if (bitmap == null) {
                canvas.drawText("Starting…", dp(12), dp(24), paint);
                return;
            }
            TouchLayout.Frame frame = TouchLayout.Frame.fit(getWidth(), getHeight(), fillScreen);
            destination.set(frame.left, frame.top, frame.left + frame.width, frame.top + frame.height);
            canvas.drawBitmap(bitmap, null, destination, paint);
        }

        @Override public synchronized boolean onTouchEvent(MotionEvent event) {
            if (loadingGame) return true;
            int action = event.getActionMasked();
            int index = event.getActionIndex();
            if (!mouseMode && !optionsVisible && touch < 0) {
                if (action == MotionEvent.ACTION_DOWN) {
                    if (titleVisible) pulse(13);
                    else revealControls();
                }
                return true;
            }
            if (action == MotionEvent.ACTION_DOWN) {
                touch = event.getPointerId(index);
                carryX = carryY = 0f;
                lastX = event.getX(index);
                lastY = event.getY(index);
                started = event.getEventTime();
                moved = 0;
            } else if (action == MotionEvent.ACTION_MOVE && (index = event.findPointerIndex(touch)) >= 0) {
                float x = event.getX(index), y = event.getY(index);
                float dx = x - lastX, dy = y - lastY;
                moved += Math.abs(dx) + Math.abs(dy);
                carryX += dx * 640f / Math.max(1, destination.width());
                carryY += dy * 480f / Math.max(1, destination.height());
                int mx = Math.round(carryX), my = Math.round(carryY);
                carryX -= mx;
                carryY -= my;
                deltaX.addAndGet(mx);
                deltaY.addAndGet(my);
                lastX = x;
                lastY = y;
            } else if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_POINTER_UP) {
                if (event.getPointerId(index) == touch) {
                    if (moved < dp(10)) {
                        float x = event.getX(index), y = event.getY(index);
                        if (event.getEventTime() - started >= 500 && mouseMode) {
                            performClick();
                        } else if (destination.contains((int)x, (int)y) && bitmap != null) {
                            int px = Math.round((x - destination.left) * (bitmap.getWidth() - 1) / destination.width());
                            int py = Math.round((y - destination.top) * (bitmap.getHeight() - 1) / destination.height());
                            directTap.set(new ScreenTap(px, py));
                        }
                    }
                    touch = -1;
                }
            } else if (action == MotionEvent.ACTION_CANCEL) {
                touch = -1;
            }
            return true;
        }

        @Override public boolean performClick() {
            super.performClick();
            taps.incrementAndGet();
            return true;
        }
    }
}
