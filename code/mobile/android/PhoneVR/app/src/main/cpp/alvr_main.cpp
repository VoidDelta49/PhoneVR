#include "alvr_client_core.h"
#include "cardboard.h"
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <algorithm>
#include <android/log.h>
#include <atomic>
#include <cmath>
#include <deque>
#include <jni.h>
#include <map>
#include <string>
#include <thread>
#include <unistd.h>
#include <vector>

#include "nlohmann/json.hpp"
#include "utils.h"

using namespace nlohmann;

uint64_t HEAD_ID = alvr_path_string_to_id("/user/head");

// Note: the Cardboard SDK cannot estimate display time and an heuristic is used instead.
const uint64_t VSYNC_QUEUE_INTERVAL_NS = 50e6;
const float FLOOR_HEIGHT = 1.5;
// Number of tracking samples sent to the server per displayed frame.
const int TRACKING_SAMPLES_PER_FRAME = 3;
// Time step used to estimate the head angular velocity from the Cardboard head tracker, which
// only exposes poses.
const uint64_t ANGULAR_VELOCITY_DT_NS = 10e6;

struct NativeContext {
    JavaVM *javaVm = nullptr;
    jobject javaContext = nullptr;

    CardboardHeadTracker *headTracker = nullptr;
    CardboardLensDistortion *lensDistortion = nullptr;
    CardboardDistortionRenderer *distortionRenderer = nullptr;

    int screenWidth = 0;
    int screenHeight = 0;
    float refreshRate = 60.f;

    bool renderingParamsChanged = true;
    bool glContextRecreated = false;

    // Since ALVR v20.9 the client renders with wgpu, which creates its own EGL context and leaves
    // no context current after its calls. PhoneVR therefore renders with its own context, which
    // shares GL objects with ALVR's context and is bound to the GLSurfaceView window surface.
    // It has to be made current again after every ALVR OpenGL call (see ALVR_GL()).
    EGLDisplay eglDisplay = EGL_NO_DISPLAY;
    EGLSurface eglSurface = EGL_NO_SURFACE;
    EGLContext eglContext = EGL_NO_CONTEXT;
    // ALVR's own (wgpu) context and the surface it was created with, used to fence its rendering.
    EGLContext alvrEglContext = EGL_NO_CONTEXT;
    EGLSurface alvrEglSurface = EGL_NO_SURFACE;
    bool alvrGlInitialized = false;

    bool running = false;
    // Only accessed by the render thread.
    bool streaming = false;
    // Controls inputThread; written by the render thread and by pauseNative() on the UI thread.
    std::atomic<bool> trackingRunning{false};
    std::thread inputThread;

    // Une one texture per eye, no need for swapchains.
    GLuint lobbyTextures[2] = {0, 0};
    GLuint streamTextures[2] = {0, 0};

    float eyeOffsets[2] = {0.0, 0.0};
    AlvrFov fovArr[2] = {};

    // Stream state
    uint32_t streamViewWidth = 0;
    uint32_t streamViewHeight = 0;
    json settings;
    bool decoderCreated = false;
    // Head orientation the last decoded frame was rendered with by the server, used for
    // reprojection.
    AlvrQuat frameHeadOrientation = {0, 0, 0, 1};
};

NativeContext CTX = {};

int64_t GetBootTimeNano() {
    struct timespec res = {};
    clock_gettime(CLOCK_BOOTTIME, &res);
    return (res.tv_sec * 1e9) + res.tv_nsec;
}

void restoreAppEglContext() {
    if (CTX.eglContext == EGL_NO_CONTEXT) {
        return;
    }
    if (eglGetCurrentContext() != CTX.eglContext ||
        eglGetCurrentSurface(EGL_DRAW) != CTX.eglSurface) {
        if (!eglMakeCurrent(CTX.eglDisplay, CTX.eglSurface, CTX.eglSurface, CTX.eglContext)) {
            error("eglMakeCurrent failed: 0x%x", eglGetError());
        }
    }
}

// Wraps every ALVR call that touches OpenGL, so that PhoneVR's own context is current afterwards.
#define ALVR_GL(call)                                                                              \
    do {                                                                                           \
        call;                                                                                      \
        restoreAppEglContext();                                                                    \
    } while (0)

