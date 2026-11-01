/* Platform interface for the RG35XX port (implemented by plat_arm.c on the console, plat_host.c for tests) */
#ifndef PLAT_H
#define PLAT_H
#include <stdint.h>

#define SCR_W 1280
#define SCR_H 720

/* logical buttons */
enum { B_UP, B_DOWN, B_LEFT, B_RIGHT, B_A, B_B, B_X, B_Y, B_L, B_START, B_COUNT };

extern uint32_t fbuf[SCR_W * SCR_H];     /* back buffer, 0x00RRGGBB */

int      plat_init(void);                /* returns bit0 = display ok, bit1 = at least one input device */
void     plat_flip(void);                /* present fbuf */
uint32_t plat_ms(void);                  /* monotonic milliseconds */
void     plat_sleep(int ms);
/* raw key events: 1 if an event was returned. code = evdev key code, or 0x1000+n for D-pad hat directions */
int      plat_key_event(int *code, int *down);
int      plat_load(void *buf, int n);    /* config file, returns bytes read or <=0 */
int      plat_save(const void *buf, int n);
int      plat_fload(const char *name, void *buf, int n);   /* named data file next to the binary */
int      plat_fsave(const char *name, const void *buf, int n);
void     plat_exit(int code) __attribute__((noreturn));

int      app_main(void);

/* audio: fixed 44100 Hz, stereo, signed 16-bit. Non-blocking: plat_audio_write returns the number of frames accepted (0 = full). */
int      plat_audio_open(void);          /* 1 = ok */
int      plat_audio_write(const int16_t *frames, int nframes);
void     app_audio_pump(void);           /* implemented by the app, called by the platform while idle/polling */
void     plat_log(const char *msg);      /* diagnostics file megachess.log (overwritten at start) */
#endif
