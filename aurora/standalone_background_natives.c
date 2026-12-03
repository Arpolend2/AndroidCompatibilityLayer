#include "standalone_background.h"
#include "../core/src/dvm/mg_dvm.h"
#include <string.h>
#include <pthread.h>

static bool task_enabled, registered;
static void *task_user;
static standalone_background_completion task_complete;
static void *wake_user;
static standalone_alarm_wake_request wake_request;
static pthread_mutex_t wake_lock = PTHREAD_MUTEX_INITIALIZER;

bool standalone_background_instance_matches(const char *application_id, const char *instance_id)
{
    return application_id && application_id[0] && instance_id &&
           (!instance_id[0] || strcmp(application_id, instance_id) == 0);
}

static void enabled(mg_jcall *call) { call->ret.i = task_enabled; }
static void complete(mg_jcall *call)
{
    if (!task_enabled || !task_complete) {
        mg_err("ACL background: task completion without native task owner");
        return;
    }
    task_complete(task_user, call->args[0].i != 0);
}
static void request_wake(mg_jcall *call)
{
    const int64_t deadline = call->args[0].j;
    call->ret.i = 0;
    if (deadline < -1) {
        mg_err("ACL background: invalid alarm wake deadline");
        return;
    }
    pthread_mutex_lock(&wake_lock);
    if (!task_enabled && wake_request) {
        wake_request(wake_user, deadline);
        call->ret.i = 1;
    }
    pthread_mutex_unlock(&wake_lock);
}
static const mg_jhle natives[] = {
    {"megler/StandaloneBackgroundDelivery", "enabled", "()Z", enabled},
    {"megler/StandaloneBackgroundDelivery", "complete", "(Z)V", complete},
    {"megler/StandaloneBackgroundDelivery", "requestAlarmWake", "(J)Z", request_wake},
    {NULL, NULL, NULL, NULL}
};

void standalone_alarm_wake_host(void *user, standalone_alarm_wake_request request)
{
    pthread_mutex_lock(&wake_lock);
    wake_user = user;
    wake_request = request;
    pthread_mutex_unlock(&wake_lock);
}

void standalone_background_natives(bool value, void *user, standalone_background_completion completion)
{
    task_enabled = value;
    task_user = user;
    task_complete = completion;
    if (!registered) {
        mg_dvm_register(natives);
        registered = true;
    }
}
