/*
 * SPDX-License-Identifier: BSD-3-Clause
 * SPDX-FileCopyrightText: Copyright (c) 2025 ViXion Inc. All Rights Reserved.
 */
/**
 * @file storage.h
 * @brief Non-volatile storage management
 * @details Provides functions for reading and writing data to persistent
 * storage
 */
#ifndef APP_STORAGE_H
#define APP_STORAGE_H

#include <openblink/port.h>
#include <sys/types.h>
#include <zephyr/kernel.h>

#include "../lib/fn.h"

enum {
  STORAGE_LEGACY_SLOT1 = 1,
  STORAGE_LEGACY_SLOT2 = 2,
  STORAGE_SLOT1 = 3,
  STORAGE_SLOT2 = 4,
  STORAGE_LEGACY_RESET = 5,
};

extern struct k_mutex mutex_storage;

fn_t storage_init(void);
enum openblink_status storage_read(void *user, uint32_t id, uint8_t *data,
                                  size_t capacity, size_t *read);
enum openblink_status storage_write(void *user, uint32_t id, const uint8_t *data,
                                   size_t length, size_t *written);
enum openblink_status storage_length(void *user, uint32_t id, size_t *length);
enum openblink_status storage_delete(void *user, uint32_t id);
fn_t storage_factory_reset(void);
ssize_t storage_free_space(void);
ssize_t storage_maximum_data_size(void);

#endif
