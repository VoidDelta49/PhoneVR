/* (C)2023 */
package viritualisres.phonevr;

import static org.acra.ReportField.*;

import android.app.Application;
import android.content.Context;
import org.acra.ACRA;
import org.acra.annotation.AcraCore;
import org.acra.annotation.AcraDialog;
import org.acra.config.CoreConfigurationBuilder;
import org.acra.data.StringFormat;

// Only fields needed to diagnose a crash are collected. Identifiers (DEVICE_ID, INSTALLATION_ID),
// system/secure settings, shared preferences, logs and the user's email are deliberately excluded.
@AcraCore(
        buildConfigClass = BuildConfig.class,
        reportFormat = StringFormat.JSON,
        reportContent = {
            ANDROID_VERSION,
            APP_VERSION_CODE,
            APP_VERSION_NAME,
            AVAILABLE_MEM_SIZE,
            TOTAL_MEM_SIZE,
            BRAND,
            PHONE_MODEL,
            PRODUCT,
            BUILD,
            BUILD_CONFIG,
            CRASH_CONFIGURATION,
            INITIAL_CONFIGURATION,
            DISPLAY,
            DEVICE_FEATURES,
            MEDIA_CODEC_LIST,
            IS_SILENT,
            REPORT_ID,
            STACK_TRACE,
            STACK_TRACE_HASH,
            THREAD_DETAILS,
            USER_APP_START_DATE,
            USER_CRASH_DATE,
            USER_COMMENT
        },
        reportSenderFactoryClasses = DiscordReportSenderFactory.class)
@AcraDialog(reportDialogClass = ErrorReportingDialog.class)
public class ErrorReporting extends Application {

    static boolean isCrashReportingConfigured() {
        return !BuildConfig.CRASH_REPORT_WEBHOOK_URL.isEmpty();
    }

    @Override
    protected void attachBaseContext(Context base) {
        super.attachBaseContext(base);

        // Without a configured endpoint there is nowhere to send reports, so don't install ACRA.
        if (!isCrashReportingConfigured()) {
            return;
        }

        CoreConfigurationBuilder builder =
                new CoreConfigurationBuilder(this).setBuildConfigClass(BuildConfig.class);
        ACRA.init(this, builder);
    }
}
