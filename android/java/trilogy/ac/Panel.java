package trilogy.ac;

import java.util.Locale;

/**
 * The second screen: armour, energy, weapons and a map with radar around the player. The numbers come
 * from src/runtime/panel.c, which says what they are; nothing of Android is used here, so that it can be
 * tried on a PC.
 */
final class Panel {
    static final float W = 1240, H = 1080;
    private static final int WEAPONS = 8, BLIPS = 16 + 2 * WEAPONS;

    /* the colours of the game's own cockpit display */
    private static final int BACK = 0xFF020703, CARD = 0xFF06120A, EDGE = 0xFF1C5A24, TEXT = 0xFF39D639, DIM = 0xFF2B9A33,
            YELLOW = 0xFFF7F700, RED = 0xFFFF4A29, AMBER = 0xFFFFA521, BLUE = 0xFF5AD6FF, GAUGE = 0xFF399C39, WARN = 0xFFB55231, TRACK = 0xFF0E2A13;

    private int[] v = new int[0];
    private String[] names = new String[0];
    private short[] map = new short[0];
    private float reach = 9000;

    synchronized void set(int[] values, String weapons) {
        v = values;
        names = weapons.split("\\|");
    }

    synchronized void setMap(short[] pieces) { map = pieces; }

    synchronized void draw(Pen p) {
        p.fill(BACK, 0, 0, W, H, 0);
        if (v.length <= BLIPS || v[0] == 0) { idle(p); return; }
        armour(p, 24, 24, 700, 150);
        energy(p, 748, 24, 468, 150);
        field(p, 24, 198, 858, 858);
        weapons(p, 906, 198, 310, 858);
    }

    private void idle(Pen p) {
        p.text(TEXT, "ARMORED CORE", W / 2, H / 2 - 6, 84, Pen.CENTRE);
        p.text(YELLOW, "GEN 1 TRILOGY", W / 2, H / 2 + 48, 34, Pen.CENTRE);
        p.text(DIM, "Radar, armour and weapons show here during a mission", W / 2, H - 70, 28, Pen.CENTRE);
    }

    private void card(Pen p, float x, float y, float w, float h) {
        p.fill(CARD, x, y, w, h, 18);
        p.frame(EDGE, x, y, w, h, 18, 2);
    }

    private void bar(Pen p, int colour, float x, float y, float w, float h, float part) {
        p.fill(TRACK, x, y, w, h, h / 2);
        part = Math.max(0, Math.min(1, part));
        if (part > 0) p.fill(colour, x, y, Math.max(h, w * part), h, h / 2);
    }

    private void armour(Pen p, float x, float y, float w, float h) {
        int ap = v[1], max = Math.max(1, v[2]);
        int colour = (v[6] & 2) != 0 ? RED : ap * 10 <= max * 4 ? AMBER : TEXT;
        card(p, x, y, w, h);
        p.text(DIM, "ARMOUR", x + 26, y + 42, 26, Pen.LEFT);
        p.text(colour, Integer.toString(ap), x + 26, y + 104, 68, Pen.LEFT);
        p.text(DIM, "/ " + v[2], x + 40 + p.width(Integer.toString(ap), 68), y + 104, 32, Pen.LEFT);
        if (v[7] > 0) {
            int t = v[7];
            p.text(DIM, "MISSION TIMER", x + w - 26, y + 42, 26, Pen.RIGHT);
            int c = t < 3000 ? RED : YELLOW;
            p.text(c, String.format(Locale.ROOT, "%02d", t % 100), x + w - 26, y + 104, 34, Pen.RIGHT);
            p.text(c, String.format(Locale.ROOT, "%02d:%02d", t / 6000, t / 100 % 60), x + w - 76, y + 104, 64, Pen.RIGHT);
        }
        bar(p, colour == TEXT ? GAUGE : colour, x + 26, y + 120, w - 52, 14, (float) ap / max);
    }

    private void energy(Pen p, float x, float y, float w, float h) {
        card(p, x, y, w, h);
        boolean empty = (v[6] & 1) != 0, low = v[3] <= v[5];
        int colour = empty ? RED : low ? WARN : GAUGE;
        p.text(DIM, "ENERGY", x + 26, y + 42, 26, Pen.LEFT);
        if (v[4] <= 0) return;
        p.text(empty ? RED : TEXT, empty ? "CHARGING" : v[3] * 100L / v[4] + "%", x + 26, y + 104, empty ? 50 : 68, Pen.LEFT);
        bar(p, colour, x + 26, y + 120, w - 52, 14, (float) v[3] / v[4]);
        float mark = x + 26 + (w - 52) * v[5] / v[4];       /* below it the warning sounds */
        p.fill(AMBER, mark - 2, y + 114, 4, 26, 0);
    }

