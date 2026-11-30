#include "sound.h"

#include "resources.h"

#include <AudioToolbox/AudioToolbox.h>
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <sys/sysctl.h>

// frames decoded at once.
constexpr uint32_t CHUNK = 8192;

static OSStatus read_bytes(void *ctx, SInt64 at, UInt32 count, void *out,
                           UInt32 *read) {
  const resource *r = ctx;
  size_t left = at >= 0 && (size_t)at < r->size ? r->size - (size_t)at : 0;

  *read = count < left ? count : (UInt32)left;
  memcpy(out, r->data + at, *read);
  return noErr;
}

static SInt64 count_bytes(void *ctx) {
  return (SInt64)((const resource *)ctx)->size;
}

// interleaved stereo at `rate`, of floats or of 16 bits.
static AudioStreamBasicDescription stereo(uint32_t rate, bool floats) {
  uint32_t bytes = floats ? sizeof(float) : sizeof(int16_t);

  return (AudioStreamBasicDescription){
    .mSampleRate = rate,
    .mFormatID = kAudioFormatLinearPCM,
    .mFormatFlags =
      (floats ? kAudioFormatFlagIsFloat : kAudioFormatFlagIsSignedInteger) |
      kAudioFormatFlagIsPacked,
    .mBytesPerPacket = 2 * bytes,
    .mFramesPerPacket = 1,
    .mBytesPerFrame = 2 * bytes,
    .mChannelsPerFrame = 2,
    .mBitsPerChannel = 8 * bytes,
  };
}

// the frames `file` tells it holds once made at `rate`, 0 when it does not.
// what is read is never more than it tells, and at most 0.1% less.
static size_t told(ExtAudioFileRef file, double rate) {
  AudioStreamBasicDescription source = {};
  UInt32 size = sizeof source;
  SInt64 length = 0;

  if (ExtAudioFileGetProperty(file, kExtAudioFileProperty_FileDataFormat, &size,
                              &source) ||
      source.mSampleRate <= 0) {
    return 0;
  }

  size = sizeof length;

  if (ExtAudioFileGetProperty(file, kExtAudioFileProperty_FileLengthFrames,
                              &size, &length) ||
      length <= 0) {
    return 0;
  }

  return (size_t)ceil((double)length * rate / source.mSampleRate);
}

// the whole of `file` as `format` has it. nullptr when it cannot be read.
static void *read_whole(ExtAudioFileRef file,
                        const AudioStreamBasicDescription *format,
                        size_t *frames) {
  uint32_t bytes = format->mBytesPerFrame;
  size_t count = 0;
  size_t room = CHUNK * 4;

  if (ExtAudioFileSetProperty(file, kExtAudioFileProperty_ClientDataFormat,
                              sizeof *format, format)) {
    return nullptr;
  }

  // the length the file tells sizes the buffer, what is read decides.
  size_t length = told(file, format->mSampleRate);

  if (length) {
    room = length + CHUNK;
  }

  uint8_t *pcm = malloc(room * bytes);

  while (pcm) {
    if (count + CHUNK > room) {
      uint8_t *grown = realloc(pcm, room * 2 * bytes);

      if (!grown) {
        break;
      }

      pcm = grown;
      room *= 2;
    }

    AudioBufferList list = {
      .mNumberBuffers = 1,
      .mBuffers = {{.mNumberChannels = 2,
                    .mDataByteSize = CHUNK * bytes,
                    .mData = pcm + count * bytes}},
    };
    UInt32 read = CHUNK;

    if (ExtAudioFileRead(file, &read, &list)) {
      break;
    }

    if (!read) {
      uint8_t *fit = realloc(pcm, (count ? count : 1) * bytes);

      *frames = count;
      return fit ? fit : pcm;
    }

    count += read;
  }

  free(pcm);
  return nullptr;
}

