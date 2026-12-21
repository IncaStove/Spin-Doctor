// SPDX-License-Identifier: GPL-2.0-or-later
#include <jni.h>
#include <android/bitmap.h>
#include <android/log.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "libretro.h"
#include "touch_pointer.h"
#include "guest_screen.h"

#define MAX_SIDE 1024
#define MAX_AUDIO 8192

static char home[4096], content[4096];
static enum retro_pixel_format pixel_format;
static retro_keyboard_event_t keyboard;
static uint32_t pixels[MAX_SIDE * MAX_SIDE];
static unsigned width, height;
static int16_t audio[MAX_AUDIO];
static size_t audio_count;
static double fps = 60;
static bool loaded;
static int16_t mouse_x, mouse_y, mouse_button;

static void log_message(enum retro_log_level level, const char *format, ...) {
    if (level < RETRO_LOG_WARN) return;
    va_list args;
    va_start(args, format);
    __android_log_vprint(ANDROID_LOG_WARN, "SpinDoctor", format, args);
    va_end(args);
}

static bool environment(unsigned command, void *data) {
    switch (command) {
        case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
        case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
            *(const char **)data = home;
            return true;
        case RETRO_ENVIRONMENT_GET_CAN_DUPE:
            *(bool *)data = true;
            return true;
        case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
            ((struct retro_log_callback *)data)->log = log_message;
            return true;
        case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
            pixel_format = *(enum retro_pixel_format *)data;
            return true;
        case RETRO_ENVIRONMENT_SET_KEYBOARD_CALLBACK:
            keyboard = ((struct retro_keyboard_callback *)data)->callback;
            return true;
        case RETRO_ENVIRONMENT_GET_VARIABLE: {
            static const struct retro_variable options[] = {
                {"dosbox_pure_machine", "svga_et4000"},
                {"dosbox_pure_sblaster_type", "sb16"},
                {"dosbox_pure_sblaster_conf", "A220 I7 D1 H5"},
                {"dosbox_pure_audiorate", "48000"},
                {"dosbox_pure_mouse_input", "virtual"},
            };
            struct retro_variable *variable = data;
            variable->value = NULL;
            for (size_t i = 0; i < sizeof(options) / sizeof(options[0]); i++) {
                if (strcmp(variable->key, options[i].key) == 0) {
                    variable->value = options[i].value;
                    return true;
                }
            }
            return false;
        }
        case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
            *(bool *)data = false;
            return true;
        case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO:
            fps = ((const struct retro_system_av_info *)data)->timing.fps;
            return true;
        case RETRO_ENVIRONMENT_SET_GEOMETRY:
            return true;
        default:
            return false;
    }
}

static void video(const void *data, unsigned w, unsigned h, size_t pitch) {
    if (!data || w > MAX_SIDE || h > MAX_SIDE) return;
    width = w;
    height = h;
    for (unsigned y = 0; y < h; y++) {
        const uint8_t *row = (const uint8_t *)data + y * pitch;
        uint32_t *dest = pixels + y * w;
        if (pixel_format == RETRO_PIXEL_FORMAT_XRGB8888) {
            const uint32_t *src = (const uint32_t *)row;
            for (unsigned x = 0; x < w; x++) {
                uint32_t p = src[x];
                dest[x] = 0xff000000u | (p & 0xff00u) | ((p >> 16) & 255u) | ((p & 255u) << 16);
            }
        } else {
            const uint16_t *src = (const uint16_t *)row;
            bool rgb565 = pixel_format == RETRO_PIXEL_FORMAT_RGB565;
            unsigned green_mask = rgb565 ? 63u : 31u;
            for (unsigned x = 0; x < w; x++) {
                unsigned p = src[x];
                unsigned r = ((p >> (rgb565 ? 11 : 10)) & 31u) * 255u / 31u;
                unsigned g = ((p >> 5) & green_mask) * 255u / green_mask;
                unsigned b = (p & 31u) * 255u / 31u;
                dest[x] = 0xff000000u | r | (g << 8) | (b << 16);
            }
        }
    }
}

static size_t audio_batch(const int16_t *data, size_t frames) {
    size_t samples = frames * 2;
    if (samples <= MAX_AUDIO - audio_count) {
        memcpy(audio + audio_count, data, samples * sizeof(*data));
        audio_count += samples;
    }
    return frames;
}

static void audio_sample(int16_t left, int16_t right) {
    int16_t samples[] = {left, right};
    audio_batch(samples, 1);
}

static void input_poll(void) {}

static int16_t input_state(unsigned port, unsigned device, unsigned index, unsigned id) {
    (void)index;
    if (port != 0 || device != RETRO_DEVICE_MOUSE) return 0;
    switch (id) {
        case RETRO_DEVICE_ID_MOUSE_X: return mouse_x;
        case RETRO_DEVICE_ID_MOUSE_Y: return mouse_y;
        case RETRO_DEVICE_ID_MOUSE_LEFT: return mouse_button;
        default: return 0;
    }
}

JNIEXPORT jboolean JNICALL Java_org_spindoctor_MainActivity_openCore(JNIEnv *env, jclass cls, jstring directory) {
    const char *path = (*env)->GetStringUTFChars(env, directory, NULL);
    if (!path) return false;
    int length = snprintf(content, sizeof(content), "%s/SpinDoctor.dosz", path);
    snprintf(home, sizeof(home), "%s", path);
    (*env)->ReleaseStringUTFChars(env, directory, path);
    if (length < 0 || (size_t)length >= sizeof(content)) return false;
    keyboard = NULL;
    width = height = 0;
    fps = 60;
    retro_set_environment(environment);
    retro_set_video_refresh(video);
    retro_set_audio_sample(audio_sample);
    retro_set_audio_sample_batch(audio_batch);
    retro_set_input_poll(input_poll);
    retro_set_input_state(input_state);
    retro_init();
    struct retro_game_info game = { .path = content };
    loaded = retro_load_game(&game);
    if (loaded) {
        struct retro_system_av_info av;
        retro_get_system_av_info(&av);
        fps = av.timing.fps;
    } else {
        retro_deinit();
    }
    return loaded;
}

