#pragma once
#include <stdint.h>

void test_ufs(void);

void ufs_mark(const char *msg);
void ufs_mark_early(const char *msg);
void ufs_mark_dir(int dir, const char *msg, uint32_t lba);
void mark_from_asm(void);
void psci_reset(void);
