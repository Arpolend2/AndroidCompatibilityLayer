#ifndef MG_STORE_IDLE_H
#define MG_STORE_IDLE_H

#include <stdbool.h>

bool mg_store_activity_enter(void);
bool mg_store_notification_tracking_enabled(void);
void mg_store_activity_leave(void);

#endif
