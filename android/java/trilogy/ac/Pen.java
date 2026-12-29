package trilogy.ac;

/** What Panel draws with: Android's Canvas (PanelView), or a PC's in tests. Sizes are in panel units. */
interface Pen {
    int LEFT = 0, CENTRE = 1, RIGHT = 2;

    void fill(int argb, float x, float y, float w, float h, float round);
    void frame(int argb, float x, float y, float w, float h, float round, float line);
    void line(int argb, float x0, float y0, float x1, float y1, float line);
    void disc(int argb, float x, float y, float r);
    void ring(int argb, float x, float y, float r, float line);
    void shape(int argb, float... xy);
    void text(int argb, String s, float x, float base, float size, int align);
    float width(String s, float size);
    void clip(float x, float y, float w, float h, float round);
    void unclip();
}
