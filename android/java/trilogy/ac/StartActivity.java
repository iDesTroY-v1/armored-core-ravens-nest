package trilogy.ac;

import android.app.Activity;
import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.net.Uri;
import android.os.Bundle;
import android.os.Environment;
import android.provider.Settings;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;

import java.io.File;

/** What the icon opens. Once the player has shown where their discs are it goes straight on to the
 *  picker; before that it says what is needed and asks. The app itself contains no games. */
public class StartActivity extends Activity {
    static final String CHOOSE = "choose";       /* ask again, though a folder is known */
    private static final int FOLDER = 1;
    private Ui ui;
    private LinearLayout box, buttons;
    private boolean choose, going;
    private File picked;                         /* just chosen: say what is in it */

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        ui = new Ui(this);
        choose = getIntent().getBooleanExtra(CHOOSE, false);
        if (state != null) {
            choose = state.getBoolean(CHOOSE);
            if (state.getString(FolderActivity.PATH) != null) picked = new File(state.getString(FolderActivity.PATH));
        }
        box = new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setGravity(Gravity.CENTER);
        box.setPadding(ui.px(40), ui.px(20), ui.px(40), ui.px(20));
        ScrollView scroll = new ScrollView(this);
        scroll.setBackgroundColor(Ui.BACK);
        scroll.setFillViewport(true);
        scroll.addView(box);
        setContentView(scroll);
    }

    @Override protected void onSaveInstanceState(Bundle out) {
        super.onSaveInstanceState(out);
        out.putBoolean(CHOOSE, choose);
        if (picked != null) out.putString(FolderActivity.PATH, picked.getPath());
    }

    /* also after coming back from the permission screen */
    @Override protected void onResume() { super.onResume(); show(); }

    @Override protected void onActivityResult(int request, int result, Intent data) {
        if (request == FOLDER && result == RESULT_OK && data != null) picked = new File(data.getStringExtra(FolderActivity.PATH));
    }

    private void show() {
        if (going) return;
        box.removeAllViews();
        if (!Environment.isExternalStorageManager()) {
            head("Armored Core Gen 1 Trilogy");
            body("This app contains no games. You need your own copies of the American PlayStation releases, "
                    + "as .cue and .bin files on this device:");
            list(null);
            body("To read them, Android wants you to switch on \"Allow access to manage all files\" for this app. "
                    + "Press the button, switch it on, then come back.");
            row(ui.button("Open that setting", new View.OnClickListener() { @Override public void onClick(View v) { askForAccess(); } }));
            return;
        }
        File known = Folders.games(this);
        if (picked == null && known != null && !choose) { play(); return; }
        View.OnClickListener ask = new View.OnClickListener() {
            @Override public void onClick(View v) { startActivityForResult(new Intent(StartActivity.this, FolderActivity.class), FOLDER); }
        };
        if (picked == null) {
            head("Where are your games?");
            body("This app contains no games. Show it the folder with your own discs, as .cue and .bin files. "
                    + "One game is enough to start:");
            list(null);
            if (known != null) row(ui.button("Choose a folder", ask), ui.button("Keep the one I have", new View.OnClickListener() {
                @Override public void onClick(View v) { play(); }
            }));
            else row(ui.button("Choose a folder", ask));
            return;
        }
        Discs d = Discs.look(picked);
        if (d.any()) {
            head("Found in " + Folders.shown(this, picked));
            list(d.found);
            body("Next, the app prepares your games. That is done once and takes a moment.");
            final File take = picked;
            row(ui.button("Prepare my games", new View.OnClickListener() {
                @Override public void onClick(View v) { Folders.choose(StartActivity.this, take); play(); }
            }), ui.button("Another folder", ask));
        } else {
            head("None of the three games is in there");
            body(d.cues > d.unreadable ? "The discs in that folder are other games or other releases. These are the ones this app knows:"
                    : d.cues > 0 ? "The .cue files can't be read. Each needs its .bin file next to it, with the name it had."
                    : d.packed ? "The files in there are packed (.chd, .pbp, .zip or the like). This app needs plain .cue and .bin files:"
                    : "There are no .cue files in that folder. These are the discs this app knows:");
            list(null);
            row(ui.button("Choose another folder", ask));
        }
    }

    private void play() {
        going = true;
        File home = Folders.home(this);
        new File(home, "Saves").mkdirs();
        startActivity(new Intent(this, GameActivity.class));
        finish();
    }

    private void askForAccess() {
        try {
            startActivity(new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION, Uri.parse("package:" + getPackageName())));
        } catch (ActivityNotFoundException e) {     /* some devices only have the list of all apps */
            startActivity(new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION));
        }
    }

    private void head(String text) { View v = ui.label(text, 23, Ui.WHITE, Gravity.CENTER); v.setPadding(0, 0, 0, ui.px(12)); box.addView(v); }
    private void body(String text) { View v = ui.label(text, 16, Ui.DIM, Gravity.CENTER); v.setPadding(0, 0, 0, ui.px(12)); box.addView(v); }

    /** The four discs; with found: which are there. */
    private void list(boolean[] found) {
        LinearLayout l = new LinearLayout(this);
        l.setOrientation(LinearLayout.VERTICAL);
        l.setPadding(0, 0, 0, ui.px(14));
        for (int i = 0; i < Discs.NAMES.length; i++) {
            boolean here = found != null && found[i];
            String text = found == null ? "•  " : here ? "✓  " : "–  ";
            text += Discs.NAMES[i] + "   " + Discs.SERIALS[i] + (i == 3 ? "   (for Ex Arena)" : "");
            l.addView(ui.label(text, 16, found == null ? Ui.WHITE : here ? Ui.GREEN : Ui.DIM, Gravity.START));
        }
        box.addView(l, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT));
    }

    private void row(Button... all) {
        buttons = new LinearLayout(this);
        buttons.setGravity(Gravity.CENTER);
        for (Button b : all) {
            LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
            p.setMargins(ui.px(8), 0, ui.px(8), 0);
            buttons.addView(b, p);
        }
        box.addView(buttons);
        all[0].setFocusableInTouchMode(false);
        all[0].requestFocus();
    }
}
