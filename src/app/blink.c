/*
 * SPDX-License-Identifier: BSD-3-Clause
 * SPDX-FileCopyrightText: Copyright (c) 2025 ViXion Inc. All Rights Reserved.
 */
/**
 * @file blink.c
 * @brief Implementation of Blink bytecode management
 * @details Implements functions for managing bytecode slots for the mruby/c
 * virtual machine
 */
#include "blink.h"

#include <zephyr/drivers/hwinfo.h>
#include <zephyr/sys/crc.h>
#include <stdio.h>
#include <string.h>
#include <zephyr/sys/util.h>

/**
 * @brief Gets the device name with unique identifier
 *
 * @param name Buffer to store the device name
 * @param kBufSize Size of the buffer
 */
void blink_get_name(char *const name, const size_t kBufSize) {
  char tmp_name[BLINK_DEVICE_NAME_SIZE] = {0};
  char dev_id[4 + 1] = {0};
  uint8_t buf[8] = {0x00U};
  hwinfo_get_device_id(buf, (sizeof(buf) / sizeof(buf[0])));
  snprintf(dev_id, sizeof(dev_id), "%04X",
           crc16_reflect(0x9eb2U, 0xFFFFU, buf, sizeof(buf)));

  strcpy(tmp_name, CONFIG_BT_DEVICE_NAME);
  strcat(tmp_name, "_");
  strcat(tmp_name, dev_id);
  strncpy(name, tmp_name, MIN(strlen(tmp_name), kBufSize - 1));

  return;
}
