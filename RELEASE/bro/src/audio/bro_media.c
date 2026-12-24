/* [acct2-bro] Big Red One port: the media objects the game streams sound through, native.
 *
 * Movies and music are streams. The game's SndStream (SndStream_SetFormat 0x000C7020, SndStream_Update 0x000C7540)
 * pairs a file media object (XFileCreateMediaObjectAsync, 0x003C7A83) that reads packets with a DirectSound stream
 * (DirectSoundCreateStream, 0x003C95FB) that plays them. Every frame SndStream_Update calls the file object's DoWork
 * (vtable +0x24) and GetStatus (+0x0C); while that has XMO_STATUSF_ACCEPT_OUTPUT_DATA it reads a packet into each
 * free slot (Process, +0x10) and hands it to the DirectSound stream (its Process, +0x10, at 0x000C7654). A slot stays
 * busy while its packet status is E_PENDING. The second movie (Propgnda.xbv) keeps time by its sound, so with no
 * working stream it never gets past its first frame.
 *
 * Both objects are native here. The vtables are addresses at 0xFEF00000 (file objects) and 0xFEF00100 (streams):
 * at or above 0xFE000000 the generated code treats an indirect call target as code and asks recomp_lookup_manual()
 * first, which sends them here.
 *  - A file object reads each packet it is given from its file and completes it at once: the game's own
 *    XAPI ReadFile (0x001E7F2A) at the object's own offset (an OVERLAPPED), so the read goes through the same kernel
 *    file layer as every other read. Seek and GetLength use that offset and SetFilePointer (0x001E8171). At the end
 *    of the file a packet comes back short (or empty), which is how the game sees the end.
 *  - A stream keeps each packet pending and completes it when its play time is over, from the stream format's
 *    average byte rate, checked on every DirectSoundDoWork and stream call, which is what the game times movies by.
 * A stream hands each packet to the mixer (bro_sound.c) as it is queued, so what a stream is given is heard.
 *
 * [waw-decomp/bro1] 2026-12-01 IDirectSoundStream_Pause (0x003C783B) and IDirectSound_SynchPlayback (0x003C76C3),
 * native (proof/PROOF-stream-pause.md). The pause menu (CL_TogglePause), Com_Frame's pause screen and a pad unplug
 * call S_PauseAllChannels 0x002B6BE0 -> SndVoice_Pause; SndHw_Update (0x000C7730) then calls Pause(1) on each
 * playing streamed voice (0x000C796D, state 5) and, on resume, Pause(2) = DSSTREAMPAUSE_SYNCHPLAYBACK (0x000C7939,
 * state 4): the stream starts again at the next SynchPlayback, which SndHw_Update calls after every 16 starts
 * (0x000C7920) and once at its end (0x000C7D1B), right before DirectSoundDoWork (0x000C7D27). Both were stand-ins that
 * did nothing, so music and speech played on under the pause menu. Now a paused stream completes no packets (its
 * packet clock stops) and its mixer voice reads nothing; pause 0 resumes at once, 2 at the next SynchPlayback, and
 * the clock goes on from where it stopped. BRO_STREAM_PAUSE=0: both do nothing again, as before. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "recomp_types.h"
#include "xbox_memory_layout.h"     /* xbox_HeapAlloc */
#include "bro_media.h"
#include "bro_sound.h"
#include "bro_debug.h"              /* [waw-decomp/bro1] 2026-12-07 the stall watchdog's notes: a stream's file read */

#define FILE_METHOD_BASE    0xFEF00000u
#define STREAM_METHOD_BASE  0xFEF00100u
#define METHOD_COUNT        10
#define OBJECT_BYTES        0x20u
/* an object: +0x00 vtable, +0x04 references, +0x08 file handle or stream number, +0x0C packets seen; a file
 * object also +0x10 its read offset, +0x14 its file's length (UNKNOWN_LENGTH until asked) */
#define OBJECT_HANDLE       0x08u
#define OBJECT_PACKETS      0x0Cu
#define FILE_OFFSET         0x10u
#define FILE_LENGTH         0x14u
#define UNKNOWN_LENGTH      0xFFFFFFFFu

/* the game's own XAPI file functions (stdcall) */
#define XAPI_READ_FILE          0x001E7F2Au     /* ReadFile(file, buffer, bytes, *read, *overlapped) */
#define XAPI_SET_FILE_POINTER   0x001E8171u     /* SetFilePointer(file, distance, *distance high, method) */
#define FILE_BEGIN_METHOD       0u
#define FILE_CURRENT_METHOD     1u
#define FILE_END_METHOD         2u
/* guest scratch for a read: an OVERLAPPED {Internal, InternalHigh, Offset, OffsetHigh, hEvent}, then the count */
#define SCRATCH_BYTES           0x20u
#define SCRATCH_DONE            0x04u           /* InternalHigh: what an overlapped read delivered */
#define SCRATCH_OFFSET          0x08u
#define SCRATCH_READ            0x18u

