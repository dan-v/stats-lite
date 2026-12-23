// Preferences: the config in the user's defaults, and starting at login.
#import <Foundation/Foundation.h>
#include "config.h"

void preferences_load(config_t *c);
void preferences_save(const config_t *c);

BOOL login_item_enabled(void);
NSString *login_item_set(BOOL enabled);  // nil, or what went wrong and what to do about it
