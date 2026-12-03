/* (C)2023 */
package viritualisres.phonevr

import android.content.Context
import android.content.Intent
import android.os.Build
import android.os.Bundle
import android.os.Environment.*
import android.util.Log
import android.view.Menu
import android.view.MenuItem
import android.view.WindowManager
import android.widget.TextView
import androidx.appcompat.app.AppCompatActivity
import androidx.appcompat.widget.Toolbar

class MainActivity : AppCompatActivity() {

    override fun onCreate(savedInstanceState: Bundle?) {

        super.onCreate(savedInstanceState)

        // TODO: Add log to file, by making some util
        Log.d(
            "PhoneVR",
            "Running PVR on FINGERPRINT:${Build.FINGERPRINT}\n" +
                "MODEL:${Build.MODEL}\n" +
                "MANUFACTURER:${Build.MANUFACTURER}\n" +
                "BRAND:${Build.BRAND}\n" +
                "DEVICE:${Build.DEVICE}\n" +
                "BOARD:${Build.BOARD}\n" +
                "HOST:${Build.HOST}\n" +
                "PRODUCT:${Build.PRODUCT}\n")

        setExtDirinJNI()

        setContentView(R.layout.activity_main)
        Wrap.setMainView(this)
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)

        val toolbar: Toolbar = findViewById(R.id.toolbar)
        setSupportActionBar(toolbar)

        val VersionTV: TextView = findViewById<TextView>(R.id.tViewVersion)
        VersionTV.text = "PhoneVR v" + BuildConfig.VERSION_NAME

        //        MediaCodecInfo[] dmsadas = (new
        // MediaCodecList(MediaCodecList.REGULAR_CODECS)).getCodecInfos();
        //        for (MediaCodecInfo mci : dmsadas){
        //            if (mci.toString() == "OMX.qcom.video.encoder.avc"){
        //                mci.getSupportedTypes();
        //            }
        //        }

        // MediaCodecList.getCodecInfos();
        // Range<Integer> dsfs =  MediaCodecInfo;
        // Log.d("PhoneVR", "OnCreate called");
    }

    private fun setExtDirinJNI() {
        val dir = getExternalFilesDir(null).toString()
        Log.d(
            "PhoneVR",
            "ExtDir: " +
                dir +
                ", ExtRead Only? :" +
                isExternalStorageReadOnly() +
                ", ExtAvalb ?:" +
                isExternalStorageAvailable())
        Wrap.setExtDirectory(dir, dir.length)
    }

    private fun isExternalStorageReadOnly(): Boolean {
        val extStorageState: String = getExternalStorageState()
        return MEDIA_MOUNTED_READ_ONLY == extStorageState
    }

    private fun isExternalStorageAvailable(): Boolean {
        val extStorageState: String = getExternalStorageState()
        return MEDIA_MOUNTED == extStorageState
    }

    override fun onResume() {
        super.onResume()
        setExtDirinJNI()
        val prefs = getSharedPreferences(pvrPrefsKey, Context.MODE_PRIVATE)
        // Wrap.startAnnouncer(prefs.getString(pcIpKey, pcIpDef), prefs.getInt(connPortKey,
        // connPortDef))

        // Log.d("PhoneVR", "OnResume called... Starting Announcer @ port :" +
        // prefs.getInt(connPortKey,
        // connPortDef).toString());
        prefs.getString(pcIpKey, pcIpDef)?.let {
            Wrap.startAnnouncer(it, prefs.getInt(connPortKey, connPortDef))
        }
    }

    override fun onPause() {
        super.onPause()
        Wrap.stopAnnouncer()
    }

    override fun onCreateOptionsMenu(menu: Menu): Boolean {
        menuInflater.inflate(R.menu.main, menu)
        return true
    }

    override fun onOptionsItemSelected(item: MenuItem): Boolean {
        if (item.itemId == R.id.action_settings) {
            val intent = Intent(this, SettingsActivity::class.java)
            startActivity(intent)
            return true
        }

        return super.onOptionsItemSelected(item)
    }

    companion object {
        init {
            // check if android supports x86 abi
            if (Build.SUPPORTED_ABIS.contains("x86") ||
                Build.SUPPORTED_ABIS.contains("arm64-v8a") ||
                Build.SUPPORTED_ABIS.contains("armeabi-v7a"))
                System.loadLibrary("native-lib-gvr")
        }
    }
}
