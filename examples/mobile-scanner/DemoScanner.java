import android.app.Activity;
import android.os.Handler;
import android.os.Looper;

// No permissions, hardware or background service are required.
public final class DemoScanner implements NexModules.Adapter {
    @Override
    public void start(Activity activity, String action, String id, NexModules.Completion done) {
        new Handler(Looper.getMainLooper()).postDelayed(() -> done.finish("ok", "TEST-42"), 1500);
    }
}
