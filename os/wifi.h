// Starnet OS's WiFi (wifi.c): what the screen asks of it.
#pragma once
enum { WIFI_NONE, WIFI_OFF, WIFI_LOOKING, WIFI_JOINING, WIFI_ADDRESS, WIFI_ON, WIFI_WRONG, WIFI_LOST };
enum { WN_OPEN, WN_WPA2, WN_OTHER, WN_MAX = 24 };
struct wifi_net { char ssid[33]; int bars, kind, known; };
struct wifi_view { int state; char ssid[33], ip[20], why[64]; int bars, n; struct wifi_net net[WN_MAX]; int scans, rekeys; };
void wifi_start(void (*changed)(void));      // brings the radio up if there is one, joins a remembered network
void wifi_look(struct wifi_view *out);       // a copy, safe from any thread
void wifi_scan(void);
void wifi_join(const char *ssid, const char *pass);
void wifi_forget(void);
void wifi_awake(int on);                     // screen off: no looking and no rejoining until it is on again
void wifi_nudge(void);                       // one try at joining again, screen off or not
int set_ip(const char *ifn, const char *ip, const char *mask, const char *gw);
void wifi_hmac_sha1(const unsigned char *key, int kn, const void *d, int n, unsigned char out[20]);   // for the cable's key (cable.c)
// The settings device and where on it the phone's two blocks start (os.c): the sandbox's /dev/vda from 0, or what
// the kernel line says, starnet.store=<device>[:<byte offset>], a negative offset counted back from the end.
extern char store_path[64];
extern long long store_at;
