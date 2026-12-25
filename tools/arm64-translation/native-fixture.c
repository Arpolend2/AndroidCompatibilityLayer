#include <android/log.h>
#include <android/native_activity.h>

#ifdef MEGLER_TEST_PLAYER_CONTROLS
#include <android/input.h>
#include <android/keycodes.h>

static AInputQueue* input;

static void queue_created(ANativeActivity* activity, AInputQueue* queue)
{
    (void)activity;
    input = queue;
}

static void window_created(ANativeActivity* activity, ANativeWindow* window)
{
    (void)activity;
    if (ANativeWindow_getWidth(window) == 400 && ANativeWindow_getHeight(window) == 280)
        __android_log_write(ANDROID_LOG_INFO, "MeglerArm64Probe", "ARM64 window resized");
}

static void pause_activity(ANativeActivity* activity)
{
    AInputEvent* event;
    int touch = 0, back = 0;
    (void)activity;
    while (input && AInputQueue_getEvent(input, &event) == 0) {
        if (AInputEvent_getType(event) == AINPUT_EVENT_TYPE_MOTION)
            touch |= AMotionEvent_getAction(event) == AMOTION_EVENT_ACTION_DOWN &&
                     AMotionEvent_getPointerId(event, 0) == 3 &&
                     AMotionEvent_getX(event, 0) == 31.25f && AMotionEvent_getY(event, 0) == 54.5f;
        if (AInputEvent_getType(event) == AINPUT_EVENT_TYPE_KEY)
            back |= AKeyEvent_getAction(event) == AKEY_EVENT_ACTION_DOWN && AKeyEvent_getKeyCode(event) == AKEYCODE_BACK;
        AInputQueue_finishEvent(input, event, 1);
    }
    if (touch && back)
        __android_log_write(ANDROID_LOG_INFO, "MeglerArm64Probe", "ARM64 pause, touch coordinates and Back received");
}

static void focus_changed(ANativeActivity* activity, int focused)
{
    (void)activity;
    if (!focused)
        __android_log_write(ANDROID_LOG_INFO, "MeglerArm64Probe", "ARM64 focus lost");
}

static void destroyed(ANativeActivity* activity)
{
    (void)activity;
    __android_log_write(ANDROID_LOG_INFO, "MeglerArm64Probe", "ARM64 destroyed");
}
#endif

#ifdef MEGLER_TEST_PROCESS_FORK
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

static volatile int process_value = 42;

static int test_process_fork(const char* directory)
{
    unsigned char byte;
    const pid_t parent = getpid();
    const int fd = open("/data/app/org.megler.test.arm64bridge-1/base.apk", O_RDONLY);
    if (fd < 0 || read(fd, &byte, 1) != 1 || byte != 'P') return 1;
    int channel[2];
    if (pipe(channel) || write(channel[1], "x", 1) != 1) return 7;
    void* shared = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (shared == MAP_FAILED) return 8;
    const pid_t unsupported = fork();
    if (unsupported == 0) _exit(25);
    if (unsupported > 0) {
        waitpid(unsupported, NULL, 0);
        return 8;
    }
    if (errno != EOPNOTSUPP || munmap(shared, 4096)) return 8;

    char filename[512];
    if (!directory || snprintf(filename, sizeof(filename), "%s/fork-offset.tmp", directory) >= (int)sizeof(filename)) return 10;
    const int output = open(filename, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (output < 0 || write(output, "p", 1) != 1) return 10;

    const pid_t child = fork();
    if (child == 0) {
        process_value = 7;
        if (getpid() == parent || getppid() != parent || syscall(__NR_gettid) != getpid()) _exit(21);
        if (read(channel[0], &byte, 1) != -1 || errno != EOPNOTSUPP || close(channel[0]) || close(channel[1])) _exit(26);
        usleep(20000);
        if (read(fd, &byte, 1) != 1 || byte != 'K' || close(fd) != 0) _exit(22);
        if (write(output, "c", 1) != 1 || close(output)) _exit(27);
        _exit(37);
    }
    if (child <= 0) return 2;
    int status = 0;
    if (waitpid(child, &status, WNOHANG) != 0) return 9;
    if (waitpid(child, &status, 0) != child || !WIFEXITED(status) || WEXITSTATUS(status) != 37) return 3;
    if (process_value != 42 || read(fd, &byte, 1) != 1 || byte != 3 || close(fd) != 0) return 4;
    if (read(channel[0], &byte, 1) != 1 || byte != 'x' || close(channel[0]) || close(channel[1])) return 7;
    if (waitpid(child, &status, WNOHANG) != -1 || errno != ECHILD) return 5;
    if (write(output, "P", 1) != 1 || close(output)) return 10;
    const int result_file = open(filename, O_RDONLY);
    char offsets[3];
    if (result_file < 0 || read(result_file, offsets, sizeof(offsets)) != sizeof(offsets) || close(result_file) ||
        offsets[0] != 'p' || offsets[1] != 'c' || offsets[2] != 'P' || unlink(filename)) return 10;

    const pid_t raw_child = syscall(__NR_clone, 17, 0, 0, 0, 0); /* SIGCHLD, fork-style clone */
    if (raw_child == 0) {
        if (syscall(__NR_getppid) != parent) _exit(23);
        syscall(__NR_exit_group, 19);
        _exit(24);
    }
    if (raw_child <= 0 || syscall(__NR_wait4, raw_child, &status, 0, 0) != raw_child ||
        !WIFEXITED(status) || WEXITSTATUS(status) != 19) return 6;
    return 0;
}
#endif

void ANativeActivity_onCreate(ANativeActivity* activity, void* saved_state, size_t saved_size)
{
    (void)saved_state;
    (void)saved_size;
    __android_log_write(ANDROID_LOG_INFO, "MeglerArm64Probe", "ARM64 NativeActivity entered");
#ifdef MEGLER_TEST_PROCESS_FORK
    const int error = test_process_fork(activity->internalDataPath);
    if (error != 0)
        __android_log_print(ANDROID_LOG_ERROR, "MeglerArm64Probe", "ARM64 fork stage %d failed (errno %d)", error, errno);
    else
        __android_log_write(ANDROID_LOG_INFO, "MeglerArm64Probe", "ARM64 fork, inherited descriptor and wait passed");
#endif
#ifdef MEGLER_TEST_PLAYER_CONTROLS
    activity->callbacks->onInputQueueCreated = queue_created;
    activity->callbacks->onNativeWindowCreated = window_created;
    activity->callbacks->onPause = pause_activity;
    activity->callbacks->onWindowFocusChanged = focus_changed;
    activity->callbacks->onDestroy = destroyed;
#else
    ANativeActivity_finish(activity);
#endif
}
