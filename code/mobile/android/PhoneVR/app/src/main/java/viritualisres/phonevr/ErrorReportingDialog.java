/* (C)2023 */
package viritualisres.phonevr;

import android.app.Activity;
import android.app.AlertDialog;
import android.graphics.Color;
import android.os.Bundle;
import android.text.Html;
import android.text.TextUtils;
import android.text.method.LinkMovementMethod;
import android.util.Log;
import android.view.View;
import android.widget.TextView;
import androidx.annotation.Nullable;
import java.io.UnsupportedEncodingException;
import java.net.URLEncoder;
import org.acra.dialog.CrashReportDialogHelper;

/** Shown after a crash; the report is only sent if the user explicitly agrees. */
public class ErrorReportingDialog extends Activity {

    private CrashReportDialogHelper helper;
    private boolean handled = false;

    @Override
    protected void onCreate(@Nullable Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);

        try {
            helper = new CrashReportDialogHelper(this, getIntent());
        } catch (IllegalArgumentException e) {
            Log.d("PVR-Java", "ErrorReportingDialog: invalid ACRA intent: " + e.getMessage());
            finish();
            return;
        }

        try {
            getWindow()
                    .getDecorView()
                    .setSystemUiVisibility(
                            View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                                    | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN);
            getWindow().setStatusBarColor(Color.TRANSPARENT);

            String exceptionMsg = DiscordReportSender.exceptionSummary(helper.getReportData());

            AlertDialog dialog =
                    new AlertDialog.Builder(this)
                            .setTitle("PVR Crash Handler")
                            .setIcon(R.mipmap.ic_launcher)
                            .setMessage(Html.fromHtml(buildMessage(exceptionMsg)))
                            .setPositiveButton("Send report", (d, id) -> send())
                            .setNegativeButton("Don't send", (d, id) -> cancel())
                            .setOnCancelListener(d -> cancel())
                            .create();
            dialog.setCanceledOnTouchOutside(false);
            dialog.show();

            TextView message = dialog.findViewById(android.R.id.message);
            if (message != null) {
                message.setMovementMethod(LinkMovementMethod.getInstance());
            }
        } catch (Exception e) {
            Log.d("PVR-Java", "ErrorReportingDialog.onCreate caught Exception : " + e.getMessage());
            cancel();
        }
    }

    private static String buildMessage(String exceptionMsg) throws UnsupportedEncodingException {
        String issueBody =
                URLEncoder.encode(
                        "Hi, PVR Devs, I am facing a crash with the following Error:\n\n"
                                + " ```ml\n"
                                + exceptionMsg
                                + "\n```\n",
                        "UTF-8");
        return "Unfortunately, PhoneVR has crashed."
                + "<br/><br/><b>Exception Message:</b><p style=\"color:red\">"
                + TextUtils.htmlEncode(exceptionMsg)
                + "</p><br/>Would you like to send an anonymous crash report to the developers? It"
                + " contains the stack trace and basic device/app information (model, Android"
                + " version, app version), but no personal identifiers.<br/><br/>You can also help"
                + " by opening an issue on the <a"
                + " href=\"https://github.com/PhoneVR-Developers/PhoneVR/issues/new?title=Phone%20VR%20crash%20Issue...&amp;body="
                + issueBody
                + "\">Issue Tracker</a> or by talking to us on <a"
                + " href=\"https://discord.gg/pNYtBNk\">Discord</a>.";
    }

    private void send() {
        if (handled) return;
        handled = true;
        helper.sendCrash("", "");
        finish();
    }

    private void cancel() {
        if (handled) return;
        handled = true;
        if (helper != null) {
            helper.cancelReports();
        }
        finish();
    }
}
