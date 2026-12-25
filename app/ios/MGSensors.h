#import <Foundation/Foundation.h>

#include "megler.h"

/*
 * The device's sensors for an app's SensorManager and ASensorManager (megler_sensor_host), on CoreMotion: the
 * accelerometer, the gravity and the acceleration without it (device motion), the gyroscope and the magnetometer, where
 * the device has them. CoreMotion's axes and signs are the ones megler.h asks for (x to the right, y up, z out of the
 * screen, the device held upright; -1 g on z lying face up); the gyroscope's radians a second become degrees.
 */
megler_sensor_host MGSensorHost(void);
