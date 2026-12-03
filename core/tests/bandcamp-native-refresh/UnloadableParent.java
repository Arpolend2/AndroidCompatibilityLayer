import android.graphics.drawable.Drawable;
import android.view.View;
import android.view.ViewGroup;
import android.widget.ImageView;

public class UnloadableParent extends ViewGroup implements SwipeRefreshRecognitionTest.Inherited {
    public ImageView indicator;
    public Drawable drawable;
    public boolean start(View child, View target, int axes) { return false; }
    public void scroll(View target, int dx, int dy, int unusedX, int unusedY) {}
}
