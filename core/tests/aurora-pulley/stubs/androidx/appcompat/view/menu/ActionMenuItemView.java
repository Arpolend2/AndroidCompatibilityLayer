package androidx.appcompat.view.menu;

import android.content.Context;
import android.view.MenuItem;
import android.widget.TextView;

public class ActionMenuItemView extends TextView {
    private final MenuItem item;
    public ActionMenuItemView(Context context, MenuItem item) {
        super(context);
        this.item = item;
        setText(item.getTitle());
        setClickable(true);
    }
    public MenuItem getItemData() { return item; }
}
