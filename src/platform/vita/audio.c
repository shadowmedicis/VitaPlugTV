/*  VitaPlugTV platform-vita: audio output. The emulation thread pushes interleaved
 *  stereo samples into a single-producer / single-consumer ring; a high-priority thread
 *  feeds sceAudioOutOutput in 256-frame grains (same scheme as ReBOX's frontend/audio.c).
 *  Underruns output silence and are counted for the diagnostic screen. GPL-3.0-or-later.
 */
#include "../platform.h"

#include <string.h>
#include <psp2/audioout.h>
#include <psp2/kernel/threadmgr.h>

#define GRAIN       256
#define RING        8192          /* stereo frames, power of two (~170 ms at 48 kHz) */
#define RING_MASK   (RING - 1)
#define START_FILL  (GRAIN * 6)   /* ~32 ms queued before (re)starting: no crackle after a hiccup */

static uint32_t s_ring[RING];
static volatile uint32_t s_head, s_tail;    /* head: producer, tail: consumer */
static volatile int s_run;
static int s_port = -1;
static SceUID s_thread = -1;
static unsigned s_rate = 48000;
static volatile uint32_t s_underruns, s_overflows;
static int s_started;                        /* output starts once two grains are queued */

static int audio_thread(SceSize args, void *argp)
{
	(void)args; (void)argp;
	static uint32_t buf[2][GRAIN];
	int b = 0;
	while (s_run) {
		const uint32_t head = __atomic_load_n(&s_head, __ATOMIC_ACQUIRE);
		uint32_t tail = s_tail;
		const uint32_t avail = head - tail;
		if (!s_started && avail >= START_FILL)
			s_started = 1;
		if (s_started && avail >= GRAIN) {
			for (int i = 0; i < GRAIN; i++)
				buf[b][i] = s_ring[(tail + (uint32_t)i) & RING_MASK];
			__atomic_store_n(&s_tail, tail + GRAIN, __ATOMIC_RELEASE);
		} else {
			if (s_started)
				s_underruns++;
			s_started = 0;
			memset(buf[b], 0, sizeof(buf[b]));
		}
		sceAudioOutOutput(s_port, buf[b]);
		b ^= 1;
	}
	return 0;
}

int plat_audio_open(unsigned rate)
{
	if (s_port >= 0)
		return 0;
	s_rate = rate;
	s_port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN, GRAIN, (int)rate, SCE_AUDIO_OUT_MODE_STEREO);
	if (s_port < 0) {
		plat_log(LOG_ERROR, "sceAudioOutOpenPort: %08x", (unsigned)s_port);
		return -1;
	}
	plat_audio_set_volume(80);
	s_run = 1;
	s_thread = sceKernelCreateThread("vptv_audio", audio_thread, 64, 0x4000, 0, 0, NULL);
	if (s_thread < 0) {
		sceAudioOutReleasePort(s_port);
		s_port = -1;
		return -1;
	}
	sceKernelStartThread(s_thread, 0, NULL);
	plat_log(LOG_INFO, "audio: %u Hz, grain %d, ring %d", rate, GRAIN, RING);
	return 0;
}

void plat_audio_push(const int16_t *stereo, size_t frames)
{
	for (size_t i = 0; i < frames; i++) {
		const uint32_t head = s_head;
		if (head - __atomic_load_n(&s_tail, __ATOMIC_ACQUIRE) >= RING) {
			s_overflows++;
			return;
		}
		uint32_t v;
		memcpy(&v, &stereo[i * 2], 4);
		s_ring[head & RING_MASK] = v;
		__atomic_store_n(&s_head, head + 1, __ATOMIC_RELEASE);
	}
}

void plat_audio_clear(void)
{
	/* the consumer only moves tail forward: jump it to head */
	__atomic_store_n(&s_tail, __atomic_load_n(&s_head, __ATOMIC_ACQUIRE), __ATOMIC_RELEASE);
	s_started = 0;
}

int plat_audio_fill(void)
{
	return (int)(__atomic_load_n(&s_head, __ATOMIC_ACQUIRE) - __atomic_load_n(&s_tail, __ATOMIC_ACQUIRE));
}

void plat_audio_set_volume(int percent)
{
	if (s_port < 0)
		return;
	if (percent < 0) percent = 0;
	if (percent > 100) percent = 100;
	int vol[2] = { SCE_AUDIO_VOLUME_0DB * percent / 100, SCE_AUDIO_VOLUME_0DB * percent / 100 };
	sceAudioOutSetVolume(s_port, SCE_AUDIO_VOLUME_FLAG_L_CH | SCE_AUDIO_VOLUME_FLAG_R_CH, vol);
}

void plat_audio_stats(PlatAudioStats *s)
{
	const uint32_t fill = s_head - s_tail;
	s->underruns = s_underruns;
	s->overflows = s_overflows;
	s->fill_frames = (int)fill;
	s->ring_frames = RING;
	s->latency_ms = (float)(fill + GRAIN) * 1000.0f / (float)s_rate;
}

void plat_audio_close(void)
{
	if (s_port < 0)
		return;
	s_run = 0;
	sceKernelWaitThreadEnd(s_thread, NULL, NULL);
	sceKernelDeleteThread(s_thread);
	sceAudioOutReleasePort(s_port);
	s_port = -1;
}
