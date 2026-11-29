/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* A project as saved: project_t's bytes as they are, up to the bank's used bytes (the bank is already packed, and
 * the last field: seq/project.h), so a typical project is a few KB and the biggest PROJECT_BYTES. A load checks the
 * magic, the version and the size (sizeof (project_t) at that version) against this build's, and the length
 * against the bank's lengths, before it copies anything; then the ranges (project_valid) and the parameter values
 * (project_clamp). Version 2 is migrated (project_rec_t added: its quant 1 / 0 becomes 1/16 / OFF at 100 %); anything
 * else is refused: the caller loads the factory project.
 * Pure: the bytes come from the slot store (store/jstore.h) or a test. */
#pragma once
#include <stdint.h>
#include "../seq/project.h"

#define PROJFILE_HEAD_BYTES ((uint32_t)(sizeof(project_t) - GROOVE_BANK_BYTES))   /* everything before the bank */
#define PROJFILE_MAX ((uint32_t)sizeof(project_t))

uint32_t projfile_len(const project_t *p);   /* the bytes a save writes */
/* 0: the bytes are this build's project or a version 2 one (magic, version, size, length); -1 not a project /
 * corrupt; -2 another version or size (an older or newer firmware's) */
int projfile_check(const uint8_t *b, uint32_t len);
/* projfile_check, then the copy (the bank's tail zeroed), project_valid and project_clamp. 0 loaded; -1 / -2 as
 * projfile_check (p untouched); -3 out of range (p overwritten: load the factory project) */
int projfile_read(project_t *p, const uint8_t *b, uint32_t len);
