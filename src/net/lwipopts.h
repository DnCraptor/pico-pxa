/*
 * pico-pxa: lwIP for stack.c: its raw API over PPP. The memory is in PSRAM.
 * SPDX-License-Identifier: MIT
 */
#ifndef LWIPOPTS_H
#define LWIPOPTS_H

#include <stdint.h>
uint32_t net_random(void);
#define LWIP_RAND() net_random()
void net_wrong(const char *what);
#define LWIP_PLATFORM_ASSERT(x) net_wrong(x)
#ifndef CE_COLD_BSS
#define CE_COLD_BSS
#endif
#define LWIP_DECLARE_MEMORY_ALIGNED(name, size) CE_COLD_BSS u8_t name[LWIP_MEM_ALIGN_BUFFER(size)] __attribute__((aligned(4)))

#define NO_SYS 1
#define SYS_LIGHTWEIGHT_PROT 0
#define LWIP_SOCKET 0
#define LWIP_NETCONN 0
#define LWIP_ARP 0
#define LWIP_ETHERNET 0
#define LWIP_IPV6 0
#define LWIP_RAW 0
#define LWIP_DNS 1
#define DNS_TABLE_SIZE 1
#define DNS_MAX_SERVERS 4
#define DNS_MAX_RETRIES 3
#define LWIP_STATS 0
#define IP_REASSEMBLY 0
#define IP_FRAG 0
#define SO_REUSE 1

#define MEM_ALIGNMENT 4
#define MEM_SIZE 8192
#define MEMP_NUM_UDP_PCB 12
#define MEMP_NUM_TCP_PCB 20
#define MEMP_NUM_TCP_PCB_LISTEN 6
#define MEMP_NUM_TCP_SEG 80
#define MEMP_NUM_PBUF 48
#define PBUF_POOL_SIZE 12                       /* for what comes out of order */
#define PBUF_POOL_BUFSIZE 1500
#define PBUF_LINK_HLEN 0

#define TCP_MSS 1460
#define TCP_WND (11 * TCP_MSS)                  /* not more than NET_STREAM_IN */
#define TCP_SND_BUF (6 * TCP_MSS)               /* and not less than NET_STREAM_OUT */
#define TCP_SND_QUEUELEN 24
#define TCP_SYNMAXRTX 3                         /* 21 s */
#define TCP_LISTEN_BACKLOG 1

#endif
