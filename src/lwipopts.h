#ifndef _LWIPOPTS_H
#define _LWIPOPTS_H

// Common settings for Pico W with WiFi
#define NO_SYS                      1
#define LWIP_SOCKET                 0
#define MEM_LIBC_MALLOC             0
#define MEM_ALIGNMENT               4
#define MEM_SIZE                    65536
#define MEMP_NUM_TCP_SEG            64
#define MEMP_NUM_ARP_QUEUE          10
#define PBUF_POOL_SIZE              64
#define LWIP_ARP                    1
#define LWIP_ETHERNET               1
#define LWIP_ICMP                   1
#define LWIP_RAW                    1
#define TCP_WND                     (8 * TCP_MSS)
#define TCP_MSS                     1460
#define TCP_SND_BUF                 (8 * TCP_MSS)
#define TCP_SND_QUEUELEN            ((4 * (TCP_SND_BUF) + (TCP_MSS - 1)) / (TCP_MSS))
#define LWIP_NETIF_STATUS_CALLBACK  1
#define LWIP_NETIF_LINK_CALLBACK    1
#define LWIP_NETIF_HOSTNAME         1
#define LWIP_NETCONN                0
#define MEM_STATS                   0
#define SYS_STATS                   0
#define MEMP_STATS                  0
#define LINK_STATS                  0
#define LWIP_CHKSUM_ALGORITHM       3
#define LWIP_DHCP                   1
#define LWIP_IPV4                   1
#define LWIP_TCP                    1
#define LWIP_UDP                    1
#define LWIP_DNS                    1
#define LWIP_TCP_KEEPALIVE          1
#define LWIP_NETIF_TX_SINGLE_PBUF   1
#define DHCP_DOES_ARP_CHECK         0
#define LWIP_DHCP_DOES_ACD_CHECK    0

// HTTP Server configuration
#define LWIP_HTTPD_CGI              1
#define LWIP_HTTPD_SSI              1
#define LWIP_HTTPD_SSI_INCLUDE_TAG  0
#define LWIP_HTTPD_MAX_TAG_NAME_LEN 16
#define LWIP_HTTPD_MAX_TAG_INSERT_LEN 256
#define HTTPD_FSDATA_FILE           "pico_fsdata.inc"

// POST support for relay control
#define LWIP_HTTPD_SUPPORT_POST     1
#define LWIP_HTTPD_POST_MAX_PAYLOAD_LEN 256

// Debug off for production
#define LWIP_DEBUG                  0
#define HTTPD_DEBUG                 LWIP_DBG_OFF

// =============================================================================
// MQTT Support
// =============================================================================
// MQTT needs additional timeouts beyond what HTTP uses
// LWIP_NUM_SYS_TIMEOUT_INTERNAL is typically around 6-8, we need more for MQTT
#define MEMP_NUM_SYS_TIMEOUT        32

// MQTT-specific settings
#define MQTT_REQ_MAX_IN_FLIGHT      15
#define MQTT_OUTPUT_RINGBUF_SIZE    4096

#endif /* _LWIPOPTS_H */
