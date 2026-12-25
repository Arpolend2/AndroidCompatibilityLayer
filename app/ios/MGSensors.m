#import "MGSensors.h"

#import <CoreMotion/CoreMotion.h>

#import "MGCore.h"

static CMMotionManager *g_motion;
static NSOperationQueue *g_queue;
/* The interval each kind was started at, in seconds; 0 when stopped. Read and written on the main thread. */
static double g_interval[12];

/* Made once, on whichever thread asks first: the app's own may (list), which must not wait for the main thread. */
static void motion_make(void)
{
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        g_motion = [[CMMotionManager alloc] init];
        g_queue = [[NSOperationQueue alloc] init];
        g_queue.maxConcurrentOperationCount = 1;
    });
}

/* A reading to the core, with CoreMotion's time (seconds since the device started) as now's. */
static void push(int kind, int accuracy, double a, double b, double c, double d)
{
    megler_sensor_sample s;
    memset(&s, 0, sizeof(s));
    s.kind = kind;
    s.accuracy = accuracy;
    s.values[0] = a;
    s.values[1] = b;
    s.values[2] = c;
    s.values[3] = d;
    s.time_ns = 0;
    MGCALL1(megler_sensor_push, &s);
}

static int s_list(void *user, megler_sensor_info *info, int max)
{
    __block int n = 0;
    void (^look)(void) = ^{
        void (^add)(int, const char *, double, double) = ^(int kind, const char *name, double range, double resolution) {
            if (n >= max) return;
            memset(&info[n], 0, sizeof(info[n]));
            info[n].kind = kind;
            strlcpy(info[n].name, name, sizeof(info[n].name));
            strlcpy(info[n].vendor, "Apple", sizeof(info[n].vendor));
            info[n].min_interval_ms = 10;
            info[n].max_range = range;
            info[n].resolution = resolution;
            n++;
        };
        if (g_motion.accelerometerAvailable) add(MEGLER_SENSOR_ACCELEROMETER, "Accelerometer", 8, 0.001);
        if (g_motion.deviceMotionAvailable) {
            add(MEGLER_SENSOR_GRAVITY, "Gravity (device motion)", 1, 0.001);
            add(MEGLER_SENSOR_LINEAR_ACCELERATION, "Linear acceleration (device motion)", 8, 0.001);
        }
        if (g_motion.gyroAvailable) add(MEGLER_SENSOR_GYROMETER, "Gyroscope", 2000, 0.01);
        if (g_motion.magnetometerAvailable) add(MEGLER_SENSOR_MAGNETOMETER, "Magnetometer", 2000, 0.1);
    };
    motion_make();
    look();
    MGLog(@"sensors: %d of the device's for the app", n);
    return n;
}

/*
 * Device motion serves three kinds: the gravity, the acceleration without it, and the gyroscope's rates -- its rotationRate
 * has the gyroscope's bias taken out, which CMGyroData's raw rates have not (the iPad 2's first raw reading, lying still:
 * -26 rad/s about x). Started at the shortest of their intervals, while any is wanted.
 */
static void motion_again(void)
{
    double want = 0;
    int kinds[3] = { MEGLER_SENSOR_GRAVITY, MEGLER_SENSOR_LINEAR_ACCELERATION, MEGLER_SENSOR_GYROMETER }, i;
    for (i = 0; i < 3; i++)
        if (g_interval[kinds[i]] && (!want || g_interval[kinds[i]] < want)) want = g_interval[kinds[i]];
    if (!want) {
        [g_motion stopDeviceMotionUpdates];
        return;
    }
    g_motion.deviceMotionUpdateInterval = want;
    if (g_motion.deviceMotionActive) return;
    [g_motion startDeviceMotionUpdatesToQueue:g_queue
                                  withHandler:^(CMDeviceMotion *m, NSError *e) {
                                      const double deg = 180.0 / M_PI;
                                      if (!m) return;
                                      if (g_interval[MEGLER_SENSOR_GRAVITY])
                                          push(MEGLER_SENSOR_GRAVITY, MEGLER_SENSOR_ACCURACY_UNKNOWN, m.gravity.x, m.gravity.y, m.gravity.z, 0);
                                      if (g_interval[MEGLER_SENSOR_LINEAR_ACCELERATION])
                                          push(MEGLER_SENSOR_LINEAR_ACCELERATION, MEGLER_SENSOR_ACCURACY_UNKNOWN, m.userAcceleration.x,
                                               m.userAcceleration.y, m.userAcceleration.z, 0);
                                      if (g_interval[MEGLER_SENSOR_GYROMETER])
                                          push(MEGLER_SENSOR_GYROMETER, MEGLER_SENSOR_ACCURACY_UNKNOWN, m.rotationRate.x * deg, m.rotationRate.y * deg,
                                               m.rotationRate.z * deg, 0);
                                  }];
}