// Makes PhoneVR's context wait until ALVR's rendering into the shared textures has completed.
// Switching contexts only flushes ALVR's commands; the GL ES spec ("Propagating Changes to
// Objects") only guarantees that changes made in one context are visible in another once they are
// complete. Must be called after alvr_render_*_opengl() and before the textures are sampled.
void waitForAlvrRendering() {
    if (CTX.alvrEglContext == EGL_NO_CONTEXT || CTX.eglContext == EGL_NO_CONTEXT) {
        return;
    }
    if (!eglMakeCurrent(
            CTX.eglDisplay, CTX.alvrEglSurface, CTX.alvrEglSurface, CTX.alvrEglContext)) {
        error("eglMakeCurrent (ALVR context) failed: 0x%x", eglGetError());
        restoreAppEglContext();
        return;
    }
    // Sync objects are shared between contexts of the same share group.
    GLsync fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    glFlush();
    restoreAppEglContext();
    if (fence != nullptr) {
        glWaitSync(fence, 0, GL_TIMEOUT_IGNORED);
        glDeleteSync(fence);
    } else {
        error("glFenceSync failed: 0x%x", glGetError());
    }
}

// Logs a long string in pieces, since log lines are truncated (see utils.h and logcat limits).
void infoLong(const char *prefix, const std::string &text) {
    const size_t CHUNK = 800;
    const size_t parts = std::max<size_t>(1, (text.size() + CHUNK - 1) / CHUNK);
    for (size_t i = 0; i < parts; i++) {
        info("%s [%zu/%zu]: %s", prefix, i + 1, parts, text.substr(i * CHUNK, CHUNK).c_str());
    }
}

// Inverse unit quaternion
AlvrQuat inverseQuat(AlvrQuat q) { return {-q.x, -q.y, -q.z, q.w}; }

AlvrQuat multiplyQuat(AlvrQuat a, AlvrQuat b) {
    return {
        a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
        a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
        a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
        a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z,
    };
}

void cross(float a[3], float b[3], float out[3]) {
    out[0] = a[1] * b[2] - a[2] * b[1];
    out[1] = a[2] * b[0] - a[0] * b[2];
    out[2] = a[0] * b[1] - a[1] * b[0];
}

void quatVecMultiply(AlvrQuat q, float v[3], float out[3]) {
    float rv[3], rrv[3];
    float r[3] = {q.x, q.y, q.z};
    cross(r, v, rv);
    cross(r, rv, rrv);
    for (int i = 0; i < 3; i++) {
        out[i] = v[i] + 2 * (q.w * rv[i] + rrv[i]);
    }
}

void offsetPosWithQuat(AlvrQuat q, float offset[3], float outPos[3]) {
    float rotatedOffset[3];
    quatVecMultiply(q, offset, rotatedOffset);

    outPos[0] -= rotatedOffset[0];
    outPos[1] -= rotatedOffset[1] - FLOOR_HEIGHT;
    outPos[2] -= rotatedOffset[2];
}

AlvrFov getFov(CardboardEye eye) {
    float f[4];
    CardboardLensDistortion_getFieldOfView(CTX.lensDistortion, eye, f);

    AlvrFov fov = {};
    fov.left = -f[0];
    fov.right = f[1];
    fov.up = f[3];
    fov.down = -f[2];

    return fov;
}

AlvrPose getPose(uint64_t timestampNs) {
    AlvrPose pose = {};

    float pos[3];
    float q[4];
    CardboardHeadTracker_getPose(CTX.headTracker, (int64_t) timestampNs, kLandscapeLeft, pos, q);

    auto inverseOrientation = AlvrQuat{q[0], q[1], q[2], q[3]};
    pose.orientation = inverseQuat(inverseOrientation);

    return pose;
}

// Head motion at `timestampNs`. ALVR (since v20.9) does the pose prediction itself from the
// angular velocity, so estimate it from two Cardboard poses.
AlvrDeviceMotion getHeadMotion(uint64_t timestampNs) {
    AlvrDeviceMotion motion = {};
    motion.device_id = HEAD_ID;
    motion.pose = getPose(timestampNs);
    motion.pose.position[1] = FLOOR_HEIGHT;

    AlvrQuat next = getPose(timestampNs + ANGULAR_VELOCITY_DT_NS).orientation;
    // World space rotation from the current to the next orientation.
    AlvrQuat delta = multiplyQuat(next, inverseQuat(motion.pose.orientation));
    if (delta.w < 0) {
        delta = {-delta.x, -delta.y, -delta.z, -delta.w};
    }
    float sinHalfAngle = std::sqrt(delta.x * delta.x + delta.y * delta.y + delta.z * delta.z);
    if (sinHalfAngle > 1e-6f) {
        float angle = 2.f * std::atan2(sinHalfAngle, delta.w);
        float scale = angle / sinHalfAngle / ((float) ANGULAR_VELOCITY_DT_NS / 1e9f);
        motion.angular_velocity[0] = delta.x * scale;
        motion.angular_velocity[1] = delta.y * scale;
        motion.angular_velocity[2] = delta.z * scale;
    }

    return motion;
}

