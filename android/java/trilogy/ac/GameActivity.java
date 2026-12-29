package trilogy.ac;

import android.content.Intent;
import android.os.Bundle;
import android.media.AudioAttributes;
import android.os.Process;
import android.os.VibrationEffect;
import android.os.Vibrator;
import android.view.Display;
import android.view.KeyEvent;
import android.view.WindowManager;

import org.libsdl.app.SDLActivity;

/** The game: SDL's activity, which runs main() of src/main.c. src/runtime/platform.c calls leave() and restart(). */
public class GameActivity extends SDLActivity {
    @Override
    protected String[] getArguments() {
        java.io.File games = Folders.games(this);
        String home = Folders.home(this).getPath();
        return games == null ? new String[] { "--home", home } : new String[] { "--home", home, "--games", games.getPath() };
    }

    private SecondScreen second;

    @Override
    protected void onCreate(Bundle state) {
        second = new SecondScreen(this);
        super.onCreate(state);
        /* the screen's fastest mode: Android keeps games at 60 Hz unless asked */
        Display display = getWindowManager().getDefaultDisplay();
        Display.Mode now = display.getMode(), best = now;
        for (Display.Mode m : display.getSupportedModes()) {
            if (m.getPhysicalWidth() == now.getPhysicalWidth() && m.getPhysicalHeight() == now.getPhysicalHeight()
                    && m.getRefreshRate() > best.getRefreshRate()) best = m;
        }
        WindowManager.LayoutParams p = getWindow().getAttributes();
        p.preferredDisplayModeId = best.getModeId();
        getWindow().setAttributes(p);
    }

    @Override protected void onStart() { super.onStart(); second.visible(true); }
    @Override protected void onStop() { second.visible(false); super.onStop(); }
    @Override protected void onDestroy() { second.close(); super.onDestroy(); }

    /* the second screen: src/runtime/platform.c calls these from the game's thread */
    public void panelOn() { wantPanel(true); }
    public void panelOff() { wantPanel(false); }
    public void panel(int[] values, String weapons) { second.set(values, weapons); }
    public void panelMap(short[] pieces) { second.setMap(pieces); }
    private void wantPanel(final boolean on) {
        runOnUiThread(new Runnable() {
            @Override public void run() { second.want(on); }
        });
    }

    /** Back opens and closes the settings (host.c, menu.cpp). On handhelds it belongs to the built-in
     *  controller, and SDL would pass it on as Select. */
    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        if (event.getKeyCode() != KeyEvent.KEYCODE_BACK || mBrokenLibraries) return super.dispatchKeyEvent(event);
        if (event.getAction() == KeyEvent.ACTION_DOWN) {
            if (event.getRepeatCount() == 0) onNativeKeyDown(KeyEvent.KEYCODE_BACK);
        } else if (event.getAction() == KeyEvent.ACTION_UP) {
            onNativeKeyUp(KeyEvent.KEYCODE_BACK);
        }
        return true;
    }

    /** The device's own motor, for controllers without one that SDL can reach. 0 stops it; the game
     *  repeats a long one every half second (input.c). */
    public void vibrate(int strength) {
        Vibrator v = (Vibrator) getSystemService(VIBRATOR_SERVICE);
        if (v == null || !v.hasVibrator()) return;
        if (strength <= 0) { v.cancel(); return; }
        int amplitude = v.hasAmplitudeControl() ? Math.min(255, strength) : VibrationEffect.DEFAULT_AMPLITUDE;
        v.vibrate(VibrationEffect.createOneShot(1000, amplitude),
                new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_GAME).build());
    }

    private volatile boolean restarting;

    /** The game was closed; the program ends itself right after. */
    public void leave() {
        if (restarting) return;     /* the new start is in this same task */
        runOnUiThread(new Runnable() {
            @Override public void run() { finishAndRemoveTask(); }
        });
    }

    /** Start again at the game picker, as a new process: a fresh start leaves nothing of the last game behind. */
    public void restart() { again(false); }

    /** The same, but it asks where the discs are (the picker's "Games folder"). */
    public void chooseGames() { again(true); }

    private void again(boolean choose) {
        restarting = true;
        Intent i = new Intent(this, RestartActivity.class);
        i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TASK);
        i.putExtra(RestartActivity.OLD, Process.myPid());
        i.putExtra(StartActivity.CHOOSE, choose);
        startActivity(i);
    }
}
