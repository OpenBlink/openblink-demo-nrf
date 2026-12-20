/*
 * SPDX-License-Identifier: BSD-3-Clause
 * SPDX-FileCopyrightText: Copyright (c) 2025 ViXion Inc. All Rights Reserved.
 */
/**
 * @file blink.h
 * @brief Blink bytecode management
 * @details Manages bytecode slots for the mruby/c virtual machine
 */
#ifndef APP_BLINK_H
#define APP_BLINK_H

#include <stddef.h>
#define BLINK_DEVICE_NAME_SIZE (sizeof(CONFIG_BT_DEVICE_NAME) + 1 + 4 + 1)

void blink_get_name(char *const name, const size_t kBufSize);

#endif