// View poses relative to the head, as required by alvr_send_view_params().
void sendViewParams() {
    AlvrViewParams viewParams[2] = {};
    for (int eye = 0; eye < 2; eye++) {
        viewParams[eye].pose.orientation = {0, 0, 0, 1};
        viewParams[eye].pose.position[0] = -CTX.eyeOffsets[eye];
        viewParams[eye].fov = CTX.fovArr[eye];
    }
    alvr_send_view_params(viewParams);
}

void inputThread() {
    auto deadline = std::chrono::steady_clock::now();
    const float refreshRate = CTX.refreshRate > 0.f ? CTX.refreshRate : 60.f;
    const auto interval =
        std::chrono::nanoseconds((uint64_t) (1e9 / refreshRate / TRACKING_SAMPLES_PER_FRAME));

    info("inputThread: thread starting...");
    while (CTX.trackingRunning) {
        auto pollTimestampNs = GetBootTimeNano();
        AlvrDeviceMotion headMotion = getHeadMotion(pollTimestampNs);

        alvr_send_tracking(pollTimestampNs, &headMotion, 1, nullptr, nullptr);

        deadline += interval;
        std::this_thread::sleep_until(deadline);
    }
}

extern "C" JNIEXPORT jint JNI_OnLoad(JavaVM *vm, void *) {
    CTX.javaVm = vm;
    return JNI_VERSION_1_6;
}

extern "C" JNIEXPORT void JNICALL Java_viritualisres_phonevr_ALVRActivity_initializeNative(
    JNIEnv *env, jobject obj, jint screenWidth, jint screenHeight, jfloat refreshRate) {
    CTX.javaContext = env->NewGlobalRef(obj);
    CTX.refreshRate = refreshRate;

    uint32_t viewWidth = std::max(screenWidth, screenHeight) / 2;
    uint32_t viewHeight = std::min(screenWidth, screenHeight);

    alvr_initialize_android_context((void *) CTX.javaVm, (void *) CTX.javaContext);
    alvr_initialize_logging();

    float refreshRatesBuffer[1] = {refreshRate};

    AlvrClientCapabilities caps = {};
    caps.default_view_height = viewHeight;
    caps.default_view_width = viewWidth;
    caps.refresh_rates = refreshRatesBuffer;
    caps.refresh_rates_count = 1;
    // Advertise support for foveated encoding; whether it is actually used is decided by the
    // server settings (see ALVR_EVENT_STREAMING_STARTED handling in renderNative).
    caps.foveated_encoding = true;
    caps.encoder_high_profile = true;
    caps.encoder_10_bits = true;
    caps.encoder_av1 = true;
    caps.prefer_10bit = false;
    caps.prefer_full_range = true;
    caps.preferred_encoding_gamma = 1.0;
    caps.prefer_hdr = false;

    alvr_initialize(caps);

    Cardboard_initializeAndroid(CTX.javaVm, CTX.javaContext);
    CTX.headTracker = CardboardHeadTracker_create();
}

void stopInputThread() {
    CTX.trackingRunning = false;
    if (CTX.inputThread.joinable()) {
        CTX.inputThread.join();
    }
}

extern "C" JNIEXPORT void JNICALL Java_viritualisres_phonevr_ALVRActivity_destroyNative(JNIEnv *env,
                                                                                        jobject) {
    // A joinable std::thread must not be destroyed, so make sure the input thread has exited.
    stopInputThread();

    alvr_destroy_decoder();
    CTX.decoderCreated = false;
    alvr_destroy();

    CardboardHeadTracker_destroy(CTX.headTracker);
    CTX.headTracker = nullptr;
    CardboardLensDistortion_destroy(CTX.lensDistortion);
    CTX.lensDistortion = nullptr;
    CardboardDistortionRenderer_destroy(CTX.distortionRenderer);
    CTX.distortionRenderer = nullptr;

    if (CTX.javaContext) {
        env->DeleteGlobalRef(CTX.javaContext);
        CTX.javaContext = nullptr;
    }
}

