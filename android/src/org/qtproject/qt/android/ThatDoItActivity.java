package org.qtproject.qt.android;

import android.app.Activity;
import android.os.Bundle;
import org.qtproject.qt.android.bindings.QtActivity;

public class ThatDoItActivity extends QtActivity {
    private static boolean finishing = false;
    private static ThatDoItActivity previousActivity = null;
    private boolean qtTerminated = false;

    public static Activity currentActivity() {
        return previousActivity;
    }

    @Override
    public void finish() {
        finishing = true;
        super.finish();
    }

    @Override
    public void onCreate(Bundle savedInstanceState) {
        final boolean restarting = finishing && previousActivity != null && previousActivity != this;
        if (restarting)
            previousActivity.terminateQtCycle();
        super.onCreate(savedInstanceState);
        if (restarting) {
            // QtActivityBase handles Succeeded, but not AlreadyLoaded after a fast relaunch.
            QtActivityLoader loader = QtActivityLoader.getActivityLoader(this);
            ((QtActivityBase) this).getActivityDelegate().startNativeApplication(
                loader.getApplicationParameters(), loader.getMainLibraryPath());
        }
        previousActivity = this;
        finishing = false;
    }

    private void terminateQtCycle() {
        if (qtTerminated)
            return;
        QtNative.getStateDetails().isStarted = false;
        QtNative.terminateQt();
        qtTerminated = true;
    }

    @Override
    protected void onStop() {
        super.onStop();
        if (previousActivity != null && previousActivity != this) {
            QtNative.setApplicationState(QtNative.ApplicationState.ApplicationActive);
            QtNative.updateWindow();
        }
    }

    @Override
    protected void onDestroy() {
        if (isChangingConfigurations()) {
            super.onDestroy();
            return;
        }

        // Skip QtActivityBase's System.exit(0) and QtThread.exit() so Android can recreate Qt here.
        onRetainNonConfigurationInstance();
        super.onDestroy();
        QtNative.unregisterAppStateListener(
            (QtNative.AppStateDetailsListener) ((QtActivityBase) this).getActivityDelegate());
        terminateQtCycle();
        if (previousActivity == this)
            previousActivity = null;
        if (QtNative.activity() == this)
            QtNative.setActivity(null);
    }
}
