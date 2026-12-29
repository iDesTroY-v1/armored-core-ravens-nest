package trilogy.ac;

import java.io.File;
import java.io.IOException;
import java.io.RandomAccessFile;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/** What is in a folder of the player's: which of the discs we know, told by the program on each. */
final class Discs {
    static final String[] NAMES = {
        "Armored Core", "Armored Core: Project Phantasma", "Armored Core: Master of Arena, disc 1", "Armored Core: Master of Arena, disc 2" };
    static final String[] SERIALS = { "SCUS-94182", "SLUS-00670", "SLUS-01030", "SLUS-01081" };
    private static final String[] PROGRAMS = { "SCUS_941.82", "SLUS_006.70", "SLUS_010.30", "SLUS_010.81" };
    private static final int SECTOR = 2352;

    final boolean[] found = new boolean[4];
    int cues;                /* .cue files */
    int unreadable;          /* ... whose .bin is missing or no PlayStation disc */
    boolean packed;          /* .chd, .pbp, .zip and the like, which can't be used */

    boolean any() { return found[0] || found[1] || found[2] || found[3]; }

    static boolean isCue(File f) { return f.getName().toLowerCase(Locale.ROOT).endsWith(".cue"); }

    /** The folder's own files and those one folder down, as the game looks for them (src/main.c). */
    private static List<File> files(File folder) {
        List<File> out = new ArrayList<>();
        File[] here = folder.listFiles();
        if (here == null) return out;
        for (File f : here) {
            if (f.isFile()) { out.add(f); continue; }
            File[] below = f.listFiles();
            if (below != null) for (File g : below) if (g.isFile()) out.add(g);
        }
        return out;
    }

    static boolean hasCue(File folder) {
        if (folder == null) return false;
        for (File f : files(folder)) if (isCue(f)) return true;
        return false;
    }

    static Discs look(File folder) {
        Discs d = new Discs();
        for (File f : files(folder)) {
            String n = f.getName().toLowerCase(Locale.ROOT);
            if (n.endsWith(".chd") || n.endsWith(".pbp") || n.endsWith(".zip") || n.endsWith(".7z") || n.endsWith(".rar") || n.endsWith(".ecm")) d.packed = true;
            if (!isCue(f)) continue;
            d.cues++;
            List<String> root = null;
            try { root = names(f); } catch (IOException | RuntimeException e) { /* not readable */ }
            if (root == null) { d.unreadable++; continue; }
            for (int i = 0; i < PROGRAMS.length; i++) if (root.contains(PROGRAMS[i])) d.found[i] = true;
        }
        return d;
    }

    /** The names in the disc's root folder (ISO 9660), or null. */
    private static List<String> names(File cue) throws IOException {
        byte[] text = new byte[(int) Math.min(cue.length(), 4096)];
        try (RandomAccessFile in = new RandomAccessFile(cue, "r")) { in.readFully(text); }
        String s = new String(text, StandardCharsets.UTF_8);
        int a = s.indexOf("FILE \""), b = a < 0 ? -1 : s.indexOf('"', a + 6);
        File bin = b < 0 ? null : new File(cue.getParentFile(), s.substring(a + 6, b));
        if (bin == null || !bin.isFile()) bin = new File(cue.getPath().substring(0, cue.getPath().length() - 4) + ".bin");
        if (!bin.isFile()) return null;
        List<String> out = new ArrayList<>();
        try (RandomAccessFile in = new RandomAccessFile(bin, "r")) {
            byte[] d = sector(in, 16);
            if (d[1] != 'C' || d[2] != 'D' || d[3] != '0') return null;
            int lba = number(d, 156 + 2), size = number(d, 156 + 10);
            for (int k = 0; k < Math.min((size + 2047) / 2048, 64); k++) {
                byte[] r = sector(in, lba + k);
                for (int p = 0; p + 33 < 2048 && r[p] != 0; p += r[p] & 255) {
                    int len = r[p + 32] & 255;
                    if (p + 33 + len > 2048) break;
                    String n = new String(r, p + 33, len, StandardCharsets.US_ASCII);
                    int end = n.indexOf(';');
                    out.add(end < 0 ? n : n.substring(0, end));
                }
            }
        }
        return out;
    }

    private static byte[] sector(RandomAccessFile in, int n) throws IOException {
        byte[] d = new byte[2048];
        in.seek((long) n * SECTOR + 24);
        in.readFully(d);
        return d;
    }

    private static int number(byte[] d, int at) {
        return (d[at] & 255) | (d[at + 1] & 255) << 8 | (d[at + 2] & 255) << 16 | (d[at + 3] & 255) << 24;
    }
}