// Called before GLSurfaceView.onResume(), so the render thread is not running yet.
extern "C" JNIEXPORT void JNICALL Java_viritualisres_phonevr_ALVRActivity_resumeNative(JNIEnv *,
                                                                                       jobject) {
    CardboardHeadTracker_resume(CTX.headTracker);

    CTX.renderingParamsChanged = true;

    uint8_t *buffer;
    int size;
    CardboardQrCode_getSavedDeviceParams(&buffer, &size);
    if (size == 0) {
        CardboardQrCode_scanQrCodeAndSaveDeviceParams();
    }
    CardboardQrCode_destroy(buffer);

    CTX.running = true;

    alvr_resume();
}

// Called after GLSurfaceView.onPause(), so the render thread is not running.
extern "C" JNIEXPORT void JNICALL Java_viritualisres_phonevr_ALVRActivity_pauseNative(JNIEnv *,
                                                                                      jobject) {
    // Stop sending tracking from the paused head tracker. alvr_pause() disconnects and queues
    // ALVR_EVENT_STREAMING_STOPPED, which the render thread handles after resuming; the input
    // thread is restarted on the next ALVR_EVENT_STREAMING_STARTED.
    stopInputThread();

    alvr_pause();

    if (CTX.running) {
        CTX.running = false;
    }

    CardboardHeadTracker_pause(CTX.headTracker);
}

extern "C" JNIEXPORT void JNICALL
Java_viritualisres_phonevr_ALVRActivity_surfaceCreatedNative(JNIEnv *, jobject) {
    // Called on the GL thread with the (new) GLSurfaceView context current. Any previous context
    // and its resources are gone.
    EGLDisplay display = eglGetCurrentDisplay();
    EGLSurface surface = eglGetCurrentSurface(EGL_DRAW);
    EGLContext viewContext = eglGetCurrentContext();

    EGLint configId = 0;
    EGLint clientVersion = 3;
    eglQueryContext(display, viewContext, EGL_CONFIG_ID, &configId);
    eglQueryContext(display, viewContext, EGL_CONTEXT_CLIENT_VERSION, &clientVersion);
    const EGLint configAttribs[] = {EGL_CONFIG_ID, configId, EGL_NONE};
    EGLConfig config = nullptr;
    EGLint numConfigs = 0;
    eglChooseConfig(display, configAttribs, &config, 1, &numConfigs);

    // Drop renderers and the graphics context bound to the previous GL context.
    if (CTX.alvrGlInitialized) {
        alvr_pause_opengl();
        alvr_destroy_opengl();
    }
    if (CTX.eglContext != EGL_NO_CONTEXT) {
        eglDestroyContext(CTX.eglDisplay, CTX.eglContext);
        CTX.eglContext = EGL_NO_CONTEXT;
    }
    CTX.alvrEglContext = EGL_NO_CONTEXT;
    CTX.alvrEglSurface = EGL_NO_SURFACE;

    // ALVR creates its own context and leaves it current.
    alvr_initialize_opengl();
    CTX.alvrGlInitialized = true;
    EGLContext alvrContext = eglGetCurrentContext();
    CTX.alvrEglContext = alvrContext;
    CTX.alvrEglSurface = eglGetCurrentSurface(EGL_DRAW);
    if (eglGetCurrentDisplay() != display) {
        error("ALVR uses a different EGL display than GLSurfaceView");
    }

    const EGLint contextAttribs[] = {EGL_CONTEXT_CLIENT_VERSION, clientVersion, EGL_NONE};
    CTX.eglDisplay = display;
    CTX.eglSurface = surface;
    CTX.eglContext = (numConfigs > 0 && alvrContext != EGL_NO_CONTEXT)
                         ? eglCreateContext(display, config, alvrContext, contextAttribs)
                         : EGL_NO_CONTEXT;

    if (CTX.eglContext == EGL_NO_CONTEXT) {
        error("Failed to create an EGL context shared with ALVR (0x%x)", eglGetError());
        // Fall back to the GLSurfaceView context. Lobby and stream will not be visible.
        eglMakeCurrent(display, surface, surface, viewContext);
    } else {
        restoreAppEglContext();
    }

    CTX.glContextRecreated = true;
}

