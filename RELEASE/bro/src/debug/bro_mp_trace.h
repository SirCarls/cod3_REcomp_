/* [waw-decomp/bro1-native1] 2026-12-15 BRO_MP_WATCH: log when a multiplayer game variable changes (bro_mp_trace.c). */
#ifndef BRO_MP_TRACE_H
#define BRO_MP_TRACE_H

void bro_mp_trace_frame(void);

/* BRO_NET_LOG=1: log Demonware's messages and each datagram */
int bro_mp_net_log(void);
/* the program's 0x000D52B0, Demonware's log function (a native row) */
void bro_mp_demonware_log(void);

#endif