#define S_OK                0x00000000u
#define E_OUTOFMEMORY       0x8007000Eu
#define E_PENDING           0x8000000Au
#define XMO_STATUSF_ACCEPT_INPUT_DATA  0x00000001u
#define XMO_STATUSF_ACCEPT_OUTPUT_DATA 0x00000002u
#define XMEDIAPACKET_STATUS_SUCCESS    0x00000000u

/* XMEDIAPACKET */
#define PACKET_BUFFER       0x00u
#define PACKET_MAX_SIZE     0x04u
#define PACKET_COMPLETED_SIZE 0x08u
#define PACKET_STATUS       0x0Cu
#define PACKET_EVENT        0x10u
/* DSSTREAMDESC: flags, max attached packets, format, callback, context; WAVEFORMATEX: average bytes/s at +8 */
#define DESC_FORMAT         0x08u
#define DESC_CALLBACK       0x0Cu
#define FORMAT_AVG_BYTES    0x08u
#define FORMAT_COPY_BYTES   0x14u   /* WAVEFORMATEX and an ADPCM format's samples-per-block word */
#define WAVE_FORMAT_PCM     0x0001u
#define WAVE_FORMAT_XBOX_ADPCM 0x0069u
#define ADPCM_BLOCK_BYTES   36u
#define ADPCM_BLOCK_SAMPLES 64u

#define MAX_STREAMS         32
#define MAX_PENDING         32
#define DEFAULT_BYTE_RATE   32000u

struct pending {
    uint32_t completed_size, status, size;
};

static struct stream {
    int used;               /* [waw-decomp/bro1] 2026-12-01 C3: 0 once its object's count reached 0 (a free slot) */
    uint32_t object;
    uint32_t byte_rate;
    uint32_t format;        /* its WAVEFORMATEX, for the mixer */
    struct pending queue[MAX_PENDING];
    int head, count;
    double head_start;      /* seconds: when the packet at the head began playing */
    unsigned long packets_done;
    uint32_t format_block;  /* [waw-decomp/bro1] 2026-12-01 the guest copy's block, kept for the slot's next stream */
    int paused;             /* [waw-decomp/bro1] 2026-12-01 IDirectSoundStream_Pause: its packet clock stopped */
    int synch_wait;         /* [waw-decomp/bro1] 2026-12-01 paused until the next SynchPlayback (DSSTREAMPAUSE 2) */
    double paused_at;       /* [waw-decomp/bro1] 2026-12-01 seconds: when it paused */
    double synch_asked;     /* [waw-decomp/bro1] 2026-12-01 seconds: when it was told to wait for SynchPlayback */
} streams[MAX_STREAMS];
static int stream_count;

/* [waw-decomp/bro1] 2026-12-01 C3 (BRO-32BIT-AUDIT 3.1): a stream whose count Release takes to 0 gives its slot back
 * (its queue dropped, its mixer voice stopped and reset) and DirectSoundCreateStream takes a free slot first; a full
 * table is logged once, with the table. The released object keeps its memory (the guest heap block is 32 bytes) but
 * its stream number becomes STREAM_GONE, so a stale pointer the game still holds finds no stream (and never the
 * slot's next one). The game makes its streams once, in SndSys_CreateVoiceBuffers (0x000C68D0, from SndSys_Init at
 * boot: 1+1+1+1+7+7 = 18 by its arguments at 0x000C7515); the only other maker is XHV voice chat
 * (CRemoteTalker_InitializeStream, 0x000E4141). So this is a guard: the slots in use should stay at 18 all session.
 * BRO_STREAM_REUSE=0: as before (a slot is never given back). */
#define STREAM_GONE         0xFFFFFFFFu
static int stream_reuse = -1;
static int streams_in_use, streams_peak;
static unsigned long streams_made, streams_given_back, streams_reused;

static int reuse_streams(void)
{
    if (stream_reuse < 0) {
        const char *v = getenv("BRO_STREAM_REUSE");

        stream_reuse = !(v && v[0] == '0');
        fprintf(stderr, "[media] stream slots: %s (BRO_STREAM_REUSE=%d)\n",
                stream_reuse ? "given back on the last Release" : "never given back, as before", stream_reuse);
    }
    return stream_reuse;
}

/* [waw-decomp/bro1] 2026-12-01 BRO_STREAM_PAUSE (1): IDirectSoundStream_Pause and SynchPlayback as the console's
 * (see the top); 0: both do nothing, as before (streams play on under the pause menu). Read once. */
