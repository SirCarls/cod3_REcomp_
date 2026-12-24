/* mpls_xnet_group.h: MPLS (mpls_xnet) hands its introductions and relay channels to the shared layer's group code
 * (xnet_udp.h, "groups over the internet list protocol"). One identity: the layer's per-install X25519 key is the
 * MPLS key, so a listed host_pk is the key the host's group HELLO must carry. Answers to the three integration
 * questions: W/mp-listserver/BRO-INTEGRATION.md. Relay channels and their bytes go to the group code only, never
 * to the game's own relay callbacks. [waw-decomp/bro1-native1] 2026-12-15, reviewed and taken in by
 * [mp-listserver]. Project code, MIT. */
#ifndef MPLS_XNET_GROUP_H
#define MPLS_XNET_GROUP_H

#include "mpls/mpls_xnet_udp.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Like mpls_xnet_start, after xnet_udp_startup: config->identity is replaced by the layer's key (checked: the
 * derived public key must equal the layer's, or nothing starts), the group hooks are chained in front of the
 * game's own callbacks, "XNG" frames on the shared socket go to the group code, and the group code reaches peers
 * through this node (punch, relay). 0 or a negative MPLS_E* / XNET_UDP_E* error. */
int  mpls_xnet_group_start(mpls_xnet *x, const mpls_node_config *config, int report_rows);
void mpls_xnet_group_stop(mpls_xnet *x);

#ifdef __cplusplus
}
#endif
#endif
