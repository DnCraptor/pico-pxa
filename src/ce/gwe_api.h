/*
 * pico-pxa: the functions of GWES's API that its own parts call; coredll_tab.c, which has them all
 * with no types, cannot include it.
 * SPDX-License-Identifier: MIT
 */
#ifndef CE_GWE_API_H
#define CE_GWE_API_H

#include "gwe.h"

uint32_t ce_RegisterClassW(uint32_t wc);
uint32_t ce_CreateWindowExW(uint32_t ex, uint32_t class, uint32_t title, uint32_t style, int32_t x, int32_t y, int32_t cx, int32_t cy,
                            uint32_t parent, uint32_t menu, uint32_t instance, uint32_t param);
uint32_t ce_AdjustWindowRectEx(uint32_t rect, uint32_t style, uint32_t menu, uint32_t ex);
uint32_t ce_ShowWindow(uint32_t h, uint32_t how);
uint32_t ce_EnableWindow(uint32_t h, uint32_t on);
uint32_t ce_DefWindowProcW(uint32_t h, uint32_t message, uint32_t wparam, uint32_t lparam);
uint32_t ce_BeginPaint(uint32_t h, uint32_t ps);
uint32_t ce_EndPaint(uint32_t h, uint32_t ps);
uint32_t ce_InvalidateRect(uint32_t h, uint32_t rect, uint32_t erase);
uint32_t ce_GetDC(uint32_t h);
uint32_t ce_ReleaseDC(uint32_t h, uint32_t hdc);
uint32_t ce_SetBkMode(uint32_t hdc, uint32_t v);
uint32_t ce_DrawTextW(uint32_t hdc, uint32_t text, uint32_t count, uint32_t rect, uint32_t flags);
uint32_t ce_DrawEdge(uint32_t hdc, uint32_t rect, uint32_t edge, uint32_t flags);
uint32_t ce_DrawFocusRect(uint32_t hdc, uint32_t rect);
uint32_t ce_CreateBitmap(int32_t w, int32_t h, uint32_t planes, uint32_t bpp, uint32_t bits);
uint32_t ce_DestroyWindow(uint32_t h);
uint32_t ce_SetFocus(uint32_t h);
uint32_t ce_GetMessageW(uint32_t to, uint32_t h, uint32_t lo, uint32_t hi);
uint32_t ce_TranslateMessage(uint32_t msg);
uint32_t ce_DispatchMessageW(uint32_t msg);
void ce_PostQuitMessage(uint32_t code);
uint32_t ce_SetCursor(uint32_t h);
uint32_t ce_LoadCursorW(uint32_t instance, uint32_t name);
uint32_t ce_GetStockObject(uint32_t i);
uint32_t ce_GetSysColorBrush(uint32_t i);
uint32_t ce_SelectClipRgn(uint32_t hdc, uint32_t h);
uint32_t ce_DeleteObject(uint32_t h);

/* wave.c, with threads */
uint32_t ce_CreateThread(uint32_t security, uint32_t size, uint32_t fn, uint32_t arg, uint32_t flags, uint32_t id);
uint32_t ce_CeSetThreadPriority(uint32_t h, uint32_t prio);
uint32_t ce_CreateEventW(uint32_t security, uint32_t manual, uint32_t set, uint32_t name);
uint32_t ce_EventModify(uint32_t h, uint32_t what);             /* 3: SetEvent */
uint32_t ce_WaitForSingleObject(uint32_t h, uint32_t ms);
uint32_t ce_CloseHandle(uint32_t h);
uint32_t ce_PostMessageW(uint32_t h, uint32_t message, uint32_t wparam, uint32_t lparam);
uint32_t ce_PostThreadMessageW(uint32_t thread, uint32_t message, uint32_t wparam, uint32_t lparam);

/* gx.c: GETGXINFO */
bool gx_info(uint32_t bytes, uint32_t to);

#endif