ciren_sound *sound_built(ciren *c, const char *name) {
  const resource *r = resource_find(name);
  AudioFileID bytes = nullptr;
  ExtAudioFileRef file = nullptr;

  // the system reads the file from memory as it would from a disk.
  if (!r || AudioFileOpenWithCallbacks((void *)r, read_bytes, nullptr,
                                       count_bytes, nullptr, 0, &bytes)) {
    return nullptr;
  }

  if (ExtAudioFileWrapAudioFileID(bytes, false, &file)) {
    AudioFileClose(bytes);
    return nullptr;
  }

  AudioStreamBasicDescription format = stereo(ciren_sample_rate(c), true);
  size_t frames = 0;
  float *pcm = read_whole(file, &format, &frames);

  ExtAudioFileDispose(file);
  AudioFileClose(bytes);

  ciren_sound *sound =
    pcm && frames ? ciren_sound_of(c, pcm, frames, 2) : nullptr;

  free(pcm);
  return sound;
}

// the pieces of a song are about so many seconds, fewer for a short one.
static constexpr double PIECE = 4;
// the most threads a song is read on.
static constexpr uint32_t THREADS = 16;

typedef struct {
  int64_t at;
  size_t frames;
} piece;

struct sound_job {
  // the file, or bytes in memory when it has no url.
  CFURLRef url;
  resource bytes;
  uint32_t rate;
  size_t told;
  piece *pieces;
  uint32_t npieces, margin;
  _Atomic(uint32_t) next;
  // the threads not done yet, and where the song was found to end.
  _Atomic(uint32_t) running;
  _Atomic(int64_t) end;
  _Atomic(bool) stop;
  pthread_t threads[THREADS];
  uint32_t nthreads;
  sound_piece give;
  sound_end done;
  void *ctx;
  // what sound_read reads it from, and the frame that comes next there.
  ExtAudioFileRef tap;
  AudioFileID tap_bytes;
  int64_t tap_at;
};

// a song read from what `j` reads it from, at its own rate. `*bytes` is
// to close after it when it is read from memory.
static ExtAudioFileRef open_file(const sound_job *j, AudioFileID *bytes) {
  ExtAudioFileRef file = nullptr;

  *bytes = nullptr;

  if (j->url) {
    return ExtAudioFileOpenURL(j->url, &file) ? nullptr : file;
  }

  if (AudioFileOpenWithCallbacks((void *)&j->bytes, read_bytes, nullptr,
                                 count_bytes, nullptr, 0, bytes)) {
    return nullptr;
  }

  if (ExtAudioFileWrapAudioFileID(*bytes, false, &file)) {
    AudioFileClose(*bytes);
    *bytes = nullptr;
    return nullptr;
  }

  return file;
}

static void close_file(ExtAudioFileRef file, AudioFileID bytes) {
  if (file) {
    ExtAudioFileDispose(file);
  }

  if (bytes) {
    AudioFileClose(bytes);
  }
}

// `j` read at its own rate: `rate` frames a second.
static ExtAudioFileRef open_at(const sound_job *j, AudioFileID *bytes) {
  ExtAudioFileRef file = open_file(j, bytes);
  AudioStreamBasicDescription format = stereo(j->rate, false);

  if (file &&
      ExtAudioFileSetProperty(file, kExtAudioFileProperty_ClientDataFormat,
                              sizeof format, &format)) {
    close_file(file, *bytes);
    return nullptr;
  }

  return file;
}

static size_t read_frames(ExtAudioFileRef file, int16_t *out, size_t frames) {
  size_t done = 0;

  while (done < frames) {
    UInt32 want = frames - done < CHUNK ? (UInt32)(frames - done) : CHUNK;
    AudioBufferList list = {
      .mNumberBuffers = 1,
      .mBuffers = {{.mNumberChannels = 2,
                    .mDataByteSize = want * 2 * sizeof *out,
                    .mData = out + done * 2}},
    };

    if (ExtAudioFileRead(file, &want, &list) || !want) {
      break;
    }

    done += want;
  }

  return done;
}

