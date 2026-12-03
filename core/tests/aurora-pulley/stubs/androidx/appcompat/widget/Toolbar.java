package androidx.appcompat.widget;

import android.content.Context;
import android.graphics.drawable.Drawable;
import android.widget.FrameLayout;

public class Toolbar extends FrameLayout {
    private CharSequence title, subtitle;
    private Drawable logo;
    public int drawCount;
    public Toolbar(Context context) { super(context); }
    public CharSequence getTitle() { return title; }
    public CharSequence getSubtitle() { return subtitle; }
    public Drawable getLogo() { return logo; }
    public void setTitle(CharSequence value) { title = value; }
    public void setSubtitle(CharSequence value) { subtitle = value; }
    public void setLogo(Drawable value) { logo = value; }
    @Override public void draw(android.graphics.Canvas canvas) { drawCount++; }
}