extern "C" JNIEXPORT void JNICALL Java_viritualisres_phonevr_ALVRActivity_setScreenResolutionNative(
    JNIEnv *, jobject, jint width, jint height) {
    CTX.screenWidth = width;
    CTX.screenHeight = height;

    CTX.renderingParamsChanged = true;
}

extern "C" JNIEXPORT void JNICALL Java_viritualisres_phonevr_ALVRActivity_sendBatteryLevel(
    JNIEnv *, jobject, jfloat level, jboolean plugged) {
    alvr_send_battery(HEAD_ID, level, plugged);
}

// Textures shared with ALVR must have immutable storage in the format ALVR renders to (RGBA8).
void createTextures(GLuint textures[2], uint32_t width, uint32_t height) {
    GL(glGenTextures(2, textures));

    for (int i = 0; i < 2; i++) {
        GL(glBindTexture(GL_TEXTURE_2D, textures[i]));
        GL(glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE));
        GL(glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE));
        GL(glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR));
        GL(glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR));
        GL(glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, (GLsizei) width, (GLsizei) height));
    }
    GL(glBindTexture(GL_TEXTURE_2D, 0));
}

void deleteTextures(GLuint textures[2]) {
    if (textures[0] != 0 || textures[1] != 0) {
        GL(glDeleteTextures(2, textures));
    }
    textures[0] = textures[1] = 0;
}

// Fills the foveated encoding fields of `config` from the server settings. Never throws: invalid
// settings disable foveation.
void readFoveationSettings(AlvrStreamConfig &config) {
    config.enable_foveation = false;

    const json video = CTX.settings.is_object() ? CTX.settings.value("video", json()) : json();
    if (!video.is_object()) {
        error("settings_json doesn't have a video object");
        return;
    }
    const json foveation = video.value("foveated_encoding", json());
    if (foveation.is_null()) {
        error("settings_json doesn't have a video.foveated_encoding key");
        return;
    }
    info("settings_json.video.foveated_encoding is %s", foveation.dump().c_str());

    // Foveated encoding would be a "Enabled": {Object} or "Disabled" String
    if (foveation.is_string()) {
        info("foveated_encoding is Disabled");
        return;
    }
    try {
        const auto &enabled = foveation.at("Enabled");
        config.foveation_center_size_x = enabled.at("center_size_x").get<float>();
        config.foveation_center_size_y = enabled.at("center_size_y").get<float>();
        config.foveation_center_shift_x = enabled.at("center_shift_x").get<float>();
        config.foveation_center_shift_y = enabled.at("center_shift_y").get<float>();
        config.foveation_edge_ratio_x = enabled.at("edge_ratio_x").get<float>();
        config.foveation_edge_ratio_y = enabled.at("edge_ratio_y").get<float>();
        config.enable_foveation = true;
    } catch (const json::exception &e) {
        error("Invalid foveated_encoding settings, disabling foveation: %s", e.what());
    }
}

// (Re)creates the stream textures and the ALVR stream renderer for the current GL context.
void startStreamRenderer() {
    deleteTextures(CTX.streamTextures);
    createTextures(CTX.streamTextures, CTX.streamViewWidth, CTX.streamViewHeight);

    const uint32_t *textureHandles[2] = {&CTX.streamTextures[0], &CTX.streamTextures[1]};

    AlvrStreamConfig config = {};
    config.view_resolution_width = CTX.streamViewWidth;
    config.view_resolution_height = CTX.streamViewHeight;
    config.swapchain_textures = textureHandles;
    config.swapchain_length = 1;
    readFoveationSettings(config);
    config.enable_upscaling = false;

    info("Stream renderer: %ux%u, foveation %d",
         CTX.streamViewWidth,
         CTX.streamViewHeight,
         (int) config.enable_foveation);

    ALVR_GL(alvr_start_stream_opengl(config));
}

// Returns `video[key]` as T, or `fallback` if it is missing or has the wrong type.
template <typename T> T videoSetting(const json &video, const char *key, T fallback) {
    try {
        return video.value(key, fallback);
    } catch (const json::exception &e) {
        error("Invalid video.%s setting: %s", key, e.what());
        return fallback;
    }
}