JNIEXPORT jlong JNICALL Java_org_spindoctor_MainActivity_runFrame(JNIEnv *env, jclass cls, jint dx, jint dy, jboolean click) {
    mouse_x = (int16_t)dx;
    mouse_y = (int16_t)dy;
    mouse_button = click;
    audio_count = 0;
    retro_run();
    unsigned rate = fps > 35 && fps < 160 ? (unsigned)(fps * 1000) : 60000;
    return ((jlong)rate << 32) | (width << 16) | height;
}

JNIEXPORT void JNICALL Java_org_spindoctor_MainActivity_copyVideo(JNIEnv *env, jclass cls, jobject bitmap) {
    void *target;
    AndroidBitmapInfo info;
    if (AndroidBitmap_getInfo(env, bitmap, &info) != ANDROID_BITMAP_RESULT_SUCCESS ||
        info.width != width || info.height != height ||
        AndroidBitmap_lockPixels(env, bitmap, &target) != ANDROID_BITMAP_RESULT_SUCCESS) return;
    for (unsigned y = 0; y < height; y++)
        memcpy((uint8_t *)target + y * info.stride, pixels + y * width, width * 4);
    AndroidBitmap_unlockPixels(env, bitmap);
}

JNIEXPORT jint JNICALL Java_org_spindoctor_MainActivity_copyAudio(JNIEnv *env, jclass cls, jshortArray buffer) {
    if (audio_count) (*env)->SetShortArrayRegion(env, buffer, 0, (jsize)audio_count, audio);
    return (jint)audio_count;
}

JNIEXPORT void JNICALL Java_org_spindoctor_MainActivity_key(JNIEnv *env, jclass cls, jint code, jboolean down) {
    if (keyboard) keyboard(down, (unsigned)code, 0, 0);
}

JNIEXPORT void JNICALL Java_org_spindoctor_MainActivity_closeCore(JNIEnv *env, jclass cls) {
    if (!loaded) return;
    retro_unload_game();
    retro_deinit();
    loaded = false;
}

#define MAX_STATE_SIZE (64 * 1024 * 1024)

JNIEXPORT jbyteArray JNICALL Java_org_spindoctor_MainActivity_saveCore(JNIEnv *env, jclass cls) {
    if (!loaded) return NULL;
    size_t size = retro_serialize_size();
    if (!size || size > MAX_STATE_SIZE) return NULL;
    jbyteArray state = (*env)->NewByteArray(env, (jsize)size);
    if (!state) return NULL;

    jbyte *bytes = (*env)->GetByteArrayElements(env, state, NULL);
    if (!bytes) return NULL;
    bool saved = retro_serialize(bytes, size);
    (*env)->ReleaseByteArrayElements(env, state, bytes, saved ? 0 : JNI_ABORT);
    return saved ? state : NULL;
}

JNIEXPORT jboolean JNICALL Java_org_spindoctor_MainActivity_loadCore(JNIEnv *env, jclass cls, jbyteArray state) {
    if (!loaded || !state) return false;
    jsize size = (*env)->GetArrayLength(env, state);
    if (size <= 0 || size > MAX_STATE_SIZE) return false;
    jbyte *bytes = (*env)->GetByteArrayElements(env, state, NULL);
    if (!bytes) return false;

    bool restored = retro_unserialize(bytes, (size_t)size);
    (*env)->ReleaseByteArrayElements(env, state, bytes, JNI_ABORT);
    return restored;
}

JNIEXPORT void JNICALL Java_org_spindoctor_MainActivity_resetCore(JNIEnv *env, jclass cls) {
    if (!loaded) return;
    width = height = 0;
    retro_reset();
}

JNIEXPORT jboolean JNICALL Java_org_spindoctor_MainActivity_onTitleScreen(JNIEnv *env, jclass cls) {
    if (width != 640 || height != 480) return false;

    // Stable pixels in the original title art, clear of the cursor and any animation.
    static const struct { unsigned x, y; uint32_t rgb; } samples[] = {
        {17, 23, 0x9a3030}, {143, 141, 0xdfdfdf}, {417, 97, 0x141414},
        {512, 282, 0x242034}, {532, 444, 0x384979}, {180, 431, 0x202020},
        {268, 44, 0x1c2045}, {32, 391, 0x100c0c}
    };
    unsigned matches = 0;
    for (unsigned i = 0; i < sizeof(samples) / sizeof(samples[0]); i++) {
        if ((pixels[samples[i].y * width + samples[i].x] & 0xffffffu) == samples[i].rgb)
            matches++;
    }
    return matches >= 6;
}

JNIEXPORT jint JNICALL Java_org_spindoctor_MainActivity_menuPointer(JNIEnv *env, jclass cls, jint last_x, jint last_y) {
    struct spin_pointer_position position = {last_x, last_y};
    if (!width || !height || !find_arrow(pixels, width, height, &position)) return -1;
    return (position.x << 16) | position.y;
}

JNIEXPORT jboolean JNICALL Java_org_spindoctor_MainActivity_onOptionsScreen(JNIEnv *env, jclass cls) {
    return spin_options_screen(pixels, width, height);
}

JNIEXPORT jint JNICALL Java_org_spindoctor_MainActivity_pointerStep(JNIEnv *env, jclass cls, jint delta) {
    return pointer_step(delta);
}
