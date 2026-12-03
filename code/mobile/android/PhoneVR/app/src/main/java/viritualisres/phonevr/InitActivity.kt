/* (C)2023 */
package viritualisres.phonevr

import android.content.Intent
import android.os.Bundle
import android.text.method.LinkMovementMethod
import android.text.util.Linkify
import android.view.View
import android.widget.TextView
import androidx.appcompat.app.AppCompatActivity
import androidx.appcompat.widget.SwitchCompat

class InitActivity : AppCompatActivity() {

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContentView(R.layout.activity_init)

        val tvVersion: TextView = findViewById<TextView>(R.id.head)
        tvVersion.text = "PhoneVR v" + BuildConfig.VERSION_NAME

        val tvBody = findViewById<TextView>(R.id.body)
        tvBody.text = resources.getString(R.string.phonevr_support_common)
        tvBody.movementMethod = LinkMovementMethod.getInstance()
        Linkify.addLinks(tvBody, Linkify.WEB_URLS)

        val prefs = getSharedPreferences("prefs", MODE_PRIVATE)
        val swVRemember = findViewById<SwitchCompat>(R.id.remeber_server)
        swVRemember.isChecked = prefs.getBoolean("remember", false)

        // "alvr_server" is set once the user has started streaming with "remember" enabled, and is
        // cleared again from ALVRActivity's "Back to start screen" menu entry. Not done in
        // onResume() to prevent looping when coming back from ALVRActivity.
        if (prefs.contains("alvr_server") && prefs.getBoolean("remember", false)) {
            startActivity(Intent(this, ALVRActivity::class.java))
        }

        swVRemember.setOnCheckedChangeListener { _, isChecked ->
            prefs.edit().putBoolean("remember", isChecked).apply()
            if (!isChecked) {
                prefs.edit().remove("alvr_server").apply()
            }
        }
    }

    fun btOnClickALVRStreamer(view: View) {
        val prefs = getSharedPreferences("prefs", MODE_PRIVATE)
        if (prefs.getBoolean("remember", false))
            prefs.edit().putBoolean("alvr_server", true).apply()

        startActivity(Intent(this, ALVRActivity::class.java))
    }
}
