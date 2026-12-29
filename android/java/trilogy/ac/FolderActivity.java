package trilogy.ac;

import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.AdapterView;
import android.widget.BaseAdapter;
import android.widget.LinearLayout;
import android.widget.ListView;
import android.widget.TextView;

import java.io.File;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Comparator;
import java.util.List;

/** Choosing the folder with the discs, by touch or controller. (Android's own chooser refuses some
 *  folders, Download among them.) */
public class FolderActivity extends Activity {
    static final String PATH = "path";

    private static final class Row {
        final String text, note;
        final File to;              /* a folder to open; null: a line to read */
        final boolean take, up;
        Row(String text, String note, File to, boolean take, boolean up) { this.text = text; this.note = note; this.to = to; this.take = take; this.up = up; }
    }

    private File at;                /* null: the list of storages */
    private final List<Row> rows = new ArrayList<>();
    private TextView where;
    private ListView list;
    private Ui ui;

    private final BaseAdapter adapter = new BaseAdapter() {
        @Override public int getCount() { return rows.size(); }
        @Override public Object getItem(int i) { return rows.get(i); }
        @Override public long getItemId(int i) { return i; }
        @Override public boolean areAllItemsEnabled() { return false; }
        @Override public boolean isEnabled(int i) { return rows.get(i).to != null || rows.get(i).up; }
        @Override public View getView(int i, View old, ViewGroup parent) {
            Row r = rows.get(i);
            LinearLayout box = new LinearLayout(FolderActivity.this);
            box.setOrientation(LinearLayout.VERTICAL);
            box.setPadding(ui.px(20), ui.px(12), ui.px(20), ui.px(12));
            box.addView(ui.label(r.text, 18, r.take ? Ui.GREEN : r.to != null || r.up ? Ui.WHITE : Ui.DIM, Gravity.START));
            if (r.note != null) box.addView(ui.label(r.note, 13, Ui.DIM, Gravity.START));
            return box;
        }
    };

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        ui = new Ui(this);
        LinearLayout box = new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setBackgroundColor(Ui.BACK);
        box.setPadding(ui.px(36), ui.px(18), ui.px(36), ui.px(8));
        box.addView(ui.label("Where are your games?", 22, Ui.WHITE, Gravity.START));
        where = ui.label("", 14, Ui.DIM, Gravity.START);
        where.setPadding(0, ui.px(4), 0, ui.px(10));
        box.addView(where);
        list = new ListView(this);
        list.setAdapter(adapter);
        list.setSelector(ui.lit());
        list.setDrawSelectorOnTop(false);
        list.setDividerHeight(0);
        list.setOnItemClickListener(new AdapterView.OnItemClickListener() {
            @Override public void onItemClick(AdapterView<?> p, View v, int i, long id) {
                Row r = rows.get(i);
                if (r.up) up();
                else if (r.take) { setResult(RESULT_OK, new Intent().putExtra(PATH, r.to.getPath())); finish(); }
                else if (r.to != null) open(r.to);
            }
        });
        box.addView(list, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1));
        setContentView(box);
        String was = state != null ? state.getString(PATH) : null;
        File first = was != null ? new File(was) : null;
        open(first != null && first.isDirectory() ? first : null);
    }

    @Override protected void onSaveInstanceState(Bundle out) { super.onSaveInstanceState(out); if (at != null) out.putString(PATH, at.getPath()); }
    @Override public void onBackPressed() { if (at == null) super.onBackPressed(); else up(); }

    private void up() {
        File was = at;
        open(Folders.storages(this).contains(at) ? null : at.getParentFile());
        for (int i = 0; i < rows.size(); i++) if (was.equals(rows.get(i).to)) list.setSelection(i);
    }

    private void open(File folder) {
        at = folder;
        rows.clear();
        if (at == null) {
            where.setText("Open the folder that holds your disc images (.cue and .bin).");
            for (File f : Folders.storages(this)) rows.add(new Row(Folders.shown(this, f), null, f, false, false));
        } else {
            where.setText(Folders.shown(this, at));
            File[] all = at.listFiles();
            if (all == null) all = new File[0];
            Arrays.sort(all, new Comparator<File>() {
                @Override public int compare(File a, File b) { return a.getName().compareToIgnoreCase(b.getName()); }
            });
            if (Discs.hasCue(at)) rows.add(new Row("Use this folder", "There are disc images in it.", at, true, false));
            rows.add(new Row("‹  Back", null, null, false, true));
            for (File f : all) if (f.isDirectory() && !f.getName().startsWith(".")) rows.add(new Row(f.getName(), null, f, false, false));
            for (File f : all) if (f.isFile() && Discs.isCue(f)) rows.add(new Row(f.getName(), null, null, false, false));
        }
        adapter.notifyDataSetChanged();
        list.setSelection(0);
        list.requestFocus();
    }
}