#define DSSTREAMPAUSE_RESUME          0u
#define DSSTREAMPAUSE_PAUSE           1u
#define DSSTREAMPAUSE_SYNCHPLAYBACK   2u
#define DSSTREAMPAUSE_PAUSENOACTIVATE 3u
#define SYNCH_FALLBACK_SECONDS        1.0       /* no SynchPlayback that long after a pause 2: resumed by DoWork */
static int stream_pause_on = -1;
static unsigned long pauses_logged, synchs_logged;

static int pause_streams(void)
{
    if (stream_pause_on < 0) {
        const char *v = getenv("BRO_STREAM_PAUSE");

        stream_pause_on = !(v && v[0] == '0');
        fprintf(stderr, "[media] stream pause: %s (BRO_STREAM_PAUSE=%d)\n",
                stream_pause_on ? "native (packets and mix held, resumed at SynchPlayback)"
                                : "does nothing, as before (streams play on under the pause menu)", stream_pause_on);
    }
    return stream_pause_on;
}

static uint32_t file_vtable, stream_vtable;
static int files_made;

static double now_seconds(void)
{
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

static void pop_args(int count, uint32_t result)
{
    g_eax = result;
    g_esp += 4 + 4 * (uint32_t)count;      /* return address, then the stdcall arguments */
}

static uint32_t arg(int n)
{
    return MEM32(g_esp + 4 + 4 * (uint32_t)n);
}

static void complete_packet(uint32_t completed_size_ptr, uint32_t status_ptr, uint32_t size)
{
    if (completed_size_ptr)
        MEM32(completed_size_ptr) = size;
    if (status_ptr)
        MEM32(status_ptr) = XMEDIAPACKET_STATUS_SUCCESS;
}

static struct stream *stream_of(uint32_t object)
{
    uint32_t n;

    if (!object || MEM32(object) != stream_vtable)
        return NULL;
    n = MEM32(object + 8);
    /* [waw-decomp/bro1] 2026-12-01 C3: and the slot still holds this object */
    return n < (uint32_t)stream_count && streams[n].used && streams[n].object == object ? &streams[n] : NULL;
}

/* Completes the stream's packets whose play time is over. */
static void stream_play(struct stream *s, double now)
{
    if (s->paused)
        return;     /* [waw-decomp/bro1] 2026-12-01 its clock stopped: nothing completes until it resumes */
    while (s->count) {
        struct pending *p = &s->queue[s->head];
        double length = (double)p->size / (s->byte_rate ? s->byte_rate : DEFAULT_BYTE_RATE);

        if (now < s->head_start + length)
            break;
        complete_packet(p->completed_size, p->status, p->size);
        s->head_start += length;
        s->head = (s->head + 1) % MAX_PENDING;
        s->count--;
        s->packets_done++;
    }
    if (!s->count)
        s->head_start = now;    /* nothing queued: the next packet starts when it arrives */
}

/* [waw-decomp/bro1] 2026-12-01 a paused stream goes on: its clock moved on by the time it was paused, so the packet
 * at its head finishes as late as the pause lasted; the mixer's voice goes on from the frame it stopped at. */
static void stream_resume(struct stream *s, double now, const char *how)
{
    double held = now - s->paused_at;

    if (!s->paused)
        return;
    s->head_start += held;
    s->paused = 0;
    s->synch_wait = 0;
    bro_sound_stream_pause((int)(s - streams), 0);
    if (pauses_logged++ < 64)
        fprintf(stderr, "[media] stream %d (0x%08X): resumed %s after %.2f s paused, %d packet(s) queued, %lu "
                "played\n", (int)(s - streams), s->object, how, held, s->count, s->packets_done);
}

uint32_t bro_media_pump(void)
{
    double now = now_seconds();
    int i;

    /* [waw-decomp/bro1] 2026-12-01 a guard: a stream told to wait for SynchPlayback that never came is let go here */
    for (i = 0; i < stream_count; i++)
        if (streams[i].used && streams[i].synch_wait && now - streams[i].synch_asked > SYNCH_FALLBACK_SECONDS) {
            static int said;

            if (!said++)
                fprintf(stderr, "[media] stream %d: no SynchPlayback %.1f s after its pause 2; resumed by "
                        "DirectSoundDoWork (logged once)\n", i, SYNCH_FALLBACK_SECONDS);
            stream_resume(&streams[i], now, "by DirectSoundDoWork");
        }
    for (i = 0; i < stream_count; i++)
        if (streams[i].used)                    /* [waw-decomp/bro1] 2026-12-01 C3 */
            stream_play(&streams[i], now);
    bro_sound_pump();
    return S_OK;
}

static uint32_t make_vtable(uint32_t base)
{
    uint32_t vtable = xbox_HeapAlloc(METHOD_COUNT * 4u, 16);
    uint32_t i;

    if (vtable)
        for (i = 0; i < METHOD_COUNT; i++)
            MEM32(vtable + 4 * i) = base + 4 * i;
    return vtable;
}

static uint32_t make_object(uint32_t vtable, uint32_t tag)
{
    uint32_t object = xbox_HeapAlloc(OBJECT_BYTES, 16);

    if (object) {
        memset((void *)XBOX_PTR(object), 0, OBJECT_BYTES);
        MEM32(object + 0) = vtable;
        MEM32(object + 4) = 1;
        MEM32(object + OBJECT_HANDLE) = tag;
        MEM32(object + FILE_LENGTH) = UNKNOWN_LENGTH;
    }
    return object;
}

/* Calls the game's stdcall function at address with count arguments, as its own code would: the arguments and a
 * return address on the guest stack, which the callee pops; returns what it leaves in eax. */
static uint32_t call_game(uint32_t address, int count, const uint32_t *args)
{
    recomp_func_t fn = recomp_lookup(address);
    uint32_t esp = g_esp;
    int i;

    if (!fn) {
        static int said;

        if (!said++)
            fprintf(stderr, "[media] 0x%08X has no recompiled code\n", address);
        return 0;
    }
    for (i = count - 1; i >= 0; i--) {
        g_esp -= 4u;
        MEM32(g_esp) = args[i];
    }
    g_esp -= 4u;
    MEM32(g_esp) = address;             /* the return address; only the callee's ret reads it */
    fn();
    g_esp = esp;
    return g_eax;
}

static uint32_t scratch;    /* guest memory for the reads, made on first use */

static uint32_t file_length(uint32_t self)
{
    if (MEM32(self + FILE_LENGTH) == UNKNOWN_LENGTH) {
        uint32_t args[4] = {MEM32(self + OBJECT_HANDLE), 0, 0, FILE_END_METHOD};

        MEM32(self + FILE_LENGTH) = call_game(XAPI_SET_FILE_POINTER, 4, args);
    }
    return MEM32(self + FILE_LENGTH) == UNKNOWN_LENGTH ? 0 : MEM32(self + FILE_LENGTH);
}

/* Reads up to bytes at the object's offset into buffer (guest memory) and moves the offset on; returns what came. */
static uint32_t file_read(uint32_t self, uint32_t buffer, uint32_t bytes)
{
    uint32_t args[5], ok, got;

    if (!scratch && !(scratch = xbox_HeapAlloc(SCRATCH_BYTES, 16)))
        return 0;
    memset((void *)XBOX_PTR(scratch), 0, SCRATCH_BYTES);
    MEM32(scratch + SCRATCH_OFFSET) = MEM32(self + FILE_OFFSET);
    args[0] = MEM32(self + OBJECT_HANDLE);
    args[1] = buffer;
    args[2] = bytes;
    args[3] = scratch + SCRATCH_READ;
    args[4] = scratch;
    BRO_STALL_LABEL(BRO_STALL_REFILL,                                               /* [waw-decomp/bro1] 2026-12-07 */
                    "reading a stream packet (XAPI ReadFile, NtReadFile)");         /* [waw-decomp/bro1] 2026-12-07 */
    ok = call_game(XAPI_READ_FILE, 5, args);
    got = ok ? MEM32(scratch + SCRATCH_READ) : 0;
    if (!got)
        got = MEM32(scratch + SCRATCH_DONE);
    if (got > bytes)
        got = bytes;
    bro_stall_read_done("a stream packet (bro_media.c file_read)",                  /* [waw-decomp/bro1] 2026-12-07 */
                        MEM32(self + FILE_OFFSET), bytes, got);                     /* [waw-decomp/bro1] 2026-12-07 */
    BRO_STALL_LABEL(BRO_STALL_REFILL, "idle: the last stream packet read");         /* [waw-decomp/bro1] 2026-12-07 */
    MEM32(self + FILE_OFFSET) += got;
    return got;
}

/* ---- methods both kinds share: 0 AddRef, 1 Release, 2 GetInfo, 5 Discontinuity ---- */

static void media_add_ref(void)
{
    uint32_t self = arg(0);

    MEM32(self + 4) += 1;
    pop_args(1, MEM32(self + 4));
}

/* [waw-decomp/bro1] 2026-12-01 C3: a stream's last Release gives its slot back. Its queued packets are dropped
 * without being completed: their XMEDIAPACKETs belong to the game, which may have let them go before the Release. */
static void stream_give_back(uint32_t self)
{
    struct stream *s = stream_of(self);
    int n;

    if (!s)
        return;
    n = (int)(s - streams);
    bro_sound_stream_reset(n);
    s->count = 0;
    s->head = 0;
    s->used = 0;
    s->object = 0;
    MEM32(self + OBJECT_HANDLE) = STREAM_GONE;
    streams_in_use--;
    if (streams_given_back++ < 16)
        fprintf(stderr, "[media] stream %d (0x%08X) released: slot free, %d in use (peak %d), %lu made, %lu given "
                "back\n", n, self, streams_in_use, streams_peak, streams_made, streams_given_back);
}

/* the object stays allocated (the guest heap has no matching free here); it just stops counting */
static void media_release(void)
{
    uint32_t self = arg(0);

    if (MEM32(self + 4)) {
        MEM32(self + 4) -= 1;
        if (!MEM32(self + 4) && stream_vtable && MEM32(self) == stream_vtable && reuse_streams())
            stream_give_back(self);
    }
    pop_args(1, MEM32(self + 4));
}

static void media_get_info(void)
{
    uint32_t info = arg(1), i;

    if (info)
        for (i = 0; i < 16; i += 4)
            MEM32(info + i) = 0;
    pop_args(2, S_OK);
}

static void media_one_arg(void)
{
    pop_args(1, S_OK);
}

/* ---- the file object: 3 GetStatus, 4 Process, 6 Flush, 7 Seek, 8 GetLength, 9 DoWork ---- */

static void file_get_status(void)
{
    uint32_t status = arg(1);

    if (status)
        MEM32(status) = XMO_STATUSF_ACCEPT_OUTPUT_DATA;
    pop_args(2, S_OK);
}

/* Process(this, XMEDIAPACKET *input, XMEDIAPACKET *output): the output fills from the file and completes; past
 * the end it comes back short, the rest zeroed */
static void file_process(void)
{
    uint32_t self = arg(0), output = arg(2);

    if (output) {
        uint32_t buffer = MEM32(output + PACKET_BUFFER), size = MEM32(output + PACKET_MAX_SIZE), got = 0;
        uint32_t offset = MEM32(self + FILE_OFFSET), seen = MEM32(self + OBJECT_PACKETS);

        if (buffer && size) {
            got = file_read(self, buffer, size);
            if (got < size)
                memset((void *)XBOX_PTR(buffer + got), 0, size - got);
        }
        complete_packet(MEM32(output + PACKET_COMPLETED_SIZE), MEM32(output + PACKET_STATUS), got);
        MEM32(self + OBJECT_PACKETS) = seen + 1;
        if (seen == 0 || (got < size && seen < 64))
            fprintf(stderr, "[media] file 0x%08X: packet %u, %u of %u bytes read at offset %u\n",
                    MEM32(self + OBJECT_HANDLE), seen, got, size, offset);
    }
    pop_args(3, S_OK);
}

/* Seek(this, offset, origin, *absolute): origin 0 the start, 1 where it is, 2 the end */
static void file_seek(void)
{
    uint32_t self = arg(0), origin = arg(2), absolute = arg(3);
    int64_t base = origin == FILE_CURRENT_METHOD ? (int64_t)MEM32(self + FILE_OFFSET)
                   : origin == FILE_END_METHOD   ? (int64_t)file_length(self) : 0;
    int64_t to = base + (int32_t)arg(1);

    static int shown;

    if (to < 0)
        to = 0;
    if (shown++ < 16)
        fprintf(stderr, "[media] file 0x%08X: seek %d from %s to %u\n", MEM32(self + OBJECT_HANDLE), (int32_t)arg(1),
                origin == FILE_CURRENT_METHOD ? "here" : origin == FILE_END_METHOD ? "the end" : "the start",
                (uint32_t)to);
    MEM32(self + FILE_OFFSET) = (uint32_t)to;
    if (absolute)
        MEM32(absolute) = (uint32_t)to;
    pop_args(4, S_OK);
}

static void file_get_length(void)
{
    uint32_t self = arg(0), length = arg(1);

    if (length)
        MEM32(length) = file_length(self);
    pop_args(2, S_OK);
}

/* ---- the stream: 3 GetStatus, 4 Process, 6 Flush ---- */

static void stream_get_status(void)
{
    struct stream *s = stream_of(arg(0));
    uint32_t status = arg(1);

    if (s)
        stream_play(s, now_seconds());
    if (status)
        MEM32(status) = s && s->count < MAX_PENDING ? XMO_STATUSF_ACCEPT_INPUT_DATA : 0;
    pop_args(2, S_OK);
}

/* Process(this, XMEDIAPACKET *input, XMEDIAPACKET *output): the input waits its turn to play */
static void stream_process(void)
{
    uint32_t self = arg(0), input = arg(1);
    struct stream *s = stream_of(self);

    if (s && input) {
        uint32_t size = MEM32(input + PACKET_MAX_SIZE);
        uint32_t completed = MEM32(input + PACKET_COMPLETED_SIZE), status = MEM32(input + PACKET_STATUS);

        if (MEM32(input + PACKET_EVENT) && MEM32(self + 0xC) == 0)
            fprintf(stderr, "[media] stream 0x%08X: packets carry an event, which is not signaled yet\n", self);
        if (MEM32(self + 0xC)++ == 0)
            fprintf(stderr, "[media] stream 0x%08X: first packet, %u bytes at %u bytes/s\n", self, size,
                    s->byte_rate);
        if (s->count == MAX_PENDING) {
            complete_packet(completed, status, size);       /* no room: played at once */
        } else {
            struct pending *p = &s->queue[(s->head + s->count) % MAX_PENDING];

            if (!s->count)      /* [waw-decomp/bro1] 2026-12-01 paused: it starts when the stream resumes */
                s->head_start = s->paused ? s->paused_at : now_seconds();
            p->completed_size = completed;
            p->status = status;
            p->size = size;
            s->count++;
            bro_sound_stream_packet((int)(s - streams), s->format, MEM32(input + PACKET_BUFFER), size);
            if (completed)
                MEM32(completed) = 0;
            if (status)
                MEM32(status) = E_PENDING;
        }
    }
    pop_args(3, S_OK);
}

static void stream_flush(void)
{
    bro_media_stream_flush(arg(0));
    pop_args(1, S_OK);
}

static const recomp_func_t file_methods[METHOD_COUNT] = {
    media_add_ref, media_release, media_get_info, file_get_status, file_process,
    media_one_arg, media_one_arg, file_seek, file_get_length, media_one_arg,
};
static const recomp_func_t stream_methods[METHOD_COUNT] = {
    media_add_ref, media_release, media_get_info, stream_get_status, stream_process,
    media_one_arg, stream_flush, media_one_arg, media_one_arg, media_one_arg,
};

uint32_t bro_media_create(uint32_t file, uint32_t max_packets, uint32_t out)
{
    uint32_t object;

    (void)max_packets;
    if (!file_vtable && !(file_vtable = make_vtable(FILE_METHOD_BASE)))
        return E_OUTOFMEMORY;
    if (!(object = make_object(file_vtable, file)))
        return E_OUTOFMEMORY;
    {
        /* several objects can share one file (seen: six on one handle), each from where the file stood when it
         * was made */
        uint32_t args[4] = {file, 0, 0, FILE_CURRENT_METHOD};
        uint32_t at = call_game(XAPI_SET_FILE_POINTER, 4, args);

        MEM32(object + FILE_OFFSET) = at == UNKNOWN_LENGTH ? 0 : at;
    }
    if (out)
        MEM32(out) = object;
    if (files_made++ < 8)
        fprintf(stderr, "[media] XFileCreateMediaObjectAsync(file 0x%08X): object 0x%08X, from offset %u\n", file,
                object, MEM32(object + FILE_OFFSET));
    return S_OK;
}

uint32_t bro_media_create_stream(uint32_t desc, uint32_t out)
{
    struct stream *s;
    uint32_t object, block;
    int n = -1, i, reused;

    /* [waw-decomp/bro1] 2026-12-01 C3: a free slot first; a full table is logged once */
    if (reuse_streams())
        for (i = 0; i < stream_count && n < 0; i++)
            if (!streams[i].used)
                n = i;
    if (n < 0 && stream_count == MAX_STREAMS) {
        static int said;

        if (!said++) {
            fprintf(stderr, "[media] DirectSoundCreateStream: ALL %d STREAM SLOTS IN USE (%lu made, %lu given back); "
                    "this stream and any later one fail with E_OUTOFMEMORY. The table:\n", MAX_STREAMS,
                    streams_made, streams_given_back);
            for (i = 0; i < MAX_STREAMS; i++)
                fprintf(stderr, "[media]   stream %2d: object 0x%08X, %s, %u bytes/s, %d queued, %lu packets played\n",
                        i, streams[i].object, streams[i].used ? "in use" : "free", streams[i].byte_rate,
                        streams[i].count, streams[i].packets_done);
        }
        return E_OUTOFMEMORY;
    }
    if (n < 0)
        n = stream_count;
    if (!stream_vtable && !(stream_vtable = make_vtable(STREAM_METHOD_BASE)))
        return E_OUTOFMEMORY;
    if (!(object = make_object(stream_vtable, (uint32_t)n)))
        return E_OUTOFMEMORY;
    reused = n < stream_count;
    if (!reused)
        stream_count++;
    else
        bro_sound_stream_reset(n);          /* a slot used before: the mixer's voice as new */
    s = &streams[n];
    block = s->format_block;
    memset(s, 0, sizeof *s);
    s->format_block = block;
    s->used = 1;
    s->object = object;
    streams_made++;
    if (++streams_in_use > streams_peak)
        streams_peak = streams_in_use;
    streams_reused += reused;
    if (streams_made <= 40 || (reused && streams_reused <= 16))
        fprintf(stderr, "[media] DirectSoundCreateStream: stream %d (0x%08X)%s, %d in use (peak %d), %lu made, "
                "%lu given back\n", n, object, reused ? " in a slot given back" : "", streams_in_use, streams_peak,
                streams_made, streams_given_back);
    s->byte_rate = DEFAULT_BYTE_RATE;
    /* [waw-decomp/bro1] 2026-12-01 DSSTREAMDESC flags at +0: the stream's starting headroom (as the console's) */
    bro_sound_stream_created((int)(s - streams), desc ? MEM32(desc) : 0);
    if (desc) {
        if (MEM32(desc + DESC_FORMAT))
            bro_media_stream_set_format(object, MEM32(desc + DESC_FORMAT));
        if (MEM32(desc + DESC_CALLBACK))
            fprintf(stderr, "[media] stream 0x%08X has a completion callback 0x%08X, not called yet\n", object,
                    MEM32(desc + DESC_CALLBACK));
    }
    if (out)
        MEM32(out) = object;
    return S_OK;
}

/* The format is copied: the game's WAVEFORMATEX can be a local that is gone (run 86 read tags 2, then 51696, at one
 * address) by the time the packets come. */
uint32_t bro_media_stream_set_format(uint32_t stream, uint32_t format)
{
    static int shown;
    struct stream *s = stream_of(stream);

    if (!s || !format)
        return S_OK;
    /* [waw-decomp/bro1] 2026-12-01 C3: a reused slot's copy block is used again */
    if (!s->format_block && !(s->format_block = xbox_HeapAlloc(FORMAT_COPY_BYTES, 16)))
        return E_OUTOFMEMORY;
    s->format = s->format_block;
    memcpy((void *)XBOX_PTR(s->format), (const void *)XBOX_PTR(format), FORMAT_COPY_BYTES);
    if (MEM32(format + FORMAT_AVG_BYTES))
        s->byte_rate = MEM32(format + FORMAT_AVG_BYTES);
    if (shown++ < 8)
        fprintf(stderr, "[media] stream 0x%08X: format %u, %u channel(s), %u Hz, %u bytes/s\n", stream,
                MEM16(format), MEM16(format + 2), MEM32(format + 4), MEM32(format + FORMAT_AVG_BYTES));
    return S_OK;
}

static void fill_format(uint32_t format, uint32_t tag, uint32_t channels, uint32_t rate, uint32_t block_align,
                        uint32_t bits, uint32_t average)
{
    if (!format)
        return;
    MEM16(format + 0x0) = (uint16_t)tag;
    MEM16(format + 0x2) = (uint16_t)channels;
    MEM32(format + 0x4) = rate;
    MEM32(format + FORMAT_AVG_BYTES) = average;
    MEM16(format + 0xC) = (uint16_t)block_align;
    MEM16(format + 0xE) = (uint16_t)bits;
    MEM16(format + 0x10) = 0;          /* cbSize */
}

uint32_t bro_media_pcm_format(uint32_t channels, uint32_t rate, uint32_t bits, uint32_t format)
{
    channels &= 0xFFFF;
    bits &= 0xFFFF;
    fill_format(format, WAVE_FORMAT_PCM, channels, rate, channels * bits / 8, bits, rate * channels * bits / 8);
    return S_OK;
}

uint32_t bro_media_adpcm_format(uint32_t channels, uint32_t rate, uint32_t format)
{
    channels &= 0xFFFF;
    fill_format(format, WAVE_FORMAT_XBOX_ADPCM, channels, rate, ADPCM_BLOCK_BYTES * channels, 4,
                rate * ADPCM_BLOCK_BYTES * channels / ADPCM_BLOCK_SAMPLES);
    if (format) {
        MEM16(format + 0x10) = 2;                       /* cbSize: wSamplesPerBlock follows */
        MEM16(format + 0x12) = ADPCM_BLOCK_SAMPLES;
    }
    return S_OK;
}

uint32_t bro_media_stream_volume(uint32_t stream, uint32_t volume)
{
    struct stream *s = stream_of(stream);

    if (s)
        bro_sound_stream_volume((int)(s - streams), (int32_t)volume);
    return S_OK;
}

uint32_t bro_media_stream_headroom(uint32_t stream, uint32_t headroom)
{
    struct stream *s = stream_of(stream);

    if (s)
        bro_sound_stream_headroom((int)(s - streams), headroom);
    return S_OK;
}

/* [waw-decomp/bro1] 2026-12-01 a 3D stream's SetAllParameters, SetMode and SetRolloffCurve, and its SetMixBins and
 * SetMixBinVolumes, handed to the mixer by stream number (they were stand-ins that did nothing) */
uint32_t bro_media_stream_3d(uint32_t stream, uint32_t params)
{
    struct stream *s = stream_of(stream);

    if (s)
        bro_sound_stream_set_3d((int)(s - streams), params);
    return S_OK;
}

uint32_t bro_media_stream_mode(uint32_t stream, uint32_t mode)
{
    struct stream *s = stream_of(stream);

    if (s)
        bro_sound_stream_set_mode((int)(s - streams), mode);
    return S_OK;
}

uint32_t bro_media_stream_rolloff(uint32_t stream, uint32_t points, uint32_t count)
{
    struct stream *s = stream_of(stream);

    if (s)
        bro_sound_stream_set_rolloff((int)(s - streams), points, count);
    return S_OK;
}

uint32_t bro_media_stream_mix_bins(uint32_t stream, uint32_t bins)
{
    struct stream *s = stream_of(stream);

    if (s)
        bro_sound_stream_set_mix_bins((int)(s - streams), bins, 1);
    return S_OK;
}

uint32_t bro_media_stream_mix_bin_volumes(uint32_t stream, uint32_t bins)
{
    struct stream *s = stream_of(stream);

    if (s)
        bro_sound_stream_set_mix_bins((int)(s - streams), bins, 0);
    return S_OK;
}

/* [waw-decomp/bro1] 2026-12-01 IDirectSoundStream_Pause(stream, pause): 1 (and 3, pause without activating) stop
 * the stream's clock and its mixer voice where they are, after completing what is already over; 0 resumes at once;
 * 2 (SYNCHPLAYBACK) holds it paused until the next IDirectSound_SynchPlayback. With BRO_STREAM_PAUSE=0 nothing. */
uint32_t bro_media_stream_pause(uint32_t stream, uint32_t pause)
{
    struct stream *s = stream_of(stream);
    double now;

    if (!s || !pause_streams())
        return S_OK;
    now = now_seconds();
    if (pause == DSSTREAMPAUSE_RESUME) {
        stream_resume(s, now, "at once (pause 0)");
        return S_OK;
    }
    if (!s->paused) {
        stream_play(s, now);        /* what was over before the pause completes */
        s->paused = 1;
        s->paused_at = now;
        bro_sound_stream_pause((int)(s - streams), 1);
        if (pauses_logged++ < 64)
            fprintf(stderr, "[media] stream %d (0x%08X): paused (pause %u), %d packet(s) held, %lu played\n",
                    (int)(s - streams), stream, pause, s->count, s->packets_done);
    }
    if (pause == DSSTREAMPAUSE_SYNCHPLAYBACK && !s->synch_wait) {
        s->synch_wait = 1;
        s->synch_asked = now;
    }
    return S_OK;
}

/* [waw-decomp/bro1] 2026-12-01 IDirectSound_SynchPlayback(dsound): every stream waiting for it (pause 2) resumes now,
 * together. Buffers played with DSBPLAY_SYNCHPLAYBACK start at once here (unchanged), so it has no buffer part. */
uint32_t bro_media_synch_playback(void)
{
    double now;
    int i, resumed = 0;

    if (!pause_streams())
        return S_OK;
    now = now_seconds();
    for (i = 0; i < stream_count; i++)
        if (streams[i].used && streams[i].synch_wait) {
            stream_resume(&streams[i], now, "at SynchPlayback");
            resumed++;
        }
    if (resumed && synchs_logged++ < 32)
        fprintf(stderr, "[media] SynchPlayback: %d stream(s) resumed together\n", resumed);
    return S_OK;
}

uint32_t bro_media_stream_flush(uint32_t stream)
{
    struct stream *s = stream_of(stream);

    if (s)
        bro_sound_stream_flush((int)(s - streams));
    while (s && s->count) {
        struct pending *p = &s->queue[s->head];

        complete_packet(p->completed_size, p->status, 0);
        s->head = (s->head + 1) % MAX_PENDING;
        s->count--;
    }
    return S_OK;
}

recomp_func_t bro_media_method_for(uint32_t xbox_va)
{
    if ((xbox_va & 3) == 0) {
        if (xbox_va >= FILE_METHOD_BASE && xbox_va < FILE_METHOD_BASE + 4 * METHOD_COUNT)
            return file_methods[(xbox_va - FILE_METHOD_BASE) / 4];
        if (xbox_va >= STREAM_METHOD_BASE && xbox_va < STREAM_METHOD_BASE + 4 * METHOD_COUNT)
            return stream_methods[(xbox_va - STREAM_METHOD_BASE) / 4];
    }
    return NULL;
}