static void s_start(void *user, int kind, int interval_ms)
{
    double every = (interval_ms < 10 ? 10 : interval_ms) / 1000.0;
    dispatch_async(dispatch_get_main_queue(), ^{
        if (kind <= 0 || kind >= (int)(sizeof(g_interval) / sizeof(g_interval[0]))) return;
        motion_make();
        g_interval[kind] = every;
        switch (kind) {
        case MEGLER_SENSOR_ACCELEROMETER:
            g_motion.accelerometerUpdateInterval = every;
            if (!g_motion.accelerometerActive)
                [g_motion startAccelerometerUpdatesToQueue:g_queue
                                               withHandler:^(CMAccelerometerData *d, NSError *e) {
                                                   if (d) push(MEGLER_SENSOR_ACCELEROMETER, MEGLER_SENSOR_ACCURACY_UNKNOWN, d.acceleration.x,
                                                               d.acceleration.y, d.acceleration.z, 0);
                                               }];
            break;
        case MEGLER_SENSOR_GYROMETER:
            if (g_motion.deviceMotionAvailable) {
                motion_again();
                break;
            }
            g_motion.gyroUpdateInterval = every;
            if (!g_motion.gyroActive)
                [g_motion startGyroUpdatesToQueue:g_queue
                                      withHandler:^(CMGyroData *d, NSError *e) {
                                          const double deg = 180.0 / M_PI;
                                          if (d) push(MEGLER_SENSOR_GYROMETER, MEGLER_SENSOR_ACCURACY_UNKNOWN, d.rotationRate.x * deg,
                                                      d.rotationRate.y * deg, d.rotationRate.z * deg, 0);
                                      }];
            break;
        case MEGLER_SENSOR_MAGNETOMETER:
            g_motion.magnetometerUpdateInterval = every;
            if (!g_motion.magnetometerActive)
                [g_motion startMagnetometerUpdatesToQueue:g_queue
                                              withHandler:^(CMMagnetometerData *d, NSError *e) {
                                                  if (d) push(MEGLER_SENSOR_MAGNETOMETER, MEGLER_SENSOR_ACCURACY_UNKNOWN, d.magneticField.x,
                                                              d.magneticField.y, d.magneticField.z, 0);
                                              }];
            break;
        case MEGLER_SENSOR_GRAVITY:
        case MEGLER_SENSOR_LINEAR_ACCELERATION:
            motion_again();
            break;
        default:
            g_interval[kind] = 0;
            return;
        }
        MGLog(@"sensors: %d started, every %.0f ms", kind, every * 1000);
    });
}

static void s_stop(void *user, int kind)
{
    dispatch_async(dispatch_get_main_queue(), ^{
        if (kind <= 0 || kind >= (int)(sizeof(g_interval) / sizeof(g_interval[0])) || !g_motion) return;
        g_interval[kind] = 0;
        switch (kind) {
        case MEGLER_SENSOR_ACCELEROMETER: [g_motion stopAccelerometerUpdates]; break;
        case MEGLER_SENSOR_GYROMETER:
            if (g_motion.deviceMotionAvailable) motion_again();
            else [g_motion stopGyroUpdates];
            break;
        case MEGLER_SENSOR_MAGNETOMETER: [g_motion stopMagnetometerUpdates]; break;
        case MEGLER_SENSOR_GRAVITY:
        case MEGLER_SENSOR_LINEAR_ACCELERATION: motion_again(); break;
        default: break;
        }
    });
}

megler_sensor_host MGSensorHost(void)
{
    megler_sensor_host h;
    memset(&h, 0, sizeof(h));
    h.list = s_list;
    h.start = s_start;
    h.stop = s_stop;
    return h;
}