    private void weapons(Pen p, float x, float y, float w, float h) {
        card(p, x, y, w, h);
        p.text(DIM, "WEAPONS", x + 24, y + 46, 26, Pen.LEFT);
        int n = Math.min(v[14], Math.min(WEAPONS, names.length));
        float each = Math.min(182, (h - 84) / Math.max(1, n)), at = y + 70;
        for (int i = 0; i < n; i++, at += each) {
            int left = v[16 + 2 * i], max = v[17 + 2 * i];
            boolean on = i == v[13];
            float cy = at, ch = each - 14;
            p.fill(on ? 0xFF1E2204 : 0xFF081A0D, x + 14, cy, w - 28, ch, 14);
            if (on) p.frame(YELLOW, x + 14, cy, w - 28, ch, 14, 3);
            int colour = left == 0 ? RED : left * 5 <= max ? AMBER : on ? YELLOW : TEXT;
            float size = 26;
            while (size > 16 && p.width(names[i], size) > w - 64) size--;
            p.text(on ? YELLOW : TEXT, names[i], x + 32, cy + 36, size, Pen.LEFT);
            float big = ch >= 130 ? 64 : 44, base = cy + (ch >= 130 ? 104 : ch - 16);
            p.text(colour, Integer.toString(left), x + 32, base, big, Pen.LEFT);
            p.text(DIM, "/ " + max, x + 44 + p.width(Integer.toString(left), big), base, 28, Pen.LEFT);
            if (ch >= 130) bar(p, left == 0 ? RED : colour == AMBER ? AMBER : on ? YELLOW : GAUGE, x + 32, cy + ch - 26, w - 64, 10, max > 0 ? (float) left / max : 0);
        }
        if (n == 0) p.text(DIM, "None fitted", x + 24, y + 100, 26, Pen.LEFT);
    }

    /** The level from above, turned so that ahead is up, with what the game's radar sees. */
    private void field(Pen p, float x, float y, float w, float h) {
        card(p, x, y, w, h);
        p.clip(x + 2, y + 2, w - 4, h - 4, 17);
        float cx = x + w / 2, cy = y + h / 2;
        float want = v[12] > 0 ? Math.max(4000, Math.min(14000, v[12] * 1.12f)) : 8000;
        reach += (want - reach) * 0.2f;
        float scale = w / 2 / reach;
        double a = v[11] * Math.PI / 2048;
        float sin = (float) Math.sin(a) * scale, cos = (float) Math.cos(a) * scale;
        float far = reach * 1.5f;
        /* what is well above or below is faint; the floor one is on comes last, with its tiles' edges */
        for (int layer = 0; layer < 3; layer++) {
            int colour = layer == 2 ? 0xFF14501F : layer == 1 ? 0xFF0D3315 : 0xFF09210E;
            for (int i = 0; i + 5 < map.length; i += 6) {
                int off = Math.abs(map[i + 4] - v[9]);
                if ((off < 700 ? 2 : off < 1800 ? 1 : 0) != layer) continue;
                float x0 = map[i] - v[8], z0 = map[i + 1] - v[10], x1 = map[i + 2] - v[8], z1 = map[i + 3] - v[10];
                if (x0 > far || x1 < -far || z0 > far || z1 < -far) continue;
                float ax = cx + x0 * cos + z0 * sin, ay = cy + x0 * sin - z0 * cos, bx = cx + x1 * cos + z0 * sin, by = cy + x1 * sin - z0 * cos,
                        dx = cx + x1 * cos + z1 * sin, dy = cy + x1 * sin - z1 * cos, ex = cx + x0 * cos + z1 * sin, ey = cy + x0 * sin - z1 * cos;
                p.shape(colour, ax, ay, bx, by, dx, dy, ex, ey);
                if (layer == 2) {
                    p.line(0xFF1F7A2D, ax, ay, bx, by, 2);
                    p.line(0xFF1F7A2D, ax, ay, ex, ey, 2);
                }
            }
        }
        /* reach of the radar, and halfway */
        if (v[12] > 0) {
            p.ring(0xAA39D639, cx, cy, v[12] * scale, 3);
            p.ring(0x5539D639, cx, cy, v[12] * scale / 2, 2);
        }
        p.shape(0x2239D639, cx, cy, cx - w * 0.32f, cy - h * 0.55f, cx + w * 0.32f, cy - h * 0.55f);     /* the view */
        float nx = -sinOf(a), ny = -cosOf(a), edge = w / 2 - 34;       /* north: +z */
        p.text(DIM, "N", cx - nx * edge * 0.97f, cy + ny * edge * 0.97f + 10, 28, Pen.CENTRE);
        for (int i = 0; i < v[15]; i++) {
            int at = BLIPS + 4 * i;
            float dx = v[at] - v[8], dz = v[at + 2] - v[10];
            float bx = cx + dx * cos + dz * sin, by = cy + dx * sin - dz * cos;
            int up = v[9] - v[at + 1], colour = v[at + 3] != 0 ? BLUE : RED;     /* y grows downwards */
            if (up > 500) p.shape(colour, bx, by - 16, bx + 15, by + 11, bx - 15, by + 11);
            else if (up < -500) p.shape(colour, bx, by + 16, bx + 15, by - 11, bx - 15, by - 11);
            else p.disc(colour, bx, by, 12);
            p.ring(0x55000000 | (colour & 0xFFFFFF), bx, by, 24, 3);
        }
        p.shape(YELLOW, cx, cy - 24, cx + 17, cy + 18, cx, cy + 9, cx - 17, cy + 18);
        p.unclip();
        p.text(DIM, "RADAR", x + 24, y + 46, 26, Pen.LEFT);
        p.text(v[12] > 0 ? DIM : AMBER, v[12] > 0 ? v[15] + (v[15] == 1 ? " contact" : " contacts") : "No radar fitted", x + w - 24, y + 46, 26, Pen.RIGHT);
    }

    private static float sinOf(double a) { return (float) Math.sin(a); }
    private static float cosOf(double a) { return (float) Math.cos(a); }
}