// what `j` holds once it knows where it reads from. false when the system
// cannot read it.
static bool start_job(sound_job *j) {
  AudioFileID bytes;
  ExtAudioFileRef file = open_file(j, &bytes);
  AudioStreamBasicDescription source = {};
  UInt32 size = sizeof source;

  if (!file ||
      ExtAudioFileGetProperty(file, kExtAudioFileProperty_FileDataFormat, &size,
                              &source) ||
      source.mSampleRate < 1) {
    close_file(file, bytes);
    return false;
  }

  j->rate = (uint32_t)lround(source.mSampleRate);
  j->told = told(file, j->rate);
  close_file(file, bytes);

  // one that does not tell how long it is is read through once to know.
  if (!j->told && (file = open_at(j, &bytes))) {
    int16_t *chunk = malloc(CHUNK * 2 * sizeof *chunk);
    size_t read;

    while (chunk && (read = read_frames(file, chunk, CHUNK))) {
      j->told += read;
    }

    free(chunk);
    close_file(file, bytes);
  }

  return j->told > 0;
}

sound_job *sound_open(const char *path, uint32_t *rate, size_t *frames) {
  sound_job *j = calloc(1, sizeof *j);

  if (!j) {
    return nullptr;
  }

  j->url = CFURLCreateFromFileSystemRepresentation(
    nullptr, (const UInt8 *)path, (CFIndex)strlen(path), false);

  if (!j->url || !start_job(j)) {
    if (j->url) {
      CFRelease(j->url);
    }

    free(j);
    return nullptr;
  }

  *rate = j->rate;
  *frames = j->told;
  return j;
}

sound_job *sound_open_bytes(const uint8_t *data, size_t size, uint32_t *rate,
                            size_t *frames) {
  sound_job *j = calloc(1, sizeof *j);

  if (!j) {
    return nullptr;
  }

  j->bytes = (resource){.data = data, .size = size};

  if (!start_job(j)) {
    free(j);
    return nullptr;
  }

  *rate = j->rate;
  *frames = j->told;
  return j;
}

// takes the pieces one after the other until none is left.
static void *work(void *ctx) {
  sound_job *j = ctx;
  AudioFileID bytes;
  ExtAudioFileRef file = open_at(j, &bytes);
  size_t longest = 0;

  for (uint32_t i = 0; i < j->npieces; i++) {
    longest = j->pieces[i].frames > longest ? j->pieces[i].frames : longest;
  }

  size_t room = longest + 2 * (size_t)j->margin;
  int16_t *pcm = file ? malloc(room * 2 * sizeof *pcm) : nullptr;

  while (pcm && !atomic_load_explicit(&j->stop, memory_order_relaxed)) {
    uint32_t i = atomic_fetch_add(&j->next, 1);

    if (i >= j->npieces) {
      break;
    }

    const piece *p = &j->pieces[i];
    int64_t from = p->at - j->margin;
    size_t want = p->frames + 2 * (size_t)j->margin;
    size_t silent = from < 0 ? (size_t)-from : 0;
    size_t read = 0;

    memset(pcm, 0, silent * 2 * sizeof *pcm);

    if (!ExtAudioFileSeek(file, from + (int64_t)silent)) {
      read = read_frames(file, pcm + silent * 2, want - silent);
    }

    int64_t end = -1;

    // what is past the end of the song is silence.
    if (silent + read < want) {
      int64_t found = from + (int64_t)(silent + read);
      int64_t known = atomic_load(&j->end);

      memset(pcm + (silent + read) * 2, 0,
             (want - silent - read) * 2 * sizeof *pcm);
      end = found;

      while (found < known &&
             !atomic_compare_exchange_weak(&j->end, &known, found)) {}
    }

    size_t frames = p->frames;

    if (end >= 0) {
      frames = end <= p->at                       ? 0
               : end - p->at < (int64_t)p->frames ? (size_t)(end - p->at)
                                                  : p->frames;
    }

    if (frames) {
      j->give(j->ctx, p->at, frames, pcm, end);
    }
  }

  free(pcm);
  close_file(file, bytes);

  // the last one done tells, unless it was stopped.
  if (atomic_fetch_sub(&j->running, 1) == 1 &&
      !atomic_load_explicit(&j->stop, memory_order_relaxed)) {
    int64_t end = atomic_load(&j->end);

    j->done(j->ctx, end < (int64_t)j->told ? (size_t)end : j->told);
  }

  return nullptr;
}

