package trilogy.ac;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.view.View;

/** Shows a Panel on Android, as large as fits. */
final class PanelView extends View implements Pen {
    private final Panel panel;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path path = new Path();
    private final RectF box = new RectF();
    private Canvas canvas;

    PanelView(Context context, Panel panel) {
        super(context);
        this.panel = panel;
        paint.setTypeface(Typeface.create("sans-serif-condensed", Typeface.BOLD));
        setKeepScreenOn(true);
    }

    @Override
    protected void onDraw(Canvas c) {
        c.drawColor(0xFF020703);
        float s = Math.min(getWidth() / Panel.W, getHeight() / Panel.H);
        c.save();
        c.translate((getWidth() - Panel.W * s) / 2, (getHeight() - Panel.H * s) / 2);
        c.scale(s, s);
        canvas = c;
        panel.draw(this);
        c.restore();
    }

    private Paint solid(int argb) {
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(argb);
        return paint;
    }

    private Paint stroke(int argb, float line) {
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(line);
        paint.setColor(argb);
        return paint;
    }

    @Override public void fill(int argb, float x, float y, float w, float h, float round) {
        box.set(x, y, x + w, y + h);
        canvas.drawRoundRect(box, round, round, solid(argb));
    }

    @Override public void frame(int argb, float x, float y, float w, float h, float round, float line) {
        box.set(x, y, x + w, y + h);
        canvas.drawRoundRect(box, round, round, stroke(argb, line));
    }

    @Override public void line(int argb, float x0, float y0, float x1, float y1, float line) {
        canvas.drawLine(x0, y0, x1, y1, stroke(argb, line));
    }

    @Override public void disc(int argb, float x, float y, float r) { canvas.drawCircle(x, y, r, solid(argb)); }

    @Override public void ring(int argb, float x, float y, float r, float line) { canvas.drawCircle(x, y, r, stroke(argb, line)); }

    @Override public void shape(int argb, float... xy) {
        path.rewind();
        path.moveTo(xy[0], xy[1]);
        for (int i = 2; i + 1 < xy.length; i += 2) path.lineTo(xy[i], xy[i + 1]);
        path.close();
        canvas.drawPath(path, solid(argb));
    }

    @Override public void text(int argb, String s, float x, float base, float size, int align) {
        solid(argb);
        paint.setTextSize(size);
        float w = align == LEFT ? 0 : paint.measureText(s);
        canvas.drawText(s, align == LEFT ? x : align == CENTRE ? x - w / 2 : x - w, base, paint);
    }

    @Override public float width(String s, float size) {
        paint.setTextSize(size);
        return paint.measureText(s);
    }

    @Override public void clip(float x, float y, float w, float h, float round) {
        canvas.save();
        canvas.clipRect(x, y, x + w, y + h);
    }

    @Override public void unclip() { canvas.restore(); }
}
