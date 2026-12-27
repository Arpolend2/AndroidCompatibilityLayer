package androidx.navigation;

import android.content.Context;
import java.util.ArrayList;
import java.util.List;
import kotlinx.coroutines.flow.StateFlow;

public class NavController {
    private List<Object> stack = new ArrayList<>();
    private final StateFlow<List<Object>> state = () -> stack;
    private Object currentDestination;
    public boolean failRead;
    public NavController(Context context) { initialize(context); }
    public void initialize(Context context) {}
    public StateFlow<List<Object>> getCurrentBackStack() {
        if (failRead) throw new IllegalStateException("private fixture data");
        return state;
    }
    public Object getCurrentDestination() { return currentDestination; }
    public void setCurrentDestination(Object destination) { currentDestination = destination; }
    public void replace(List<Object> entries) { stack = new ArrayList<>(entries); }
}
