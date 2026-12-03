#ifndef ACL_STANDALONE_BACKGROUND_H
#define ACL_STANDALONE_BACKGROUND_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef void (*standalone_background_completion)(void *user, bool success);
void standalone_background_natives(bool enabled, void *user, standalone_background_completion completion);
typedef void (*standalone_alarm_wake_request)(void *user, int64_t deadline);
void standalone_alarm_wake_host(void *user, standalone_alarm_wake_request request);
bool standalone_background_instance_matches(const char *application_id, const char *instance_id);
#ifdef __cplusplus
}
int runStandaloneBackground(int argc, char **argv);
#endif

#endif
