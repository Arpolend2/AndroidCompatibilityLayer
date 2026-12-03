#include "../standalone_background.h"
#include "../../core/src/dvm/mg_dvm.h"
#include <assert.h>
#include <string.h>

static const mg_jhle *table;
static int registrations, errors, completions;
static bool result;
static int owner;
static int wake_requests;
static int64_t wake_deadline;

void mg_dvm_register(const mg_jhle *value) { table = value; ++registrations; }
void mg_log(int level, const char *format, ...) { (void) format; if (level == MG_LOG_ERROR) ++errors; }
static void completed(void *user, bool success) {
    assert(user == &owner);
    result = success;
    ++completions;
}
static void wake(void *user, int64_t deadline) {
    assert(user == &owner);
    ++wake_requests;
    wake_deadline = deadline;
}

int main(void)
{
    const char *application_id = "ru.androidcompatibilitylayer.Android0123456789abcdef01234567";
    assert(standalone_background_instance_matches(application_id, ""));
    assert(standalone_background_instance_matches(application_id, application_id));
    assert(!standalone_background_instance_matches(application_id, "ru.androidcompatibilitylayer.appmanager"));
    assert(!standalone_background_instance_matches(application_id,
        "ru.androidcompatibilitylayer.Android0123456789abcdef01234567.instance_1"));
    assert(!standalone_background_instance_matches(application_id, NULL));

    standalone_background_natives(false, NULL, NULL);
    assert(table && registrations == 1);
    assert(strcmp(table[0].cls, "megler/StandaloneBackgroundDelivery") == 0);
    assert(strcmp(table[0].sig, "()Z") == 0 && strcmp(table[1].sig, "(Z)V") == 0);
    mg_jcall call = {0};
    mg_jvalue argument = {0};
    call.args = &argument;
    table[0].fn(&call);
    assert(call.ret.i == 0);
    table[1].fn(&call);
    assert(errors == 1 && completions == 0);
    standalone_background_natives(true, &owner, completed);
    table[0].fn(&call);
    assert(call.ret.i == 1 && registrations == 1);
    argument.i = 1;
    table[1].fn(&call);
    assert(result && completions == 1);
    argument.i = 0;
    table[1].fn(&call);
    assert(!result && completions == 2);
    standalone_background_natives(false, NULL, NULL);
    table[1].fn(&call);
    assert(errors == 2 && completions == 2);
    standalone_alarm_wake_host(&owner, wake);
    assert(strcmp(table[2].sig, "(J)Z") == 0);
    argument.j = INT64_C(1099511627776);
    table[2].fn(&call);
    assert(call.ret.i == 1 && wake_requests == 1 && wake_deadline == argument.j);
    argument.j = -1;
    table[2].fn(&call);
    assert(wake_requests == 2 && wake_deadline == -1);
    argument.j = -2;
    table[2].fn(&call);
    assert(call.ret.i == 0 && wake_requests == 2 && errors == 3);
    standalone_background_natives(true, &owner, completed);
    argument.j = 30000;
    table[2].fn(&call);
    assert(call.ret.i == 0 && wake_requests == 2);
    standalone_background_natives(false, NULL, NULL);
    standalone_alarm_wake_host(NULL, NULL);
    table[2].fn(&call);
    assert(call.ret.i == 0 && wake_requests == 2 && registrations == 1);
    return 0;
}
