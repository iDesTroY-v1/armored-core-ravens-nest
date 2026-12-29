package trilogy.ac;

import android.app.Activity;
import android.app.Presentation;
import android.content.Context;
import android.graphics.Point;
import android.hardware.display.DisplayManager;
import android.os.Bundle;
import android.view.Display;
import android.view.WindowManager;

import java.io.File;
import java.io.FileWriter;
import java.io.IOException;

/**
 * The panel on the device's other screen (the AYN Thor's lower one, or a television). It never takes the
 * focus or touches: the controls keep going to the game. All of it runs on the UI thread, except
 * the two methods that only pass data on.
 */
final class SecondScreen implements DisplayManager.DisplayListener {
    private final Activity activity;
    private final DisplayManager displays;
    private final Panel panel = new Panel();
    private Presentation shown;
    private volatile PanelView view;
    private boolean wanted, visible;
    private String told = "";

    SecondScreen(Activity activity) {
        this.activity = activity;
        displays = (DisplayManager) activity.getSystemService(Context.DISPLAY_SERVICE);
        displays.registerDisplayListener(this, null);
    }

    void set(int[] values, String weapons) {
        panel.set(values, weapons);
        PanelView v = view;
        if (v != null) v.postInvalidate();
    }

    void setMap(short[] pieces) { panel.setMap(pieces); }

    void want(boolean on) { wanted = on; update(); }

    /** The game is on the screen, or no longer. */
    void visible(boolean on) { visible = on; update(); }

    void close() {
        displays.unregisterDisplayListener(this);
        visible = false;
        update();
    }

    private void update() {
        Display other = wanted && visible ? find() : null;
        if (shown != null && (other == null || shown.getDisplay().getDisplayId() != other.getDisplayId())) {
            view = null;
            try { shown.dismiss(); } catch (RuntimeException e) { note("closing: " + e); }
            shown = null;
        }
        if (other == null || shown != null) return;
        try {
            Window p = new Window(activity, other);
            p.show();
            shown = p;
        } catch (RuntimeException e) {      /* the display is gone again, or not for apps */
            view = null;
            note("display " + other.getDisplayId() + " refused: " + e);
        }
    }

    private Display find() {
        int here = activity.getWindowManager().getDefaultDisplay().getDisplayId();
        Display found = null;
        StringBuilder all = new StringBuilder("game on display " + here + "\n");
        Display[] presentation = displays.getDisplays(DisplayManager.DISPLAY_CATEGORY_PRESENTATION);
        for (Display d : presentation) if (d.getDisplayId() != here && found == null) found = d;
        for (Display d : displays.getDisplays()) {
            Point size = new Point();
            d.getRealSize(size);
            all.append("display ").append(d.getDisplayId()).append(": ").append(d.getName()).append(", ").append(size.x).append("x")
                    .append(size.y).append(", flags ").append(d.getFlags()).append(", state ").append(d.getState()).append("\n");
            if (d.getDisplayId() != here && found == null && (d.getFlags() & Display.FLAG_PRIVATE) == 0) found = d;
        }
        all.append(found == null ? "no second screen\n" : "panel on display " + found.getDisplayId() + "\n");
        note(all.toString());
        return found;
    }

    /** What was found, in Saves/second-screen.txt: for when nothing shows. */
    private void note(String text) {
        if (text.equals(told)) return;
        told = text;
        try (FileWriter out = new FileWriter(new File(Folders.home(activity), "Saves/second-screen.txt"), !text.startsWith("game on"))) {
            out.write(text);
            out.write("\n");
        } catch (IOException e) {
            /* only a note */
        }
    }

    @Override public void onDisplayAdded(int id) { update(); }
    @Override public void onDisplayRemoved(int id) {
        if (shown != null && shown.getDisplay().getDisplayId() == id) {
            view = null;
            try { shown.dismiss(); } catch (RuntimeException e) { note("closing: " + e); }
            shown = null;
        }
        update();
    }
    @Override public void onDisplayChanged(int id) {}

    private final class Window extends Presentation {
        Window(Context context, Display display) { super(context, display, R_STYLE); }

        @Override
        protected void onCreate(Bundle state) {
            super.onCreate(state);
            getWindow().addFlags(WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE | WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE
                    | WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN | WindowManager.LayoutParams.FLAG_FULLSCREEN);
            setCancelable(false);
            PanelView v = new PanelView(getContext(), panel);
            v.setSystemUiVisibility(android.view.View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | android.view.View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                    | android.view.View.SYSTEM_UI_FLAG_FULLSCREEN | android.view.View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                    | android.view.View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | android.view.View.SYSTEM_UI_FLAG_LAYOUT_STABLE);
            setContentView(v);
            view = v;
        }
    }

    private static final int R_STYLE = android.R.style.Theme_Material_NoActionBar_Fullscreen;
}
