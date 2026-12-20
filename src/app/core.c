/* SPDX-License-Identifier: BSD-3-Clause */
#include "core.h"

#include <openblink/openblink.h>
#include <openblink/vm.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/reboot.h>

#include "../api/ble.h"
#include "../api/input.h"
#include "../api/led.h"
#include "../api/symbol.h"
#include "../drv/ble_blink.h"
#include "init.h"
#include "slot1.h"
#include "slot2.h"
#include "storage.h"

LOG_MODULE_REGISTER(app_core, LOG_LEVEL_INF);

#define BYTECODE_CAPACITY 4016
#define VM_STOP_TIMEOUT_MS 2000

static uint8_t staging[BYTECODE_CAPACITY];
static uint8_t images[2][BYTECODE_CAPACITY];
static uint8_t heap[15 * 1024] __aligned(8);
K_MUTEX_DEFINE(vm_mailbox);
K_SEM_DEFINE(owner_wake, 0, 1);

static void storage_enter(void *user) {
  k_mutex_lock(&mutex_storage, K_FOREVER);
}

static void storage_leave(void *user) {
  k_mutex_unlock(&mutex_storage);
}

static void mailbox_enter(void *user) {
  k_mutex_lock(&vm_mailbox, K_FOREVER);
}

static void mailbox_leave(void *user) {
  k_mutex_unlock(&vm_mailbox);
}

static uint32_t now_ms(void *user) {
  return k_uptime_get_32();
}

static enum openblink_status default_bytecode(void *user, uint8_t slot,
                                             const uint8_t **data, size_t *length) {
  switch (slot) {
    case 1:
      *data = slot1;
      *length = sizeof(slot1);
      return OPENBLINK_OK;
    case 2:
      *data = slot2;
      *length = sizeof(slot2);
      return OPENBLINK_OK;
    default:
      return OPENBLINK_NOT_FOUND;
  }
}

static enum openblink_status register_api(void *user) {
  if (api_symbol_define() != kSuccess || api_led_define() != kSuccess ||
      api_input_define() != kSuccess || api_ble_define() != kSuccess) {
    return OPENBLINK_IO_ERROR;
  }
  return OPENBLINK_OK;
}

static void console_sink(void *user, int fd, const void *bytes, size_t length) {
  const uint8_t *text = bytes;
  for (size_t i = 0; i < length; ++i) {
    printk("%c", text[i]);
  }
  ble_console_notify(bytes, length);
}

static void send_response(void *user, const char *text, size_t length) {
  ble_program_notify(text, length);
}

static void reboot(void *user) {
  sys_reboot(SYS_REBOOT_COLD);
}

static void run_owner(void *a, void *b, void *c) {
  for (;;) {
    switch (openblink_vm_run()) {
      case OPENBLINK_VM_ERROR:
        LOG_ERR("VM generation failed");
        __fallthrough;
      case OPENBLINK_VM_IDLE:
        while (!openblink_vm_reload_pending()) {
          k_sem_take(&owner_wake, K_FOREVER);
        }
        break;
      case OPENBLINK_VM_RELOAD:
        break;
      case OPENBLINK_VM_REBOOTING:
        return;
    }
  }
}

static void run_supervisor(void *a, void *b, void *c) {
  for (;;) {
    openblink_vm_supervise();
    k_msleep(20);
  }
}

K_THREAD_DEFINE(vm_owner, 8192, run_owner, NULL, NULL, NULL, 5, 0, -1);
K_THREAD_DEFINE(vm_supervisor, 1024, run_supervisor, NULL, NULL, NULL, 4, 0, -1);

fn_t core_init(void) {
  static const struct openblink_port_ops ops = {
      .storage_read = storage_read,
      .storage_write = storage_write,
      .storage_length = storage_length,
      .storage_delete = storage_delete,
      .default_bytecode = default_bytecode,
      .send_response = send_response,
      .reboot = reboot,
      .console_sink = console_sink,
      .register_api = register_api,
  };
  const struct openblink_config cfg = {
      .ops = &ops,
      .staging = staging,
      .staging_capacity = sizeof(staging),
      .storage_ids = {STORAGE_SLOT1, STORAGE_SLOT2},
  };
  const struct openblink_vm_config vm = {
      .heap = heap,
      .heap_size = sizeof(heap),
      .images = {images[0], images[1]},
      .image_capacity = sizeof(images[0]),
      .enter = mailbox_enter,
      .leave = mailbox_leave,
      .storage_enter = storage_enter,
      .storage_leave = storage_leave,
      .now_ms = now_ms,
      .stop_timeout_ms = VM_STOP_TIMEOUT_MS,
      .report_pending_reload = false,
  };
  if (openblink_init(&cfg) != OPENBLINK_OK) {
    return kFailure;
  }
  if (openblink_vm_init(&vm) != OPENBLINK_OK) {
    openblink_deinit();
    return kFailure;
  }
  k_thread_start(vm_supervisor);
  k_thread_start(vm_owner);
  return kSuccess;
}

static void reboot_work_handler(struct k_work *work) {
  init_reboot();
}

K_WORK_DEFINE(reboot_work, reboot_work_handler);

void core_receive(const void *data, size_t length) {
  enum openblink_frame_status frame;
  const uint64_t vm_generation = openblink_vm_generation();
  storage_enter(NULL);
  const enum openblink_status status = openblink_receive(openblink_generation(), data, length,
                                                         &frame);
  storage_leave(NULL);
  if (status != OPENBLINK_OK) {
    const uint8_t *bytes = data;
    const char *message = NULL;
    if (length >= 2 && bytes[1] == 'P') {
      return;
    }
    switch (frame) {
      case OPENBLINK_FRAME_ERR_VERSION:
        message = "ERROR: Blink version mismatch";
        break;
      case OPENBLINK_FRAME_ERR_RANGE:
        message = "ERROR: Size exceeds buffer limits";
        break;
      case OPENBLINK_FRAME_ERR_COMMAND:
        message = "ERROR: Blink unknown type";
        break;
      case OPENBLINK_FRAME_ERR_LENGTH:
      case OPENBLINK_FRAME_ERR_OFFSET:
        message = "ERROR: Blink data size error";
        break;
      default:
        break;
    }
    if (message) {
      ble_program_notify(message, strlen(message));
    }
    return;
  }
  if (frame == OPENBLINK_FRAME_RELOAD && openblink_vm_request_reload(vm_generation)) {
    k_sem_give(&owner_wake);
  } else if (frame == OPENBLINK_FRAME_RESET) {
    k_work_submit(&reboot_work);
  }
}

void core_disconnect(void) {
  storage_enter(NULL);
  openblink_abort(openblink_generation());
  storage_leave(NULL);
}
