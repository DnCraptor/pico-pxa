/*
 * pico-pxa: the functions of the API that its own parts call. coredll_tab.c, which has them all with
 * no types, cannot include it.
 * SPDX-License-Identifier: MIT
 */
#ifndef CE_API_H
#define CE_API_H

#include "ce.h"

/* Addresses are the program's or ours. */
enum { CE_READ_ACCESS = (int)0x80000000, CE_WRITE_ACCESS = 0x40000000 };
uint32_t ce_CreateFileW(uint32_t name, uint32_t access, uint32_t share, uint32_t security, uint32_t how, uint32_t flags, uint32_t template);
uint32_t ce_ReadFile(uint32_t h, uint32_t to, uint32_t n, uint32_t got, uint32_t overlapped);
uint32_t ce_WriteFile(uint32_t h, uint32_t from, uint32_t n, uint32_t put, uint32_t overlapped);
uint32_t ce_SetFilePointer(uint32_t h, uint32_t low, uint32_t high, uint32_t from);
uint32_t ce_GetFileSize(uint32_t h, uint32_t high);
uint32_t ce_FlushFileBuffers(uint32_t h);
uint32_t ce_DeleteFileW(uint32_t name);
uint32_t ce_MoveFileW(uint32_t from, uint32_t to);
uint32_t ce_CloseHandle(uint32_t h);
bool ce_name_fits(const WCHAR *pattern, const WCHAR *name);     /* with * and ? */
typedef struct { uint16_t year, month, weekday, day, hour, minute, second, ms; } date_t;         /* a SYSTEMTIME; Sunday is 0 */
void ce_GetLocalTime(uint32_t to);
uint32_t ce_SystemTimeToFileTime(uint32_t from, uint32_t to);
uint32_t ce_FileTimeToSystemTime(uint32_t from, uint32_t to);
uint32_t ce_GetDateFormatW(uint32_t locale, uint32_t flags, uint32_t from, uint32_t format, uint32_t to, uint32_t cap);
uint32_t ce_GetTimeFormatW(uint32_t locale, uint32_t flags, uint32_t from, uint32_t format, uint32_t to, uint32_t cap);
uint32_t ce_MultiByteToWideChar(uint32_t cp, uint32_t flags, uint32_t s, int n, uint32_t to, int cap);

#endif
