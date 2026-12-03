/* (C)2023 */
package viritualisres.phonevr;

import android.content.Context;
import android.util.Log;
import java.io.BufferedWriter;
import java.io.IOException;
import java.io.OutputStreamWriter;
import java.io.Writer;
import java.net.HttpURLConnection;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.util.UUID;
import java.util.regex.Matcher;
import java.util.regex.Pattern;
import org.acra.data.CrashReportData;
import org.acra.sender.ReportSender;
import org.acra.sender.ReportSenderException;
import org.acra.util.BundleWrapper;
import org.jetbrains.annotations.NotNull;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

/**
 * Posts ACRA crash reports to a Discord webhook. The webhook URL is supplied at build time (see
 * CRASH_REPORT_WEBHOOK_URL in app/build.gradle) and is never stored in the repository.
 *
 * <p>ACRA already invokes senders off the main thread (in its own process), so the request is made
 * synchronously; throwing {@link ReportSenderException} lets ACRA keep the report and retry later.
 */
public class DiscordReportSender implements ReportSender {

    private static final String TAG = "ACRA-PVR";
    private static final int TIMEOUT_MS = 15_000;
    private static final String GIT_FILE_URL =
            "https://github.com/PhoneVR-Developers/PhoneVR/blob/master/code/mobile/android/PhoneVR/app/src/main/java/viritualisres/phonevr/";

    @Override
    public void send(
            @NotNull Context context,
            @NotNull CrashReportData report,
            @NotNull BundleWrapper extras)
            throws ReportSenderException {
        String webhookUrl = BuildConfig.CRASH_REPORT_WEBHOOK_URL;
        if (webhookUrl.isEmpty()) {
            return;
        }

        String reportJson;
        String payloadJson;
        try {
            reportJson = report.toJSON();
            payloadJson = buildPayload(report).toString();
        } catch (JSONException e) {
            throw new ReportSenderException("Failed to serialise crash report", e);
        }

        HttpURLConnection connection = null;
        try {
            String boundary = UUID.randomUUID().toString();
            connection = (HttpURLConnection) new URL(webhookUrl).openConnection();
            connection.setRequestMethod("POST");
            connection.setConnectTimeout(TIMEOUT_MS);
            connection.setReadTimeout(TIMEOUT_MS);
            connection.setDoOutput(true);
            connection.setRequestProperty(
                    "Content-Type", "multipart/form-data; boundary=" + boundary);

            try (Writer writer =
                    new BufferedWriter(
                            new OutputStreamWriter(
                                    connection.getOutputStream(), StandardCharsets.UTF_8))) {
                writer.write("--" + boundary + "\r\n");
                writer.write(
                        "Content-Disposition: form-data; name=\"file\";"
                                + " filename=\"pvrcrash.stacktrace\"\r\n\r\n");
                writer.write(reportJson + "\r\n");
                writer.write("--" + boundary + "\r\n");
                writer.write("Content-Disposition: form-data; name=\"payload_json\"\r\n\r\n");
                writer.write(payloadJson + "\r\n");
                writer.write("--" + boundary + "--\r\n");
            }

            int code = connection.getResponseCode();
            Log.d(TAG, "Crash report sent, response code: " + code);
            if (code >= 400) {
                throw new ReportSenderException("Crash report rejected with HTTP " + code);
            }
        } catch (IOException e) {
            throw new ReportSenderException("Failed to send crash report", e);
        } finally {
            if (connection != null) {
                connection.disconnect();
            }
        }
    }

    /** Returns the first line of the stack trace, i.e. the exception type and message. */
    static String exceptionSummary(CrashReportData report) {
        Object trace = report.get("STACK_TRACE");
        if (trace == null) {
            return "Unknown exception";
        }
        String s = trace.toString();
        int newline = s.indexOf('\n');
        return newline >= 0 ? s.substring(0, newline) : s;
    }

    private static String optString(CrashReportData report, String obj, String key) {
        Object o = report.get(obj);
        return o instanceof JSONObject ? ((JSONObject) o).optString(key, "?") : "?";
    }

    /** Converts a locale such as "en_US" to the matching regional-indicator flag emoji. */
    private static String localeFlag(String locale) {
        if (locale.length() < 5) {
            return "";
        }
        StringBuilder flag = new StringBuilder();
        for (int i = 3; i <= 4; i++) {
            char c = Character.toUpperCase(locale.charAt(i));
            if (c < 'A' || c > 'Z') {
                return "";
            }
            flag.appendCodePoint(c - 'A' + 0x1F1E6);
        }
        return flag.toString();
    }

    private static JSONObject buildPayload(CrashReportData report) throws JSONException {
        Object trace = report.get("STACK_TRACE");
        StringBuilder pvrRelatedFiles = new StringBuilder();
        if (trace != null) {
            Pattern p =
                    Pattern.compile(
                            "(viritualisres\\.phonevr[^{}():\\n\\t]*?\\(.*?:[0-9]*?\\).*?)\\n");
            Matcher m = p.matcher(trace.toString());
            while (m.find()) {
                pvrRelatedFiles
                        .append(" --> ")
                        .append(
                                m.group(0)
                                        .replaceAll("\n|\t", "")
                                        .replaceAll(
                                                "\\((.*?):([0-9]*?)\\).*?",
                                                "([$1:$2](" + GIT_FILE_URL + "$1#L$2))"))
                        .append("\n");
            }
        }

        String locale = optString(report, "INITIAL_CONFIGURATION", "locale");

        JSONObject embed =
                new JSONObject()
                        .put(
                                "author",
                                new JSONObject()
                                        .put("name", "Github CrossRef")
                                        .put("url", "https://github.com/ShootingKing-AM")
                                        .put(
                                                "icon_url",
                                                "https://github.githubassets.com/images/modules/logos_page/GitHub-Mark.png"))
                        .put(
                                "footer",
                                new JSONObject()
                                        .put(
                                                "icon_url",
                                                "https://avatars0.githubusercontent.com/u/4137788?s=100")
                                        .put("text", "ShootinKing-AM"))
                        .put("color", 16760388)
                        .put("title", "Stack trace")
                        .put("description", pvrRelatedFiles.toString());

        String content =
                "An `"
                        + optString(report, "BUILD", "MANUFACTURER")
                        + " "
                        + optString(report, "BUILD", "MODEL")
                        + " Android v"
                        + report.get("ANDROID_VERSION")
                        + "("
                        + locale
                        + ") `"
                        + localeFlag(locale)
                        + "  crashed on ```css\n"
                        + "Time:           "
                        + report.get("USER_CRASH_DATE")
                        + "\n"
                        + "App Version:    "
                        + optString(report, "BUILD_CONFIG", "VERSION_NAME")
                        + "_"
                        + optString(report, "BUILD_CONFIG", "VERSION_CODE")
                        + "```*With:*\n```ml\n"
                        + exceptionSummary(report)
                        + "```\n";

        return new JSONObject().put("embeds", new JSONArray().put(embed)).put("content", content);
    }
}
