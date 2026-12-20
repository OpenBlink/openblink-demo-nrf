/* SPDX-License-Identifier: BSD-3-Clause */
#ifndef APP_CORE_H
#define APP_CORE_H

#include <stddef.h>

#include "../lib/fn.h"

fn_t core_init(void);
void core_receive(const void *data, size_t length);
void core_disconnect(void);

#endif
