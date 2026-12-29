package trilogy.ac;

import android.app.Activity;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.StateListDrawable;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.widget.Button;
import android.widget.TextView;

/** The look of the picker (src/menu.cpp) for the screens before it. */
final class Ui {
    static final int BACK = 0xFF0A0B0E, WHITE = 0xFFEBEBEE, DIM = 0xFF9699A3, RED = 0xFFCD4637, GREEN = 0xFF78D291;
    private final Activity a;

    Ui(Activity a) { this.a = a; }

    int px(int dp) { return Math.round(dp * a.getResources().getDisplayMetrics().density); }

    TextView label(String text, int size, int color, int gravity) {
        TextView t = new TextView(a);
        t.setText(text);
        t.setTextSize(TypedValue.COMPLEX_UNIT_SP, size);
        t.setTextColor(color);
        t.setGravity(gravity);
        return t;
    }

    private GradientDrawable box(int fill, int edge, int width) {
        GradientDrawable g = new GradientDrawable();
        g.setColor(fill);
        g.setCornerRadius(px(6));
        g.setStroke(px(width), edge);
        return g;
    }

    Drawable lit() { return box(0xFF281A1A, RED, 2); }

    Button button(String text, View.OnClickListener todo) {
        Button b = new Button(a);
        b.setText(text);
        b.setAllCaps(false);
        b.setTextColor(WHITE);
        b.setTextSize(TypedValue.COMPLEX_UNIT_SP, 18);
        b.setGravity(Gravity.CENTER);
        b.setPadding(px(28), px(12), px(28), px(12));
        StateListDrawable s = new StateListDrawable();
        s.addState(new int[] { android.R.attr.state_focused }, lit());
        s.addState(new int[] { android.R.attr.state_pressed }, lit());
        s.addState(new int[] {}, box(0xFF141519, 0xFF2D2F37, 1));
        b.setBackground(s);
        b.setOnClickListener(todo);
        return b;
    }
}
