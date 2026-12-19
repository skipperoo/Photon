package net.rblabs.photon;

import android.content.ComponentName;
import android.content.Intent;
import android.os.Build;
import android.os.Bundle;
import android.system.ErrnoException;
import android.system.Os;
import android.util.Log;

import org.qtproject.qt.android.bindings.QtActivity;

public class PhotonActivity extends QtActivity {
    @Override
    public void onCreate(Bundle savedInstanceState) {
        // Qt's accessibility bridge builds slider/progress nodes with the
        // RangeInfo(int, float, float, float) constructor, public only from
        // Android 11 (API 30): with any accessibility service on (password
        // managers' autofill, ...) older Androids abort the app. Qt skips the
        // bridge when this is set; it is read when accessibility turns on.
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.R) {
            try {
                Os.setenv("QT_ANDROID_DISABLE_ACCESSIBILITY", "1", true);
            } catch (ErrnoException e) {
                Log.w("Photon", "[ PhotonActivity.java ] - Could not disable Qt accessibility: " + e);
            }
        }
        // The launcher starts an alias (one per app icon, AppIcons.java). Qt
        // takes any launch whose component is not this class for a secondary
        // alias and skips loading its libraries: point the intent at this class.
        Intent intent = getIntent();
        if (intent != null && intent.getComponent() != null
                && !intent.getComponent().getClassName().equals(getClass().getName())) {
            intent.setComponent(new ComponentName(this, getClass()));
            setIntent(intent);
        }
        super.onCreate(savedInstanceState);
    }

    // A new app icon (Settings) is applied when the user leaves Photon (Home,
    // Recents) or closes it: not on onStop, which also runs under the photo
    // picker, and the switch would close Photon there.
    @Override
    protected void onUserLeaveHint() {
        AppIcons.applyPending(this);
        super.onUserLeaveHint();
    }

    @Override
    protected void onDestroy() {
        if (isFinishing()) AppIcons.applyPending(this);
        super.onDestroy();
    }
}