uint32_t sound_cores(void) {
  uint32_t cores = 0;
  size_t size = sizeof cores;

  if (sysctlbyname("hw.perflevel0.logicalcpu", &cores, &size, nullptr, 0) ||
      !cores) {
    cores = 4;
  }

  return cores;
}

bool sound_start(sound_job *j, int64_t first, uint32_t margin, uint32_t threads,
                 sound_piece give, sound_end done, void *ctx) {
  size_t size = (size_t)(PIECE * j->rate);
  int64_t told = (int64_t)j->told;

  first = first < 0 ? 0 : first < told ? first : told - 1;
  // pieces from where it is heard first to the end, then those before.
  j->npieces = (uint32_t)((told - first + size - 1) / size +
                          ((size_t)first + size - 1) / size);
  j->pieces = malloc(j->npieces * sizeof *j->pieces);

  if (!j->pieces) {
    return false;
  }

  uint32_t n = 0;

  for (int64_t at = first; at < told; at += size) {
    j->pieces[n++] =
      (piece){at, (size_t)(told - at) < size ? (size_t)(told - at) : size};
  }

  for (int64_t to = first; to > 0; to -= size) {
    int64_t at = to > (int64_t)size ? to - (int64_t)size : 0;

    j->pieces[n++] = (piece){at, (size_t)(to - at)};
  }

  // the one just before goes second: what is heard first may start in it.
  uint32_t ahead = (uint32_t)((told - first + (int64_t)size - 1) / size);

  if (ahead > 1 && ahead < n) {
    piece before = j->pieces[ahead];

    memmove(j->pieces + 2, j->pieces + 1, (ahead - 1) * sizeof *j->pieces);
    j->pieces[1] = before;
  }

  j->margin = margin;
  j->give = give;
  j->done = done;
  j->ctx = ctx;
  j->end = told;
  threads = threads < j->npieces ? threads : j->npieces;
  threads = threads < THREADS ? threads : THREADS;

  pthread_attr_t attr;

  pthread_attr_init(&attr);
  pthread_attr_set_qos_class_np(&attr, QOS_CLASS_USER_INITIATED, 0);
  atomic_store(&j->running, threads);

  for (uint32_t i = 0; i < threads; i++) {
    if (pthread_create(&j->threads[j->nthreads], &attr, work, j)) {
      atomic_fetch_sub(&j->running, threads - i);
      break;
    }

    j->nthreads++;
  }

  pthread_attr_destroy(&attr);

  // none could start: it is read here.
  if (!j->nthreads) {
    atomic_store(&j->running, 1);
    work(j);
  }

  return true;
}

void sound_wait(sound_job *j) {
  for (uint32_t i = 0; j && i < j->nthreads; i++) {
    pthread_join(j->threads[i], nullptr);
  }

  if (j) {
    j->nthreads = 0;
  }
}

size_t sound_read(sound_job *j, int64_t at, int16_t *pcm, size_t frames) {
  if (!j->tap) {
    j->tap = open_at(j, &j->tap_bytes);
    j->tap_at = 0;
  }

  if (!j->tap || at < 0) {
    return 0;
  }

  // it is read on from where it was, which a seek would start over.
  if (at != j->tap_at) {
    j->tap_at = -1;

    if (ExtAudioFileSeek(j->tap, at)) {
      return 0;
    }
  }

  size_t read = read_frames(j->tap, pcm, frames);

  j->tap_at = at + (int64_t)read;
  return read;
}

void sound_stop(sound_job *j) {
  if (!j) {
    return;
  }

  atomic_store(&j->stop, true);
  sound_wait(j);
  close_file(j->tap, j->tap_bytes);

  if (j->url) {
    CFRelease(j->url);
  }

  free(j->pieces);
  free(j);
}
