// The Mozart's backlight (backlight.c). 1: done; 0: not a Mozart, or its registers cannot be reached.
#include <pthread.h>
extern pthread_mutex_t spi_lock;      // the SPI pins, shared with the sound chip (codec.c)
int panel_light(int on);
void keys_pull(void);                 // the side keys' pins held up, so a press can be told
