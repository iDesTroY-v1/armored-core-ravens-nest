package trilogy.ac;

import android.content.Context;
import android.os.Environment;
import android.os.storage.StorageManager;
import android.os.storage.StorageVolume;

import java.io.File;
import java.util.ArrayList;
import java.util.List;

/** Where things are: the player's discs in the folder they chose; saves and settings in a folder
 *  of ours in the device's storage, which can be copied by USB and outlives the app. */
final class Folders {
    static final String NAME = "Armored Core Gen 1 Trilogy";
    private static final String PREFS = "folders", GAMES = "games";

    private Folders() {}

    /** The device's own storage first, then cards. */
    static List<File> storages(Context context) {
        List<File> all = new ArrayList<>();
        all.add(Environment.getExternalStorageDirectory());
        StorageManager storage = (StorageManager) context.getSystemService(Context.STORAGE_SERVICE);
        for (StorageVolume v : storage.getStorageVolumes()) {
            File root = v.getDirectory();
            if (root != null && !all.contains(root)) all.add(root);
        }
        return all;
    }

    /** Our folder, with Saves in it: an existing one wherever it is, else in the device's storage. */
    static File home(Context context) {
        List<File> all = new ArrayList<>();
        for (File root : storages(context)) all.add(new File(root, NAME));
        for (File f : all) if (Discs.hasCue(new File(f, "game")) || Discs.hasCue(new File(f, "Discs"))) return f;
        for (File f : all) if (new File(f, "Saves").isDirectory()) return f;
        return all.get(0);
    }

    /** The folder with the discs: the chosen one, or "game" in ours; null if there is none yet. */
    static File games(Context context) {
        String chosen = context.getSharedPreferences(PREFS, Context.MODE_PRIVATE).getString(GAMES, null);
        if (chosen != null && Discs.hasCue(new File(chosen))) return new File(chosen);
        File home = home(context);
        for (String sub : new String[] { "game", "Discs" }) {
            File f = new File(home, sub);
            if (Discs.hasCue(f)) return f;
        }
        return null;
    }

    static void choose(Context context, File games) {
        context.getSharedPreferences(PREFS, Context.MODE_PRIVATE).edit().putString(GAMES, games.getPath()).commit();
    }

    /** A folder as people know it. */
    static String shown(Context context, File f) {
        List<File> all = storages(context);
        for (int i = 0; i < all.size(); i++) {
            String root = all.get(i).getPath();
            if (!f.getPath().equals(root) && !f.getPath().startsWith(root + "/")) continue;
            String rest = f.getPath().substring(root.length()).replace("/", " / ");
            return (i == 0 ? "Internal storage" : "SD card") + rest;
        }
        return f.getPath();
    }
}
