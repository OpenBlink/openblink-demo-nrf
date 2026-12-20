/*
 * SPDX-License-Identifier: BSD-3-Clause
 * SPDX-FileCopyrightText: Copyright (c) 2025 ViXion Inc. All Rights Reserved.
 */
/**
 * @file ble_blink.c
 * @brief Implementation of Bluetooth Low Energy Blink service
 * @details Implements the Blink service for transferring bytecode over BLE
 */
#include "ble_blink.h"
#include "console_chunk.h"

#include <assert.h>
#include <errno.h>
#include <soc.h>
#include <stddef.h>
#include <string.h>
#include <zephyr/bluetooth/addr.h>
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/bluetooth/hci.h>
#include <zephyr/bluetooth/uuid.h>
#include <zephyr/device.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/util.h>
#include <zephyr/types.h>

#include "../app/core.h"
#include "ble.h"

LOG_MODULE_REGISTER(ble_blink, LOG_LEVEL_DBG);

/** @brief OpenBlink service UUID declaration */
#define BT_UUID_OPENBLINK_SERVICE BT_UUID_DECLARE_128(OPENBLINK_SERVICE_UUID)

/** @brief Program characteristic UUID for bytecode transfer */
#define OPEN_BLINK_PROGRAM_CHARACTERISTIC_UUID \
  BT_UUID_128_ENCODE(0xad9fdd56, 0x1135, 0x4a84, 0x923c, 0xce5a244385e7)
/** @brief Program characteristic UUID declaration */
#define BT_UUID_OPEN_BLINK_PROGRAM_CHARACTERISTIC_UUID \
  BT_UUID_DECLARE_128(OPEN_BLINK_PROGRAM_CHARACTERISTIC_UUID)

/** @brief Console characteristic UUID for debug output */
#define OPEN_BLINK_CONSOLE_CHARACTERISTIC_UUID \
  BT_UUID_128_ENCODE(0xa015b3de, 0x185a, 0x4252, 0xaa04, 0x7a87d38ce148)
/** @brief Console characteristic UUID declaration */
#define BT_UUID_OPEN_BLINK_CONSOLE_CHARACTERISTIC_UUID \
  BT_UUID_DECLARE_128(OPEN_BLINK_CONSOLE_CHARACTERISTIC_UUID)

/** @brief Status characteristic UUID for device status information */
#define OPEN_BLINK_STATUS_CHARACTERISTIC_UUID \
  BT_UUID_128_ENCODE(0xca141151, 0x3113, 0x448b, 0xb21a, 0x6a6203d253ff)
/** @brief Status characteristic UUID declaration */
#define BT_UUID_OPEN_BLINK_STATUS_CHARACTERISTIC_UUID \
  BT_UUID_DECLARE_128(OPEN_BLINK_STATUS_CHARACTERISTIC_UUID)

static ssize_t blink_write_program(struct bt_conn *conn,
                                   const struct bt_gatt_attr *attr,
                                   const void *buf, uint16_t len,
                                   uint16_t offset, uint8_t flags) {
  if (offset != 0) {
    return BT_GATT_ERR(BT_ATT_ERR_INVALID_OFFSET);
  }
  if (flags & (BT_GATT_WRITE_FLAG_PREPARE | BT_GATT_WRITE_FLAG_EXECUTE)) {
    return BT_GATT_ERR(BT_ATT_ERR_NOT_SUPPORTED);
  }
  core_receive(buf, len);
  return len;
}

/**
 * @brief Callback for status characteristic read operations
 *
 * @param conn Bluetooth connection handle
 * @param attr GATT attribute being read from
 * @param buf Buffer to store the read data
 * @param len Maximum length of the buffer
 * @param offset Offset to start reading from
 * @return ssize_t Number of bytes read
 */
static ssize_t blink_read_mtu(struct bt_conn *conn,
                              const struct bt_gatt_attr *attr, void *buf,
                              uint16_t len, uint16_t offset) {
  BLE_PARAM param = {
      .event = BLE_EVENT_STATUS,
      .status.mtu = bt_gatt_get_mtu(conn),
  };
  ble_context.event_cb(&param);

  return bt_gatt_attr_read(conn, attr, buf, len, offset, &param.status.mtu,
                           sizeof(param.status.mtu));
}

/**
 * @brief Callback for Client Characteristic Configuration Descriptor changes
 *
 * @param attr GATT attribute
 * @param value New CCCD value
 */
static void on_cccd_changed(const struct bt_gatt_attr *attr, uint16_t value) {
  LOG_DBG("BLE: CCCD changed to %04x", value);
}

/**
 * @brief BLE GATT attributes for the OpenBlink service
 */
