package dev.triad.feasibility

import android.app.Activity
import android.os.Bundle
import android.util.Log
import android.widget.TextView

class MainActivity : Activity() {
    external fun runPhpVersionProbe(): String

    companion object {
        init {
            System.loadLibrary("php")
            System.loadLibrary("triad_probe")
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val view = TextView(this).apply {
            textSize = 18f
            setPadding(48, 96, 48, 48)
            text = "Running PHP probe..."
        }
        setContentView(view)

        Thread {
            val result = runPhpVersionProbe()
            Log.i("TriadFeasibility", "Kotlin received: $result")
            runOnUiThread { view.text = result }
        }.start()
    }
}
