/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 Huang22333 */
#ifndef ESL_ASSET_LAYOUT_H
#define ESL_ASSET_LAYOUT_H

/* Opt-in partition proposal for FM25Q04. All ends are exclusive. A board
 * must be provisioned independently; erased sectors observed on one board
 * do not grant permission to erase the same offsets on other boards. */
#define PANEL_FLASH_SECTOR 0x1000U
#define PANEL_FLASH_SIZE   0x80000U
#define PANEL_RGB_SLOT     0x40000U
#define PANEL_RGB_LEN      (320U * 240U * 2U)
#define PANEL_RGB_SECTORS  38U
#define PANEL_RGB_MAGIC    0x35363552U /* R565 */
#define PANEL_ASSET_START  0x60000U
#define PANEL_IMAGE_SLOT_SIZE 0xA000U
#define PANEL_IMAGE_SLOT_A PANEL_ASSET_START
#define PANEL_IMAGE_SLOT_B (PANEL_IMAGE_SLOT_A + PANEL_IMAGE_SLOT_SIZE)
#define PANEL_CFG_SLOT_A   (PANEL_IMAGE_SLOT_B + PANEL_IMAGE_SLOT_SIZE)
#define PANEL_CFG_SLOT_B   (PANEL_CFG_SLOT_A + PANEL_FLASH_SECTOR)
#define PANEL_ASSET_END    (PANEL_CFG_SLOT_B + PANEL_FLASH_SECTOR)
#define PANEL_IMAGE_LEN    (12U + 32U + 320U * 240U / 2U)
#define PANEL_RECORD_HEADER 256U
/* Factory asset appended in unused bank B padding, inside the SST image. */
#define PANEL_FACTORY_IMAGE_SLOT 0x2E000U
#define PANEL_CONFIG_LEN 22U /* duration LE16, 20 bytes fixed printable label */
#define PANEL_NAME_MAX 19U /* name command fits default ATT MTU (23) */
#define PANEL_SETTINGS_LEN (PANEL_CONFIG_LEN + 1U + PANEL_NAME_MAX)
#define PANEL_BOOT_MS_DEFAULT 1500U
#define PANEL_BOOT_MS_MAX 10000U
#define PANEL_IMAGE_MAGIC 0x31494c45U /* ELI1 */
#define PANEL_RECORD_MAGIC 0x31525345U /* ESR1 */
#define PANEL_ASSET_IMAGE 1U
#define PANEL_ASSET_CONFIG 2U
#if PANEL_IMAGE_LEN + 256U > PANEL_IMAGE_SLOT_SIZE || PANEL_ASSET_END > PANEL_FLASH_SIZE
#error Offline assets exceed reserved storage
#endif

#endif
