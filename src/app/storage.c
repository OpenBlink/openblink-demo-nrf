/*
 * SPDX-License-Identifier: BSD-3-Clause
 * SPDX-FileCopyrightText: Copyright (c) 2025 ViXion Inc. All Rights Reserved.
 */
/**
 * @file storage.c
 * @brief Implementation of non-volatile storage management
 * @details Implements functions for reading and writing data to persistent
 * storage using Zephyr's ZMS filesystem
 */
#include "storage.h"

#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <zephyr/device.h>
#include <zephyr/drivers/flash.h>
#include <zephyr/kvss/zms.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/settings/settings.h>
#include <zephyr/storage/flash_map.h>

LOG_MODULE_REGISTER(app_storage, LOG_LEVEL_DBG);

/** @brief Mutex for protecting storage operations */
K_MUTEX_DEFINE(mutex_storage);

/** @brief ZMS partition name */
#define ZMS_PARTITION zms_storage

/** @brief Device for the ZMS partition */
#define ZMS_PARTITION_DEVICE PARTITION_DEVICE(ZMS_PARTITION)

/** @brief Offset for the ZMS partition */
#define ZMS_PARTITION_OFFSET PARTITION_OFFSET(ZMS_PARTITION)

/** @brief ZMS filesystem structure */
static struct zms_fs fs;

/**
 * @brief Initializes the storage subsystem
 *
 * @details Sets up the ZMS filesystem for persistent storage
 *
 * @return fn_t kSuccess if successful, kFailure otherwise
 */
fn_t storage_init(void) {
  struct flash_pages_info info;
  int rc = 0;

  fs.flash_device = ZMS_PARTITION_DEVICE;
  if (!device_is_ready(fs.flash_device)) {
    LOG_ERR("Storage device %s is not ready", fs.flash_device->name);
    return kFailure;
  }

  fs.offset = ZMS_PARTITION_OFFSET;
  rc = flash_get_page_info_by_offs(fs.flash_device, fs.offset, &info);
  if (rc) {
    LOG_ERR("Unable to get page info, rc=%d", rc);
    return kFailure;
  }

  fs.sector_size = info.size;
  fs.sector_count = 30U;

  rc = zms_mount(&fs);
  if (rc) {
    LOG_ERR("Storage Init failed, rc=%d", rc);
    return kFailure;
  }

  return kSuccess;
}

static enum openblink_status storage_result(ssize_t result, size_t *count) {
  if (result < 0) {
    return result == -ENOENT ? OPENBLINK_NOT_FOUND : OPENBLINK_IO_ERROR;
  }
  if (count) {
    *count = result;
  }
  return OPENBLINK_OK;
}

static uint32_t readable_id(uint32_t id, ssize_t *size) {
  *size = zms_get_data_length(&fs, id);
  if (*size == -ENOENT) {
    const ssize_t reset = zms_get_data_length(&fs, STORAGE_LEGACY_RESET);
    if (reset == -ENOENT) {
      id = id == STORAGE_SLOT1 ? STORAGE_LEGACY_SLOT1 : STORAGE_LEGACY_SLOT2;
      *size = zms_get_data_length(&fs, id);
    } else if (reset < 0) {
      *size = reset;
    }
  }
  return id;
}

enum openblink_status storage_length(void *user, uint32_t id, size_t *length) {
  ssize_t size;
  readable_id(id, &size);
  return storage_result(size, length);
}

enum openblink_status storage_read(void *user, uint32_t id, uint8_t *data,
                                  size_t capacity, size_t *read) {
  ssize_t size;
  id = readable_id(id, &size);
  if (size < 0) {
    return storage_result(size, NULL);
  }
  return storage_result(zms_read(&fs, id, data, capacity), read);
}

enum openblink_status storage_write(void *user, uint32_t id, const uint8_t *data,
                                   size_t length, size_t *written) {
  if (id != STORAGE_SLOT1 && id != STORAGE_SLOT2) {
    return OPENBLINK_READ_ONLY;
  }
  const ssize_t result = zms_write(&fs, id, data, length);
  return result == 0 ? OPENBLINK_UNCHANGED : storage_result(result, written);
}

enum openblink_status storage_delete(void *user, uint32_t id) {
  if (id != STORAGE_SLOT1 && id != STORAGE_SLOT2) {
    return OPENBLINK_READ_ONLY;
  }
  return storage_result(zms_delete(&fs, id), NULL);
}

fn_t storage_factory_reset(void) {
  const uint8_t marker = 1;
  k_mutex_lock(&mutex_storage, K_FOREVER);
  const ssize_t marked = zms_write(&fs, STORAGE_LEGACY_RESET, &marker, sizeof(marker));
  const bool slot1 = storage_delete(NULL, STORAGE_SLOT1) >= OPENBLINK_OK;
  const bool slot2 = storage_delete(NULL, STORAGE_SLOT2) >= OPENBLINK_OK;
  k_mutex_unlock(&mutex_storage);
  return marked >= 0 && slot1 && slot2 ? kSuccess : kFailure;
}

/**
 * @brief Logs information about free space in storage
 *
 * @details Calculates and logs free space for both zms_storage and
 * settings_storage
 *
 * @return ssize_t Free space in bytes for zms_storage
 */
ssize_t storage_free_space(void) {
  // zms_storage
  const ssize_t kRc = zms_calc_free_space(&fs);
  LOG_INF("zms_storage: %zu bytes free", kRc);

  // settings_storage
  struct zms_fs *fs_settings;
  const int kErr = settings_storage_get((void **)&fs_settings);
  if (0 > kErr) {
    LOG_ERR("settings_storage_get failed");
  } else {
    LOG_INF("settings_storage: %zu bytes free",
            zms_calc_free_space(fs_settings));
  }

  return kRc;  // zm_storage
}

/**
 * @brief Gets the maximum data size that can be stored
 *
 * @details Calculates the maximum data size based on sector size and allocation
 * table entry size
 *
 * @return ssize_t Maximum data size in bytes
 */
ssize_t storage_maximum_data_size(void) {
  return (fs.sector_size - 5 * fs.ate_size);
}
