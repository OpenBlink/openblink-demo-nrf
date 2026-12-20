/* SPDX-License-Identifier: BSD-3-Clause */
#include <string.h>
#include <openblink/openblink.h>
#include <zephyr/kvss/zms.h>
#include <zephyr/storage/flash_map.h>
#include <zephyr/ztest.h>

#include "blink_v1.h"
#include "../../src/drv/console_chunk.h"
#include "storage.h"

ZTEST(demo_storage, test_console_chunk_utf8_boundaries) {
  const uint8_t text[] = "abc\xe3\x81\x82" "def\xf0\x9f\x98\x80";
  const size_t length = sizeof(text) - 1;

  zassert_equal(console_chunk_size(text, length, length), length);
  zassert_equal(console_chunk_size(text, length, 4), 3);
  zassert_equal(console_chunk_size(text + 3, length - 3, 4), 4);
  zassert_equal(console_chunk_size(text, length, 12), 9);
  zassert_equal(console_chunk_size(text, length, 0), 0);
}

static const uint8_t legacy[] = "RITE0300\0\0\0\x14" "abcdefgh";
static const uint8_t previous[] = "RITE0400\0\0\0\x14" "oldslot2";
static const uint8_t factory[] = "RITE0400\0\0\0\x14" "factory!";
static const uint8_t program[] = "RITE0400\0\0\0\x14" "download";
static char response[40];

static enum openblink_status factory_image(void *user, uint8_t slot,
                                           const uint8_t **data, size_t *length) {
  *data = factory;
  *length = sizeof(factory) - 1;
  return OPENBLINK_OK;
}

static void program_response(void *user, const char *text, size_t length) {
  zassert_true(length < sizeof(response));
  memcpy(response, text, length);
  response[length] = '\0';
}

static void check_load(uint8_t slot, enum openblink_status expected,
                       enum openblink_status stored, const uint8_t *bytes) {
  uint8_t result[64];
  size_t length;
  enum openblink_status status;
  zassert_equal(openblink_slot_load(slot, result, sizeof(result), &length, &status), expected);
  zassert_equal(status, stored);
  zassert_equal(length, sizeof(factory) - 1);
  zassert_mem_equal(result, bytes, length);
}

ZTEST(demo_storage, test_upgrade_program_disconnect_and_factory_reset) {
  struct zms_fs raw = {
      .flash_device = PARTITION_DEVICE(zms_storage),
      .offset = PARTITION_OFFSET(zms_storage),
      .sector_size = 4096,
      .sector_count = 30,
  };
  zassert_ok(zms_mount(&raw));
  zassert_equal(zms_write(&raw, 1, legacy, sizeof(legacy) - 1),
                sizeof(legacy) - 1);
  zassert_equal(zms_write(&raw, 2, previous, sizeof(previous) - 1),
                sizeof(previous) - 1);
  zassert_equal(storage_init(), kSuccess);

  uint8_t staging[64];
  const struct openblink_port_ops ops = {
      .storage_read = storage_read, .storage_write = storage_write,
      .storage_length = storage_length, .storage_delete = storage_delete,
      .default_bytecode = factory_image, .send_response = program_response,
  };
  const struct openblink_config config = {
      .ops = &ops, .staging = staging, .staging_capacity = sizeof(staging),
      .storage_ids = {STORAGE_SLOT1, STORAGE_SLOT2},
  };
  zassert_equal(openblink_init(&config), OPENBLINK_OK);
  check_load(1, OPENBLINK_FACTORY_DEFAULT, OPENBLINK_LEGACY_BYTECODE, factory);
  check_load(2, OPENBLINK_OK, OPENBLINK_OK, previous);

  enum openblink_frame_status frame;
  uint64_t gen = openblink_generation();
  zassert_equal(openblink_receive(gen, cli_d, sizeof(cli_d) - 1, &frame), OPENBLINK_OK);
  zassert_equal(openblink_receive(gen, cli_p, sizeof(cli_p) - 1, &frame), OPENBLINK_SIZE_ERROR);
  zassert_str_equal(response, "ERROR: Blink program error");
  zassert_equal(openblink_receive(gen, cli_l, sizeof(cli_l) - 1, &frame), OPENBLINK_OK);
  zassert_equal(frame, OPENBLINK_FRAME_RELOAD);
  zassert_equal(openblink_receive(gen, cli_r, sizeof(cli_r) - 1, &frame), OPENBLINK_OK);
  zassert_equal(frame, OPENBLINK_FRAME_RESET);
  zassert_equal(openblink_receive(gen, cli_d, sizeof(cli_d) - 1, &frame), OPENBLINK_OK);
  openblink_abort(gen);
  zassert_equal(openblink_receive(gen, cli_p, sizeof(cli_p) - 1, &frame), OPENBLINK_INVALID_FRAME);
  zassert_equal(frame, OPENBLINK_FRAME_ERR_STALE);

  gen = openblink_generation();
  uint8_t d[6 + sizeof(program) - 1] = {1, 'D', 0, 0, sizeof(program) - 1, 0};
  memcpy(d + 6, program, sizeof(program) - 1);
  const uint16_t crc = openblink_crc16(program, sizeof(program) - 1);
  uint8_t p[] = {1, 'P', sizeof(program) - 1, 0, crc & 0xff, crc >> 8, 1, 0};
  zassert_equal(openblink_receive(gen, d, sizeof(d), &frame), OPENBLINK_OK);
  zassert_equal(openblink_receive(gen, p, sizeof(p), &frame), OPENBLINK_OK);
  zassert_str_equal(response, "OK slot:1");
  check_load(1, OPENBLINK_OK, OPENBLINK_OK, program);
  p[6] = 2;
  zassert_equal(openblink_receive(gen, d, sizeof(d), &frame), OPENBLINK_OK);
  zassert_equal(openblink_receive(gen, p, sizeof(p), &frame), OPENBLINK_OK);
  zassert_str_equal(response, "OK slot:2");
  check_load(2, OPENBLINK_OK, OPENBLINK_OK, program);
  zassert_ok(zms_mount(&raw));
  uint8_t stored[sizeof(program)];
  zassert_equal(zms_read(&raw, 1, stored, sizeof(stored)), sizeof(program) - 1);
  zassert_mem_equal(stored, program, sizeof(program) - 1);
  zassert_equal(zms_read(&raw, 2, stored, sizeof(stored)), sizeof(program) - 1);
  zassert_mem_equal(stored, program, sizeof(program) - 1);

  zassert_equal(storage_factory_reset(), kSuccess);
  check_load(1, OPENBLINK_FACTORY_DEFAULT, OPENBLINK_NOT_FOUND, factory);
  check_load(2, OPENBLINK_FACTORY_DEFAULT, OPENBLINK_NOT_FOUND, factory);
  zassert_ok(zms_mount(&raw));
  zassert_equal(zms_read(&raw, 1, stored, sizeof(stored)), -ENOENT);
  zassert_equal(zms_read(&raw, 2, stored, sizeof(stored)), -ENOENT);
  openblink_deinit();
}

ZTEST_SUITE(demo_storage, NULL, NULL, NULL, NULL, NULL);