void createDecoder(AlvrCodec codec) {
    const json video =
        CTX.settings.is_object() ? CTX.settings.value("video", json::object()) : json::object();

    AlvrDecoderConfig config = {};
    config.codec = codec;
    config.force_software_decoder = videoSetting(video, "force_software_decoder", false);
    config.max_buffering_frames = videoSetting(video, "max_buffering_frames", 2.0f);
    config.buffering_history_weight = videoSetting(video, "buffering_history_weight", 0.9f);

    // mediacodec_extra_options: [[key, {"ty": "Int32", "value": "..."}], ...]
    std::vector<std::string> keys;
    std::vector<std::string> stringValues;
    std::vector<AlvrMediacodecOption> options;
    const json extraOptions =
        video.is_object() ? video.value("mediacodec_extra_options", json()) : json();
    if (extraOptions.is_array()) {
        keys.reserve(extraOptions.size());
        stringValues.reserve(extraOptions.size());
        for (const auto &entry : extraOptions) {
            try {
                AlvrMediacodecOption option = {};
                keys.push_back(entry.at(0).get<std::string>());
                option.key = keys.back().c_str();

                const auto ty = entry.at(1).at("ty").get<std::string>();
                const auto value = entry.at(1).at("value").get<std::string>();
                if (ty == "Float") {
                    option.ty = ALVR_MEDIACODEC_PROP_TYPE_FLOAT;
                    option.value.float_ = std::stof(value);
                } else if (ty == "Int32") {
                    option.ty = ALVR_MEDIACODEC_PROP_TYPE_INT32;
                    option.value.int32 = std::stoi(value);
                } else if (ty == "Int64") {
                    option.ty = ALVR_MEDIACODEC_PROP_TYPE_INT64;
                    option.value.int64 = std::stoll(value);
                } else {
                    option.ty = ALVR_MEDIACODEC_PROP_TYPE_STRING;
                    stringValues.push_back(value);
                    option.value.string = stringValues.back().c_str();
                }
                options.push_back(option);
            } catch (const std::exception &e) {
                error("Skipping invalid mediacodec option %s: %s", entry.dump().c_str(), e.what());
            }
        }
    }
    config.options = options.data();
    config.options_count = options.size();

    std::vector<uint8_t> configBuffer(alvr_get_decoder_config(nullptr));
    alvr_get_decoder_config((char *) configBuffer.data());
    config.config_buffer = configBuffer.data();
    config.config_buffer_size = configBuffer.size();

    info("Creating decoder: codec %d, %zu mediacodec options, config %zu bytes",
         (int) codec,
         options.size(),
         configBuffer.size());
    alvr_create_decoder(config);
    CTX.decoderCreated = true;
}

