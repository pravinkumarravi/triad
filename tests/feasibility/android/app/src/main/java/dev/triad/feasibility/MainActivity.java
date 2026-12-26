package dev.triad.feasibility;

import android.app.Activity;
import android.os.Bundle;
import android.util.Log;
import android.widget.TextView;

public class MainActivity extends Activity {
    public native String runPhpVersionProbe();

    static {
        System.loadLibrary("php");
        System.loadLibrary("triad_probe");
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        Log.i("TriadFeasibility", "MainActivity.onCreate entered");

        // Run PHP probe synchronously before attaching UI for Phase 0 isolation test
        final String result = runPhpVersionProbe();
        Log.i("TriadFeasibility", "Java JNI received: " + result);

        final TextView view = new TextView(this);
        view.setTextSize(18f);
        view.setPadding(48, 96, 48, 48);
        view.setText(result);
        setContentView(view);
    }
}
