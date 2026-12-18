package net.rblabs.photon;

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
        super.onCreate(savedInstanceState);
    }
}
