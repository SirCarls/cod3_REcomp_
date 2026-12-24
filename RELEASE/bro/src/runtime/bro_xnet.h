/* [waw-decomp/bro1-native1] 2026-12-15 bro_xnet.c: the multiplayer program's network over the shared UDP layer. The
 * stand-in rows of config/mp_only_rows.tsv are typed, so the generated stand_ins.c declares those functions itself. */
#ifndef BRO_XNET_H
#define BRO_XNET_H

/* once a frame: the layer's own traffic (LAN answers, group handshakes); it works by elapsed time */
void bro_xnet_frame(void);

#endif