extern "C" JNIEXPORT void JNICALL Java_viritualisres_phonevr_ALVRActivity_renderNative(JNIEnv *,
                                                                                       jobject) {
    try {
        if (CTX.renderingParamsChanged) {
            info("renderingParamsChanged, processing new params");
            uint8_t *buffer;
            int size;
            CardboardQrCode_getSavedDeviceParams(&buffer, &size);

            if (size == 0) {
                CardboardQrCode_destroy(buffer);
                return;
            }

            info("renderingParamsChanged, sending new params to alvr");
            if (CTX.lensDistortion) {
                CardboardLensDistortion_destroy(CTX.lensDistortion);
                CTX.lensDistortion = nullptr;
            }
            info("renderingParamsChanged, destroyed distortion");
            CTX.lensDistortion =
                CardboardLensDistortion_create(buffer, size, CTX.screenWidth, CTX.screenHeight);

            CardboardQrCode_destroy(buffer);
            buffer = nullptr;

            if (CTX.distortionRenderer) {
                CardboardDistortionRenderer_destroy(CTX.distortionRenderer);
                CTX.distortionRenderer = nullptr;
            }
            const CardboardOpenGlEsDistortionRendererConfig config{kGlTexture2D};
            CTX.distortionRenderer = CardboardOpenGlEs2DistortionRenderer_create(&config);

            for (int eye = 0; eye < 2; eye++) {
                CardboardMesh mesh;
                CardboardLensDistortion_getDistortionMesh(
                    CTX.lensDistortion, (CardboardEye) eye, &mesh);
                CardboardDistortionRenderer_setMesh(
                    CTX.distortionRenderer, &mesh, (CardboardEye) eye);

                float matrix[16] = {};
                CardboardLensDistortion_getEyeFromHeadMatrix(
                    CTX.lensDistortion, (CardboardEye) eye, matrix);
                CTX.eyeOffsets[eye] = matrix[12];
            }

            CTX.fovArr[kLeft] = getFov(kLeft);
            CTX.fovArr[kRight] = getFov(kRight);

            info("renderingParamsChanged, updating new view configs (FOV) to alvr");
            sendViewParams();
        }

        // Note: if GL context is recreated, old resources are already freed.
        if (CTX.renderingParamsChanged && !CTX.glContextRecreated) {
            info("Pausing ALVR since glContext is not recreated, deleting textures");
            ALVR_GL(alvr_pause_opengl());

            deleteTextures(CTX.lobbyTextures);
        }

        if (CTX.renderingParamsChanged || CTX.glContextRecreated) {
            info("Rebuilding, binding textures, Resuming ALVR since glContextRecreated %d, "
                 "renderingParamsChanged %d",
                 (int) CTX.glContextRecreated,
                 (int) CTX.renderingParamsChanged);
            if (CTX.glContextRecreated) {
                // The old textures belonged to the destroyed context.
                CTX.lobbyTextures[0] = CTX.lobbyTextures[1] = 0;
                CTX.streamTextures[0] = CTX.streamTextures[1] = 0;
            }
            createTextures(CTX.lobbyTextures, CTX.screenWidth / 2, CTX.screenHeight);

            const uint32_t *targetViews[2] = {&CTX.lobbyTextures[0], &CTX.lobbyTextures[1]};
            ALVR_GL(alvr_resume_opengl(CTX.screenWidth / 2, CTX.screenHeight, targetViews, 1));

            // alvr_pause_opengl() also drops the stream renderer.
            if (CTX.streaming) {
                startStreamRenderer();
            }

            CTX.renderingParamsChanged = false;
            CTX.glContextRecreated = false;
        }

        AlvrEvent event;
        while (alvr_poll_event(&event)) {
            if (event.tag == ALVR_EVENT_HUD_MESSAGE_UPDATED) {
                auto message_length = alvr_hud_message(nullptr);
                auto message_buffer = std::vector<char>(message_length);

                alvr_hud_message(&message_buffer[0]);
                info("ALVR Poll Event: HUD Message Update - %s", &message_buffer[0]);

                if (message_length > 0) {
                    ALVR_GL(alvr_update_hud_message_opengl(&message_buffer[0]));
                }
            } else if (event.tag == ALVR_EVENT_STREAMING_STARTED) {
                info("ALVR Poll Event: ALVR_EVENT_STREAMING_STARTED, generating and binding "
                     "textures...");
                auto config = event.STREAMING_STARTED;

                auto settings_len = alvr_get_settings_json(nullptr);
                auto settings_buffer = std::vector<char>(settings_len);
                alvr_get_settings_json(&settings_buffer[0]);

                infoLong("Got settings from ALVR Server", std::string(&settings_buffer[0]));
                // Don't throw: a failure here must not leave streaming half set up.
                CTX.settings = json::parse(&settings_buffer[0], nullptr, false);
                if (!CTX.settings.is_object()) {
                    error("Could not parse the server settings, using defaults");
                    CTX.settings = json::object();
                }

                // View params are only sent to the server while connected.
                sendViewParams();

                CTX.streamViewWidth = config.view_width;
                CTX.streamViewHeight = config.view_height;
                CTX.frameHeadOrientation = {0, 0, 0, 1};
                startStreamRenderer();

                info("ALVR Poll Event: ALVR_EVENT_STREAMING_STARTED, opengl stream started and "
                     "input Thread started...");
                // Assigning to a still-joinable std::thread calls std::terminate.
                stopInputThread();
                CTX.streaming = true;
                CTX.trackingRunning = true;
                CTX.inputThread = std::thread(inputThread);
            } else if (event.tag == ALVR_EVENT_STREAMING_STOPPED) {
                info("ALVR Poll Event: ALVR_EVENT_STREAMING_STOPPED, Waiting for inputThread to "
                     "join...");
                stopInputThread();
                CTX.streaming = false;

                alvr_destroy_decoder();
                CTX.decoderCreated = false;

                // Release the stream renderer (which references the stream textures) while
                // keeping the lobby renderer.
                ALVR_GL(alvr_pause_opengl());
                deleteTextures(CTX.lobbyTextures);
                deleteTextures(CTX.streamTextures);
                createTextures(CTX.lobbyTextures, CTX.screenWidth / 2, CTX.screenHeight);
                const uint32_t *targetViews[2] = {&CTX.lobbyTextures[0], &CTX.lobbyTextures[1]};
                ALVR_GL(alvr_resume_opengl(CTX.screenWidth / 2, CTX.screenHeight, targetViews, 1));

                info("ALVR Poll Event: ALVR_EVENT_STREAMING_STOPPED, Stream stopped deleted "
                     "textures.");
            } else if (event.tag == ALVR_EVENT_DECODER_CONFIG) {
                // Subsequent DecoderConfig events must be ignored until reconnection.
                if (!CTX.decoderCreated) {
                    createDecoder(event.DECODER_CONFIG.codec);
                }
            }
        }

        CardboardEyeTextureDescription viewsDescs[2] = {};
        for (auto &viewsDesc : viewsDescs) {
            viewsDesc.left_u = 0.0;
            viewsDesc.right_u = 1.0;
            viewsDesc.top_v = 1.0;
            viewsDesc.bottom_v = 0.0;
        }

        AlvrPose displayPose = getPose(GetBootTimeNano() + VSYNC_QUEUE_INTERVAL_NS);

        if (CTX.streaming) {
            uint64_t timestampNs = 0;
            void *streamHardwareBuffer = nullptr;

            // If there is no new frame, the previous one is rendered again (reprojected).
            if (alvr_get_frame(&timestampNs, &streamHardwareBuffer)) {
                AlvrViewParams frameViewParams[2] = {};
                alvr_report_compositor_start(timestampNs, frameViewParams);
                CTX.frameHeadOrientation = frameViewParams[0].pose.orientation;
            } else {
                streamHardwareBuffer = nullptr;
            }

            // Rotation from the head orientation the frame was rendered with to the one it
            // will be displayed with.
            AlvrQuat reprojection =
                alvr_rotation_delta(CTX.frameHeadOrientation, displayPose.orientation);
            AlvrStreamViewParams streamViewParams[2] = {};
            for (int eye = 0; eye < 2; eye++) {
                streamViewParams[eye].swapchain_index = 0;
                streamViewParams[eye].reprojection_rotation = reprojection;
                streamViewParams[eye].fov = CTX.fovArr[eye];
            }

            ALVR_GL(alvr_render_stream_opengl(streamHardwareBuffer, streamViewParams));
            waitForAlvrRendering();

            if (streamHardwareBuffer != nullptr) {
                alvr_report_submit(timestampNs, VSYNC_QUEUE_INTERVAL_NS);
            }

            viewsDescs[0].texture = CTX.streamTextures[0];
            viewsDescs[1].texture = CTX.streamTextures[1];
        } else {
            AlvrLobbyViewParams viewInputs[2] = {};
            for (int eye = 0; eye < 2; eye++) {
                float headToEye[3] = {CTX.eyeOffsets[eye], 0.0, 0.0};
                // offset head pos to Eye Position
                offsetPosWithQuat(
                    displayPose.orientation, headToEye, viewInputs[eye].pose.position);

                viewInputs[eye].swapchain_index = 0;
                viewInputs[eye].pose.orientation = displayPose.orientation;
                viewInputs[eye].fov = CTX.fovArr[eye];
            }
            ALVR_GL(alvr_render_lobby_opengl(viewInputs, true));
            waitForAlvrRendering();

            viewsDescs[0].texture = CTX.lobbyTextures[0];
            viewsDescs[1].texture = CTX.lobbyTextures[1];
        }

        CardboardDistortionRenderer_renderEyeToDisplay(CTX.distortionRenderer,
                                                       0,
                                                       0,
                                                       0,
                                                       CTX.screenWidth,
                                                       CTX.screenHeight,
                                                       &viewsDescs[0],
                                                       &viewsDescs[1]);
    } catch (const json::exception &e) {
        error("json exception: %s", e.what());
    }
}

extern "C" JNIEXPORT void JNICALL
Java_viritualisres_phonevr_ALVRActivity_switchViewerNative(JNIEnv *, jobject) {
    CardboardQrCode_scanQrCodeAndSaveDeviceParams();
}