static struct bt_gatt_attr attrs[] = {
    // 0
    BT_GATT_PRIMARY_SERVICE(BT_UUID_OPENBLINK_SERVICE),
    // Console: 1, [2], 3
    BT_GATT_CHARACTERISTIC(BT_UUID_OPEN_BLINK_CONSOLE_CHARACTERISTIC_UUID,
                           BT_GATT_CHRC_NOTIFY, BT_GATT_PERM_NONE, NULL, NULL,
                           NULL),
    BT_GATT_CCC(on_cccd_changed, BT_GATT_PERM_READ | BT_GATT_PERM_WRITE),
    // Program: 4, [5], 6
    BT_GATT_CHARACTERISTIC(BT_UUID_OPEN_BLINK_PROGRAM_CHARACTERISTIC_UUID,
                           BT_GATT_CHRC_WRITE | BT_GATT_CHRC_WRITE_WITHOUT_RESP |
                               BT_GATT_CHRC_NOTIFY,
                           BT_GATT_PERM_WRITE, NULL, blink_write_program, NULL),
    BT_GATT_CCC(on_cccd_changed, BT_GATT_PERM_READ | BT_GATT_PERM_WRITE),
    // MTU: 7, [8]
    BT_GATT_CHARACTERISTIC(BT_UUID_OPEN_BLINK_STATUS_CHARACTERISTIC_UUID,
                           BT_GATT_CHRC_READ, BT_GATT_PERM_READ, blink_read_mtu,
                           NULL, NULL),
};

/** @brief Index of console characteristic in the attributes array */
#define SERVICE_BLINK_CONSOLE 2  // [2]
/** @brief Index of program characteristic in the attributes array */
#define SERVICE_BLINK_PROGRAM 5  // [5]
/** @brief Index of status characteristic in the attributes array */
#define SERVICE_BLINK_STATUS 8  // [8]

/** @brief GATT service definition */
static struct bt_gatt_service service = BT_GATT_SERVICE(attrs);

/**
 * @brief Initializes the BLE Blink service
 *
 * @details Registers the GATT service for bytecode transfer and device control
 *
 * @return int 0 on success, negative on error
 */
int ble_blink_init(void) {
  int err = bt_gatt_service_register(&service);
  if (err) {
    LOG_ERR("BLE: Blink service register error %d", err);
  }
  return err;
}

enum { CONSOLE_CHUNK = 64 };

struct console_chunk {
  struct bt_conn *conn;
  size_t length;
  uint8_t data[CONSOLE_CHUNK];
};

K_MSGQ_DEFINE(console_queue, sizeof(struct console_chunk), 16, sizeof(void *));
K_MSGQ_DEFINE(program_queue, sizeof(struct console_chunk), 4, sizeof(void *));

static void flush_program(struct k_work *work) {
  struct console_chunk chunk;
  const struct bt_gatt_attr *attr = &attrs[SERVICE_BLINK_PROGRAM];
  while (k_msgq_get(&program_queue, &chunk, K_NO_WAIT) == 0) {
    if (bt_gatt_is_subscribed(chunk.conn, attr, BT_GATT_CCC_NOTIFY) &&
        bt_gatt_notify(chunk.conn, attr, chunk.data, chunk.length)) {
      LOG_DBG("BLE: unable to send Program notification");
    }
    bt_conn_unref(chunk.conn);
  }
}

K_WORK_DEFINE(program_work, flush_program);

void ble_program_notify(const char *data, size_t length) {
  struct console_chunk chunk = {.length = length};
  if (length > sizeof(chunk.data)) {
    return;
  }
  chunk.conn = ble_conn_ref();
  if (!chunk.conn) {
    return;
  }
  memcpy(chunk.data, data, length);
  if (k_msgq_put(&program_queue, &chunk, K_NO_WAIT) != 0) {
    bt_conn_unref(chunk.conn);
    return;
  }
  k_work_submit(&program_work);
}

static void flush_console(struct k_work *work) {
  struct console_chunk chunk;
  const struct bt_gatt_attr *attr = &attrs[SERVICE_BLINK_CONSOLE];
  while (k_msgq_get(&console_queue, &chunk, K_NO_WAIT) == 0) {
    if (bt_gatt_is_subscribed(chunk.conn, attr, BT_GATT_CCC_NOTIFY)) {
      const uint16_t mtu = bt_gatt_get_mtu(chunk.conn);
      const size_t payload = mtu > 3 ? mtu - 3 : 0;
      for (size_t offset = 0; offset < chunk.length;) {
        const size_t count = console_chunk_size(chunk.data + offset,
                                                chunk.length - offset, payload);
        if (!count || bt_gatt_notify(chunk.conn, attr, chunk.data + offset, count)) {
          break;
        }
        offset += count;
      }
    }
    bt_conn_unref(chunk.conn);
  }
}

K_WORK_DEFINE(console_work, flush_console);

void ble_console_notify(const void *data, size_t length) {
  const uint8_t *bytes = data;
  while (length != 0) {
    struct console_chunk chunk = {
        .conn = ble_conn_ref(),
        .length = console_chunk_size(bytes, length, CONSOLE_CHUNK),
    };
    if (!chunk.conn) {
      return;
    }
    memcpy(chunk.data, bytes, chunk.length);
    if (k_msgq_put(&console_queue, &chunk, K_NO_WAIT) != 0) {
      bt_conn_unref(chunk.conn);
      return;
    }
    k_work_submit(&console_work);
    bytes += chunk.length;
    length -= chunk.length;
  }
}
