// Starnet OS's cable link (cable.c, 5 Dec 2026): the build PC talks to the phone down a serial line, USB on the phone.
#pragma once
void cable_start(const char *dev);           // a thread that serves the line named (/dev/ttyGS1, or /dev/hvc0 in the sandbox)
void cable_net_start(void);                  // the same over WiFi, TCP 8795, for whoever holds the image's key (6 Dec); none without one
void cable_note(const char *s, int n);       // Starnet OS's own log lines, kept for the cable's "oslog"
int cable_klines(char *out, int max);        // the kernel's errors and USB, SD and WiFi lines, newest last, for the lock screen
int cable_usb(char *out, int max);           // the USB controller's word for the far end ("not attached", "configured"); 0 if none
int cable_usbregs(char *out, int max);       // the USB controller's registers as four lines, the last in words; 0 with no such controller
// os.c's side, called from the cable's thread:
int cable_updating(void);                    // 1 while a file or a new system is coming in, and 3 s after (10 Dec, the light)
int os_key(const char *name);                // a key's number by its name (search, back, start, power, volup, voldown, half, camera), or -1
void os_input(int kind, int a, int b, int c, int d);   // queue for the main loop: 0 key a (b: 0 press, 1 down, 2 up), 1 tap at a,b, 2 swipe a,b to c,d
int os_status(char *out, int max);           // Starnet OS's state as lines
int os_version(char *out, int max);          // which Starnet OS (8 Dec): the lock screen's version line or two, then what they rest on
